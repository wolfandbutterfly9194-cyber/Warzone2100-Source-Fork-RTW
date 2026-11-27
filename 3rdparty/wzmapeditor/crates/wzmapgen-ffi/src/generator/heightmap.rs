//! Heightmap generation: multi-octave Perlin with domain warping, ridged
//! multi-fractal mountains, and particle-based hydraulic/thermal erosion.
//! Node levels from the passage network act as soft control points so the
//! resulting terrain still respects gameplay layout.

use noise::{Fbm, MultiFractal, NoiseFn, Perlin, RidgedMulti};

use super::GeneratorConfig;
use super::nodes::NodeNetwork;
use super::terrain::LevelAssignment;

/// XOR-fold a u64 seed to u32 so upper bits still influence the output. The
/// `noise` crate only takes u32, and a plain cast would collide every pair of
/// seeds sharing the low 32 bits.
#[inline]
fn fold_seed_u32(seed: u64) -> u32 {
    ((seed ^ (seed >> 32)) & 0xFFFF_FFFF) as u32
}

/// 2D heightmap, one f32 per tile, matching `MapTile.height` layout.
#[derive(Debug, Clone)]
pub struct Heightmap {
    pub width: u32,
    pub height: u32,
    pub data: Vec<f32>,
}

impl Heightmap {
    pub fn new(width: u32, height: u32) -> Self {
        Self {
            width,
            height,
            data: vec![0.0; (width * height) as usize],
        }
    }

    /// Height at (x, y), with coordinates clamped to bounds.
    pub fn get(&self, x: u32, y: u32) -> f32 {
        let x = x.min(self.width.saturating_sub(1));
        let y = y.min(self.height.saturating_sub(1));
        self.data[(y * self.width + x) as usize]
    }

    pub fn set(&mut self, x: u32, y: u32, val: f32) {
        if x < self.width && y < self.height {
            self.data[(y * self.width + x) as usize] = val;
        }
    }
}

/// Generate a heightmap by combining node-driven plateaus, fractal noise, and
/// light erosion. Real WZ2100 maps use the full 0-510 range with distinct
/// plateau/cliff/basin tiers, so the pipeline is:
///
/// 1. Voronoi-snap each tile to its nearest node level (sharp tier boundaries).
/// 2. Add large-amplitude fractal noise for variation within each tier.
/// 3. Quantize back toward tier centers (flatness controls how strongly).
/// 4. Light hydraulic erosion for drainage channels.
/// 5. Conservative thermal erosion that keeps cliffs intact.
pub(crate) fn generate(
    config: &GeneratorConfig,
    network: &NodeNetwork,
    levels: &LevelAssignment,
    rng: &mut fastrand::Rng,
) -> Heightmap {
    let max_height = wz_maplib::constants::TILE_MAX_HEIGHT as f32;
    let level_height = max_height / (config.height_levels as f32 - 1.0).max(1.0);
    let seed = if config.seed == 0 {
        rng.u64(..)
    } else {
        config.seed
    };

    let mut heightmap = Heightmap::new(config.width, config.height);

    build_plateau_field(&mut heightmap, network, levels, level_height, seed);
    add_noise_variation(&mut heightmap, config, seed);
    apply_level_quantization(&mut heightmap, config, level_height);

    if config.water_spawns > 0 {
        carve_rivers(&mut heightmap, network, config, seed);
    }

    // Apply water before erosion so drainage channels respect it.
    apply_water(&mut heightmap, network, levels, config);

    let drop_count = erosion_drop_count(config);
    if drop_count > 0 {
        hydraulic_erosion(&mut heightmap, drop_count, fold_seed_u32(seed));
    }

    // Talus 120 (of TILE_MAX_HEIGHT=510) leaves cliffs up to ~25% of max height
    // intact. Lower values (30-40) flatten the plateau-and-cliff look.
    thermal_erosion(&mut heightmap, 1, 120.0);

    // Re-apply so erosion sediment doesn't refill water zones.
    apply_water(&mut heightmap, network, levels, config);

    for h in &mut heightmap.data {
        *h = h.clamp(0.0, max_height);
    }

    heightmap
}

/// Erosion droplet count, deliberately lower than heavy-erosion presets so
/// cliffs and plateaus survive. Scales with map area and with `flatness` so
/// the user can ask for extra smoothing.
fn erosion_drop_count(config: &GeneratorConfig) -> u32 {
    let area_ratio = (config.width as f32 * config.height as f32) / (128.0 * 128.0);
    let base = 1500.0 + config.flatness * 5000.0;
    (base * area_ratio.sqrt()) as u32
}

/// Build the plateau field from node levels via Voronoi assignment, blending
/// only inside a narrow band at cell edges where two different-level nodes are
/// nearly equidistant. Sharp boundaries are the visual hallmark of WZ2100 maps.
fn build_plateau_field(
    heightmap: &mut Heightmap,
    network: &NodeNetwork,
    levels: &LevelAssignment,
    level_height: f32,
    seed: u64,
) {
    let transition = 0.12_f64;
    let s = fold_seed_u32(seed);
    let cell_warp_x: Fbm<Perlin> = Fbm::new(s.wrapping_add(911)).set_octaves(3).set_frequency(0.025);
    let cell_warp_y: Fbm<Perlin> = Fbm::new(s.wrapping_add(977)).set_octaves(3).set_frequency(0.025);

    for y in 0..heightmap.height {
        for x in 0..heightmap.width {
            let wx = f64::from(x) + cell_warp_x.get([f64::from(x), f64::from(y)]) * 13.5;
            let wy = f64::from(y) + cell_warp_y.get([f64::from(x), f64::from(y)]) * 13.5;

            let mut best = (f64::MAX, 0.0_f64);
            let mut second = (f64::MAX, 0.0_f64);

            for (i, node) in network.nodes.iter().enumerate() {
                let dx = wx - f64::from(node.tile_x);
                let dy = wy - f64::from(node.tile_y);
                let d = dx * dx + dy * dy;

                let target = if levels.water[i] {
                    0.0
                } else {
                    f64::from(levels.levels[i]) * f64::from(level_height)
                };

                if d < best.0 {
                    second = best;
                    best = (d, target);
                } else if d < second.0 {
                    second = (d, target);
                }
            }

            let best_d = best.0.sqrt();
            let second_d = second.0.sqrt();

            // 1 = well inside best node's cell, 0 = at the Voronoi boundary.
            let margin = if second_d > 0.0 {
                ((second_d - best_d) / second_d).clamp(0.0, 1.0)
            } else {
                1.0
            };

            let h = if margin >= transition || (best.1 - second.1).abs() < 1.0 {
                best.1
            } else {
                // Cubic Hermite blend across the transition band.
                let t = (margin / transition).clamp(0.0, 1.0);
                let smooth = t * t * (3.0 - 2.0 * t);
                second.1 * (1.0 - smooth) + best.1 * smooth
            };

            heightmap.set(x, y, h as f32);
        }
    }
}

/// Pull heights toward the nearest discrete level tier. Higher `flatness`
/// gives more distinct plateaus; this is what produces the multi-modal height
/// distribution seen in real WZ2100 maps.
fn apply_level_quantization(
    heightmap: &mut Heightmap,
    config: &GeneratorConfig,
    level_height: f32,
) {
    if config.flatness <= 0.0 || level_height <= 0.0 {
        return;
    }
    let max_height = wz_maplib::constants::TILE_MAX_HEIGHT as f32;
    let pull = config.flatness * 0.32;
    let max_levels = (config.height_levels as f32 - 1.0).max(1.0);

    for h in &mut heightmap.data {
        let level_f = (*h / level_height).clamp(0.0, max_levels);
        let target_level = level_f.round();
        let target = (target_level * level_height).clamp(0.0, max_height);
        *h = *h * (1.0 - pull) + target * pull;
    }
}

fn carve_rivers(
    heightmap: &mut Heightmap,
    network: &NodeNetwork,
    config: &GeneratorConfig,
    seed: u64,
) {
    let w = heightmap.width as i32;
    let h = heightmap.height as i32;
    let s = fold_seed_u32(seed);
    let meander: Fbm<Perlin> = Fbm::new(s.wrapping_add(1337)).set_octaves(4).set_frequency(0.018);

    let river_count = if config.water_spawns >= 3 { 2 } else { 1 };
    let mut ford_centers: Vec<(f32, f32)> = Vec::new();
    for i in 0..network.player_nodes.len() {
        for j in (i + 1)..network.player_nodes.len() {
            let na = &network.nodes[network.player_nodes[i]];
            let nb = &network.nodes[network.player_nodes[j]];
            for step in 1..=11 {
                let t = step as f32 / 12.0;
                ford_centers.push((
                    na.tile_x as f32 + (nb.tile_x as f32 - na.tile_x as f32) * t,
                    na.tile_y as f32 + (nb.tile_y as f32 - na.tile_y as f32) * t,
                ));
            }
        }
    }

    for r_idx in 0..river_count {
        let horizontal = ((s.wrapping_add(r_idx as u32)) & 1) == 0;
        let base_offset = if r_idx == 0 { 0.48_f64 } else { 0.26_f64 };
        let half_width = if config.water_spawns >= 4 { 3.4_f32 } else { 2.5_f32 };
        let bank_width = half_width + 5.5_f32;

        for y in 0..h {
            for x in 0..w {
                let (along, cross, span) = if horizontal {
                    (x as f64, y as f32, h as f64)
                } else {
                    (y as f64, x as f32, w as f64)
                };

                let shift = meander.get([along, (r_idx as f64) * 31.7]) * (span * 0.24);
                let center = (span * base_offset + shift) as f32;
                let dist = (cross - center).abs();

                if dist < bank_width {
                    let near_ford = ford_centers.iter().any(|&(fx, fy)| {
                        let dx = x as f32 - fx;
                        let dy = y as f32 - fy;
                        (dx * dx + dy * dy) < 36.0
                    });

                    let cur = heightmap.get(x as u32, y as u32);
                    if dist <= half_width {
                        let bed = if near_ford { 14.0 } else { 0.0 };
                        heightmap.set(x as u32, y as u32, cur.min(bed));
                    } else {
                        let t = ((dist - half_width) / (bank_width - half_width)).clamp(0.0, 1.0);
                        let smooth = t * t * (3.0 - 2.0 * t);
                        let bank_target = 18.0 + smooth * (cur - 18.0).max(0.0);
                        heightmap.set(x as u32, y as u32, cur.min(bank_target));
                    }
                }
            }
        }
    }
}

fn add_noise_variation(heightmap: &mut Heightmap, config: &GeneratorConfig, seed: u64) {
    const NOISE_AMPLITUDE_FRAC: f32 = 0.62;
    const WARP_STRENGTH: f64 = 0.65;
    const RIDGE_HEIGHT_WEIGHT: f32 = 0.32;
    const RIDGE_SCALE: f64 = 1.05;
    const DETAIL_SCALE: f64 = 1.8;
    const WEIGHT_CONTINENT: f32 = 0.58;
    const WEIGHT_DETAIL: f32 = 0.14;

    let max_height = wz_maplib::constants::TILE_MAX_HEIGHT as f32;
    // Amplitude must let noise cross plateau boundaries for natural-looking
    // features, since real maps use the full height range.
    let amplitude = max_height * NOISE_AMPLITUDE_FRAC * config.height_variation;
    if amplitude < 1.0 {
        return;
    }

    let s = fold_seed_u32(seed);

    let continent: Fbm<Perlin> = Fbm::new(s)
        .set_octaves(6)
        .set_frequency(1.0)
        .set_lacunarity(2.2)
        .set_persistence(0.5);

    // Domain-warp noise breaks up grid alignment.
    let warp_x: Fbm<Perlin> = Fbm::new(s.wrapping_add(100))
        .set_octaves(3)
        .set_frequency(1.5);
    let warp_y: Fbm<Perlin> = Fbm::new(s.wrapping_add(200))
        .set_octaves(3)
        .set_frequency(1.5);

    let ridges: RidgedMulti<Perlin> = RidgedMulti::new(s.wrapping_add(300))
        .set_octaves(4)
        .set_frequency(2.0)
        .set_lacunarity(2.1);

    let detail: Fbm<Perlin> = Fbm::new(s.wrapping_add(400))
        .set_octaves(4)
        .set_frequency(5.0)
        .set_persistence(0.4);

    // Scale tile coords so feature size grows with the map.
    let map_extent = f64::from(config.width.max(config.height));
    let scale = 4.0 / map_extent;

    for y in 0..heightmap.height {
        for x in 0..heightmap.width {
            let nx = f64::from(x) * scale;
            let ny = f64::from(y) * scale;

            let wx = nx + warp_x.get([nx, ny]) * WARP_STRENGTH;
            let wy = ny + warp_y.get([nx, ny]) * WARP_STRENGTH;

            let c = continent.get([wx, wy]);

            // Ridges contribute more at higher elevations to form mountain crests.
            let current = heightmap.get(x, y);
            let height_frac = (current / max_height).clamp(0.0, 1.0);
            let ridge_weight = height_frac * RIDGE_HEIGHT_WEIGHT;
            let r = ridges.get([wx * RIDGE_SCALE, wy * RIDGE_SCALE]);

            let d = detail.get([nx * DETAIL_SCALE, ny * DETAIL_SCALE]);

            let noise =
                c as f32 * WEIGHT_CONTINENT + r as f32 * ridge_weight + d as f32 * WEIGHT_DETAIL;

            heightmap.set(x, y, current + noise * amplitude);
        }
    }
}

/// Particle-based hydraulic erosion (Hans Theobald Beyer's algorithm). Simulates
/// droplets that erode and deposit sediment to create drainage channels and
/// alluvial fans.
fn hydraulic_erosion(heightmap: &mut Heightmap, num_drops: u32, seed: u32) {
    const INERTIA: f32 = 0.05;
    const CAPACITY: f32 = 4.0;
    const DEPOSITION: f32 = 0.3;
    const EROSION: f32 = 0.3;
    const EVAPORATION: f32 = 0.01;
    const MIN_SLOPE: f32 = 0.01;
    const GRAVITY: f32 = 4.0;
    const MAX_LIFE: u32 = 64;
    const BRUSH_RADIUS: f32 = 3.0;

    let w = heightmap.width;
    let h = heightmap.height;
    let mut rng = fastrand::Rng::with_seed(u64::from(seed) ^ 0xE205_1024);

    for _ in 0..num_drops {
        let mut px = rng.f32() * (w as f32 - 4.0) + 2.0;
        let mut py = rng.f32() * (h as f32 - 4.0) + 2.0;
        let mut dx = 0.0_f32;
        let mut dy = 0.0_f32;
        let mut speed = 1.0_f32;
        let mut water = 1.0_f32;
        let mut sediment = 0.0_f32;

        for _ in 0..MAX_LIFE {
            if px < 1.0 || py < 1.0 || px >= (w - 2) as f32 || py >= (h - 2) as f32 {
                break;
            }

            let (gx, gy) = gradient_at(heightmap, px, py);

            // Inertia preserves heading; gradient pulls downhill.
            dx = dx * INERTIA - gx * (1.0 - INERTIA);
            dy = dy * INERTIA - gy * (1.0 - INERTIA);

            let len = (dx * dx + dy * dy).sqrt();
            if len < 1e-4 {
                // Pick a random heading on flat terrain to avoid getting stuck.
                let a = rng.f32() * std::f32::consts::TAU;
                dx = a.cos();
                dy = a.sin();
            } else {
                dx /= len;
                dy /= len;
            }

            let npx = px + dx;
            let npy = py + dy;

            if npx < 1.0 || npy < 1.0 || npx >= (w - 2) as f32 || npy >= (h - 2) as f32 {
                break;
            }

            let old_h = interpolated_height(heightmap, px, py);
            let new_h = interpolated_height(heightmap, npx, npy);
            let h_diff = new_h - old_h;

            // Carrying capacity grows with slope, speed, and water volume.
            let slope = (-h_diff).max(MIN_SLOPE);
            let cap = slope * speed * water * CAPACITY;

            if sediment > cap || h_diff > 0.0 {
                let amount = if h_diff > 0.0 {
                    sediment.min(h_diff)
                } else {
                    (sediment - cap) * DEPOSITION
                };
                deposit_sediment(heightmap, px, py, amount);
                sediment -= amount;
            } else {
                let amount = ((cap - sediment) * EROSION).min(-h_diff);
                erode_terrain(heightmap, px, py, amount, BRUSH_RADIUS);
                sediment += amount;
            }

            speed = (speed * speed + h_diff * GRAVITY).max(0.01).sqrt();
            water *= 1.0 - EVAPORATION;

            px = npx;
            py = npy;
        }
    }
}

fn interpolated_height(hm: &Heightmap, x: f32, y: f32) -> f32 {
    let ix = x.floor() as u32;
    let iy = y.floor() as u32;
    let fx = x - ix as f32;
    let fy = y - iy as f32;

    let h00 = hm.get(ix, iy);
    let h10 = hm.get(ix + 1, iy);
    let h01 = hm.get(ix, iy + 1);
    let h11 = hm.get(ix + 1, iy + 1);

    h00 * (1.0 - fx) * (1.0 - fy) + h10 * fx * (1.0 - fy) + h01 * (1.0 - fx) * fy + h11 * fx * fy
}

fn gradient_at(hm: &Heightmap, x: f32, y: f32) -> (f32, f32) {
    let ix = x.floor() as u32;
    let iy = y.floor() as u32;
    let fx = x - ix as f32;
    let fy = y - iy as f32;

    let h00 = hm.get(ix, iy);
    let h10 = hm.get(ix + 1, iy);
    let h01 = hm.get(ix, iy + 1);
    let h11 = hm.get(ix + 1, iy + 1);

    let gx = (h10 - h00) * (1.0 - fy) + (h11 - h01) * fy;
    let gy = (h01 - h00) * (1.0 - fx) + (h11 - h10) * fx;

    (gx, gy)
}

fn deposit_sediment(hm: &mut Heightmap, x: f32, y: f32, amount: f32) {
    let ix = x.floor() as u32;
    let iy = y.floor() as u32;
    let fx = x - ix as f32;
    let fy = y - iy as f32;

    add_height(hm, ix, iy, amount * (1.0 - fx) * (1.0 - fy));
    add_height(hm, ix + 1, iy, amount * fx * (1.0 - fy));
    add_height(hm, ix, iy + 1, amount * (1.0 - fx) * fy);
    add_height(hm, ix + 1, iy + 1, amount * fx * fy);
}

fn erode_terrain(hm: &mut Heightmap, x: f32, y: f32, amount: f32, radius: f32) {
    let cx = x.round() as i32;
    let cy = y.round() as i32;
    let r = radius.ceil() as i32;

    let mut weights: Vec<(u32, u32, f32)> = Vec::new();
    let mut total = 0.0_f32;

    for bdy in -r..=r {
        for bdx in -r..=r {
            let dist = ((bdx * bdx + bdy * bdy) as f32).sqrt();
            if dist <= radius {
                let px = cx + bdx;
                let py = cy + bdy;
                if px >= 0 && py >= 0 && (px as u32) < hm.width && (py as u32) < hm.height {
                    let w = (1.0 - dist / radius).powi(2);
                    weights.push((px as u32, py as u32, w));
                    total += w;
                }
            }
        }
    }

    if total > 0.0 {
        for &(px, py, w) in &weights {
            add_height(hm, px, py, -amount * w / total);
        }
    }
}

fn add_height(hm: &mut Heightmap, x: u32, y: u32, delta: f32) {
    if x < hm.width && y < hm.height {
        let idx = (y * hm.width + x) as usize;
        hm.data[idx] += delta;
    }
}

/// Thermal erosion: material above the `talus` per-tile drop transfers to
/// lower neighbors, softening overhangs while keeping cliffs intact at high
/// talus values.
fn thermal_erosion(heightmap: &mut Heightmap, iterations: u32, talus: f32) {
    let transfer = 0.4_f32;
    let w = heightmap.width;
    let h = heightmap.height;

    for _ in 0..iterations {
        let snap = heightmap.data.clone();

        for y in 1..h - 1 {
            for x in 1..w - 1 {
                let idx = (y * w + x) as usize;
                let center = snap[idx];

                let neighbors = [
                    (y * w + x - 1) as usize,
                    (y * w + x + 1) as usize,
                    ((y - 1) * w + x) as usize,
                    ((y + 1) * w + x) as usize,
                ];

                let mut max_diff = 0.0_f32;
                let mut total_excess = 0.0_f32;

                for &ni in &neighbors {
                    let diff = center - snap[ni];
                    if diff > talus {
                        total_excess += diff - talus;
                        max_diff = max_diff.max(diff);
                    }
                }

                if total_excess <= 0.0 {
                    continue;
                }

                for &ni in &neighbors {
                    let diff = center - snap[ni];
                    if diff > talus {
                        let frac = (diff - talus) / total_excess;
                        let amount = (max_diff - talus) * transfer * frac * 0.5;
                        heightmap.data[idx] -= amount;
                        heightmap.data[ni] += amount;
                    }
                }
            }
        }
    }
}

/// Drop water regions to near-zero height with cubic-faded shoreline.
fn apply_water(
    heightmap: &mut Heightmap,
    network: &NodeNetwork,
    levels: &LevelAssignment,
    config: &GeneratorConfig,
) {
    let water_radius = network.node_spacing * 3 / 4;

    for (i, node) in network.nodes.iter().enumerate() {
        if !levels.water[i] {
            continue;
        }

        let r = water_radius as i32;
        for wdy in -r..=r {
            for wdx in -r..=r {
                let tx = node.tile_x as i32 + wdx;
                let ty = node.tile_y as i32 + wdy;
                if tx < 0 || ty < 0 {
                    continue;
                }
                let tx = tx as u32;
                let ty = ty as u32;
                if tx >= config.width || ty >= config.height {
                    continue;
                }

                let dist = ((wdx * wdx + wdy * wdy) as f32).sqrt();
                let t = (dist / r as f32).min(1.0);
                let fade = t * t * (3.0 - 2.0 * t);
                let current = heightmap.get(tx, ty);
                heightmap.set(tx, ty, current * fade);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::generator::nodes::build_node_network;
    use crate::generator::terrain::assign_height_levels;

    fn default_config() -> GeneratorConfig {
        GeneratorConfig::default()
    }

    #[test]
    fn test_heightmap_dimensions() {
        let config = GeneratorConfig {
            width: 64,
            height: 96,
            ..default_config()
        };
        let mut rng = fastrand::Rng::with_seed(42);
        let net = build_node_network(&config, &mut rng);
        let la = assign_height_levels(&net, &config, &mut rng);
        let hm = generate(&config, &net, &la, &mut rng);

        assert_eq!(hm.width, 64);
        assert_eq!(hm.height, 96);
        assert_eq!(hm.data.len(), 64 * 96);
    }

    #[test]
    fn test_heights_within_range() {
        let config = default_config();
        let mut rng = fastrand::Rng::with_seed(42);
        let net = build_node_network(&config, &mut rng);
        let la = assign_height_levels(&net, &config, &mut rng);
        let hm = generate(&config, &net, &la, &mut rng);

        let max = wz_maplib::constants::TILE_MAX_HEIGHT as f32;
        for (i, &h) in hm.data.iter().enumerate() {
            assert!(
                (0.0..=max).contains(&h),
                "Height at index {i} is {h}, expected 0..={max}"
            );
        }
    }

    #[test]
    fn test_deterministic_generation() {
        let config = default_config();

        let mut rng1 = fastrand::Rng::with_seed(77);
        let net1 = build_node_network(&config, &mut rng1);
        let la1 = assign_height_levels(&net1, &config, &mut rng1);
        let hm1 = generate(&config, &net1, &la1, &mut rng1);

        let mut rng2 = fastrand::Rng::with_seed(77);
        let net2 = build_node_network(&config, &mut rng2);
        let la2 = assign_height_levels(&net2, &config, &mut rng2);
        let hm2 = generate(&config, &net2, &la2, &mut rng2);

        assert_eq!(hm1.data.len(), hm2.data.len());
        for i in 0..hm1.data.len() {
            assert!(
                (hm1.data[i] - hm2.data[i]).abs() < 0.001,
                "Mismatch at index {i}: {} vs {}",
                hm1.data[i],
                hm2.data[i]
            );
        }
    }

    #[test]
    fn test_water_regions_near_zero() {
        let config = GeneratorConfig {
            water_spawns: 3,
            ..default_config()
        };
        let mut rng = fastrand::Rng::with_seed(42);
        let net = build_node_network(&config, &mut rng);
        let la = assign_height_levels(&net, &config, &mut rng);
        let hm = generate(&config, &net, &la, &mut rng);

        for (i, node) in net.nodes.iter().enumerate() {
            if la.water[i] {
                let h = hm.get(node.tile_x, node.tile_y);
                assert!(
                    h < 10.0,
                    "Water node ({},{}) has height {h}, expected near 0",
                    node.tile_x,
                    node.tile_y
                );
            }
        }
    }

    #[test]
    fn test_flat_map_with_no_variation() {
        let config = GeneratorConfig {
            height_variation: 0.0,
            flatness: 1.0,
            height_levels: 3,
            level_frequency: 0.0,
            ..default_config()
        };
        let mut rng = fastrand::Rng::with_seed(42);
        let net = build_node_network(&config, &mut rng);
        let la = assign_height_levels(&net, &config, &mut rng);
        let hm = generate(&config, &net, &la, &mut rng);

        let mean: f32 = hm.data.iter().sum::<f32>() / hm.data.len() as f32;
        let variance: f32 =
            hm.data.iter().map(|h| (h - mean).powi(2)).sum::<f32>() / hm.data.len() as f32;
        let std_dev = variance.sqrt();

        assert!(
            std_dev < 50.0,
            "Expected low variation, got std_dev={std_dev}"
        );
    }

    #[test]
    fn test_fold_seed_u32_preserves_upper_entropy() {
        // Seeds sharing low 32 bits but differing high bits must fold differently.
        let a = fold_seed_u32(0x0000_0000_DEAD_BEEF);
        let b = fold_seed_u32(0x1234_5678_DEAD_BEEF);
        assert_ne!(a, b, "Upper 32 bits of seed should influence fold");
        assert_eq!(fold_seed_u32(42), fold_seed_u32(42));
    }

    #[test]
    fn test_heightmap_get_set() {
        let mut hm = Heightmap::new(10, 10);
        hm.set(5, 3, 42.5);
        assert!((hm.get(5, 3) - 42.5).abs() < 0.001);

        let _h = hm.get(100, 100);
    }

    #[test]
    fn test_erosion_creates_variation() {
        let config = GeneratorConfig {
            height_variation: 0.8,
            flatness: 0.5,
            ..default_config()
        };
        let mut rng = fastrand::Rng::with_seed(42);
        let net = build_node_network(&config, &mut rng);
        let la = assign_height_levels(&net, &config, &mut rng);
        let hm = generate(&config, &net, &la, &mut rng);

        let min_h = hm.data.iter().copied().fold(f32::MAX, f32::min);
        let max_h = hm.data.iter().copied().fold(f32::MIN, f32::max);
        assert!(
            max_h - min_h > 50.0,
            "Expected meaningful height range, got {min_h}..{max_h}"
        );
    }

    #[test]
    fn test_node_field_respects_levels() {
        let config = GeneratorConfig {
            height_variation: 0.0,
            flatness: 0.0,
            height_levels: 3,
            level_frequency: 1.0,
            ..default_config()
        };
        let mut rng = fastrand::Rng::with_seed(42);
        let net = build_node_network(&config, &mut rng);
        let la = assign_height_levels(&net, &config, &mut rng);
        let hm = generate(&config, &net, &la, &mut rng);

        let max_height = wz_maplib::constants::TILE_MAX_HEIGHT as f32;
        let level_height = max_height / 2.0;

        for (i, node) in net.nodes.iter().enumerate() {
            let expected = if la.water[i] {
                0.0
            } else {
                la.levels[i] as f32 * level_height
            };
            let actual = hm.get(node.tile_x, node.tile_y);
            let diff = (actual - expected).abs();
            // Voronoi center sits close to the node's own level, with slight
            // pull from adjacent cells.
            assert!(
                diff < level_height * 0.6,
                "Node ({},{}) expected ~{expected}, got {actual} (diff={diff})",
                node.tile_x,
                node.tile_y
            );
        }
    }
}

/// Carve an organic, Perlin-meandering, tank-passable ramp corridor between two points.
fn carve_organic_pass(heightmap: &mut Heightmap, x0: i32, y0: i32, x1: i32, y1: i32, seed: u64) {
    let w = heightmap.width as i32;
    let h = heightmap.height as i32;
    let raw_dx = (x1 - x0) as f32;
    let raw_dy = (y1 - y0) as f32;
    let raw_dist = (raw_dx * raw_dx + raw_dy * raw_dy).sqrt().max(1.0);
    // Extend 6 tiles past both endpoints so the ramp punches cleanly through both sides of any cliff wall.
    let x0 = (x0 as f32 - (raw_dx / raw_dist) * 6.0).round() as i32;
    let y0 = (y0 as f32 - (raw_dy / raw_dist) * 6.0).round() as i32;
    let x1 = (x1 as f32 + (raw_dx / raw_dist) * 6.0).round() as i32;
    let y1 = (y1 as f32 + (raw_dy / raw_dist) * 6.0).round() as i32;
    let dx = (x1 - x0) as f32;
    let dy = (y1 - y0) as f32;
    let dist = (dx * dx + dy * dy).sqrt().max(1.0);
    let steps = (dist.ceil() as i32 * 2).max(1);
    let perp_x = -dy / dist;
    let perp_y = dx / dist;

    let meander: Fbm<Perlin> = Fbm::new(fold_seed_u32(seed).wrapping_add(4242))
        .set_octaves(3)
        .set_frequency(0.05);

    let h_start = heightmap.get(x0.clamp(0, w - 1) as u32, y0.clamp(0, h - 1) as u32).max(18.0);
    let h_end = heightmap.get(x1.clamp(0, w - 1) as u32, y1.clamp(0, h - 1) as u32).max(18.0);

    let mut profile = Vec::with_capacity((steps + 1) as usize);
    for s in 0..=steps {
        let t = s as f32 / steps as f32;
        let smooth_t = t * t * (3.0 - 2.0 * t);
        profile.push((h_start + (h_end - h_start) * smooth_t).max(18.0));
    }
    let max_step = 3.2_f32;
    for _pass in 0..8 {
        for i in 1..profile.len() {
            if profile[i] > profile[i - 1] + max_step {
                profile[i] = profile[i - 1] + max_step;
            } else if profile[i] + max_step < profile[i - 1] {
                profile[i - 1] = profile[i] + max_step;
            }
        }
    }

    for s in 0..=steps {
        let t = s as f32 / steps as f32;
        let taper = (t * std::f32::consts::PI).sin();
        let sway = meander.get([f64::from(s) * 0.12, f64::from(x0 + y0) * 0.07]) as f32 * 8.0 * taper;
        let cx = (x0 as f32 + dx * t + perp_x * sway).round() as i32;
        let cy = (y0 as f32 + dy * t + perp_y * sway).round() as i32;
        let target_h = profile[s as usize];

        for oy in -9..=9 {
            for ox in -9..=9 {
                let px = cx + ox;
                let py = cy + oy;
                if px < 1 || py < 1 || px >= w - 1 || py >= h - 1 {
                    continue;
                }
                let r = ((ox * ox + oy * oy) as f32).sqrt();
                if r <= 5.2 {
                    heightmap.set(px as u32, py as u32, target_h);
                } else if r <= 8.2 {
                    let blend = ((r - 5.2) / 3.0).clamp(0.0, 1.0);
                    let cur = heightmap.get(px as u32, py as u32);
                    heightmap.set(px as u32, py as u32, target_h * (1.0 - blend) + cur * blend);
                }
            }
        }
    }
}

/// Flood-fill from player start using WZ2100's real vehicle slope limit (< 52 units/tile)
/// and carve sinuous, ramp-graded passes into every isolated valley, plateau, and player node.
pub(crate) fn ensure_passable_routes(
    heightmap: &mut Heightmap,
    network: &NodeNetwork,
    config: &GeneratorConfig,
) {
    let w = heightmap.width as usize;
    let h = heightmap.height as usize;
    if w < 8 || h < 8 || network.nodes.is_empty() {
        return;
    }

    let sx = (w / 2).clamp(6, w - 7);
    let sy = h.saturating_sub(18).clamp(6, h - 7);
    let edge_h = heightmap.get(sx as u32, sy as u32).max(22.0);
    for oy in -4..=4 {
        for ox in -4..=4 {
            heightmap.set((sx as i32 + ox) as u32, (sy as i32 + oy) as u32, edge_h);
        }
    }

    for &p_idx in &network.player_nodes {
        let px = (network.nodes[p_idx].tile_x as i32).clamp(4, w as i32 - 5);
        let py = (network.nodes[p_idx].tile_y as i32).clamp(4, h as i32 - 5);
        let base_h = heightmap.get(px as u32, py as u32).max(20.0);
        for oy in -3..=3 {
            for ox in -3..=3 {
                heightmap.set((px + ox) as u32, (py + oy) as u32, base_h);
            }
        }
    }

    for attempt in 0..128 {
        let mut playable = vec![false; w * h];
        for y in 1..(h - 1) {
            for x in 1..(w - 1) {
                let h00 = heightmap.get(x as u32, y as u32);
                let h10 = heightmap.get((x + 1) as u32, y as u32);
                let h01 = heightmap.get(x as u32, (y + 1) as u32);
                let h11 = heightmap.get((x + 1) as u32, (y + 1) as u32);
                let min_c = h00.min(h10).min(h01).min(h11);
                let max_c = h00.max(h10).max(h01).max(h11);
                let avg = (h00 + h10 + h01 + h11) * 0.25;
                if (max_c - min_c) < 30.0 && avg >= 10.0 {
                    playable[y * w + x] = true;
                }
            }
        }
        playable[sy * w + sx] = true;

        let mut visited = vec![false; w * h];
        let mut queue = std::collections::VecDeque::new();
        visited[sy * w + sx] = true;
        queue.push_back((sx, sy));

        while let Some((cx, cy)) = queue.pop_front() {
            for (nx, ny) in [
                (cx.wrapping_sub(1), cy),
                (cx + 1, cy),
                (cx, cy.wrapping_sub(1)),
                (cx, cy + 1),
            ] {
                if nx >= 1 && ny >= 1 && nx < w - 1 && ny < h - 1 {
                    let ni = ny * w + nx;
                    if !visited[ni] && playable[ni] {
                        visited[ni] = true;
                        queue.push_back((nx, ny));
                    }
                }
            }
        }

        let mut unreached_player: Option<(usize, usize)> = None;
        for &p_idx in &network.player_nodes {
            let px = (network.nodes[p_idx].tile_x as usize).min(w - 2);
            let py = (network.nodes[p_idx].tile_y as usize).min(h - 2);
            if !visited[py * w + px] {
                unreached_player = Some((px, py));
                break;
            }
        }

        let mut target_island: Option<Vec<(usize, usize)>> = if let Some((px, py)) = unreached_player {
            Some(vec![(px, py)])
        } else {
            let mut comp_seen = visited.clone();
            let mut found = None;
            for y in 2..(h - 2) {
                for x in 2..(w - 2) {
                    let idx = y * w + x;
                    if playable[idx] && !comp_seen[idx] {
                        let mut island = Vec::new();
                        let mut iq = std::collections::VecDeque::new();
                        comp_seen[idx] = true;
                        iq.push_back((x, y));
                        while let Some((qx, qy)) = iq.pop_front() {
                            island.push((qx, qy));
                            for (nx, ny) in [
                                (qx.wrapping_sub(1), qy),
                                (qx + 1, qy),
                                (qx, qy.wrapping_sub(1)),
                                (qx, qy + 1),
                            ] {
                                if nx >= 1 && ny >= 1 && nx < w - 1 && ny < h - 1 {
                                    let ni = ny * w + nx;
                                    if playable[ni] && !comp_seen[ni] {
                                        comp_seen[ni] = true;
                                        iq.push_back((nx, ny));
                                    }
                                }
                            }
                        }
                        if island.len() >= 3 {
                            found = Some(island);
                            break;
                        }
                    }
                }
                if found.is_some() {
                    break;
                }
            }
            found
        };

        let Some(island) = target_island.take() else {
            break;
        };

        let mut best_dist = usize::MAX;
        let mut best_pair = (island.first().copied().unwrap_or((sx, sy)), (sx, sy));
        for &(ix, iy) in island.iter().step_by(2) {
            for y in 1..(h - 1) {
                for x in 1..(w - 1) {
                    if visited[y * w + x] {
                        let dx = x.abs_diff(ix);
                        let dy = y.abs_diff(iy);
                        let d2 = dx * dx + dy * dy;
                        if d2 < best_dist {
                            best_dist = d2;
                            best_pair = ((ix, iy), (x, y));
                        }
                    }
                }
            }
        }

        carve_organic_pass(
            heightmap,
            (best_pair.0).0 as i32,
            (best_pair.0).1 as i32,
            (best_pair.1).0 as i32,
            (best_pair.1).1 as i32,
            config.seed.wrapping_add(attempt as u64 * 997),
        );
    }
}