pub mod heightmap;
pub mod nodes;
pub mod pipeline;
pub mod placement;
pub mod terrain;
pub mod texturing;

use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::{Arc, Mutex};

use crate::config::Tileset;
use crate::tools::MirrorMode;

#[derive(Debug, Clone)]
pub struct GeneratorConfig {
    pub map_name: String,
    pub width: u32,
    pub height: u32,
    pub tileset: Tileset,
    pub players: u8,
    pub symmetry: MirrorMode,
    pub height_levels: u8,
    pub base_level: i8,
    pub level_frequency: f32,
    pub height_variation: f32,
    pub flatness: f32,
    pub water_spawns: u8,
    pub base_oil: u8,
    pub extra_oil: u8,
    pub oil_cluster_min: u8,
    pub oil_cluster_max: u8,
    pub trucks_per_player: u8,
    pub scatter_features: bool,
    pub feature_density: f32,
    pub oil_drums: u8,
    pub scavengers: bool,
    pub scavenger_bases: u8,
    pub seed: u64,
}

impl Default for GeneratorConfig {
    fn default() -> Self {
        Self {
            map_name: "GeneratedMap".to_string(),
            width: 128,
            height: 128,
            tileset: Tileset::Arizona,
            players: 2,
            symmetry: MirrorMode::Vertical,
            height_levels: 4,
            base_level: -1,
            level_frequency: 0.6,
            height_variation: 0.7,
            flatness: 0.3,
            water_spawns: 0,
            base_oil: 4,
            extra_oil: 6,
            oil_cluster_min: 1,
            oil_cluster_max: 3,
            trucks_per_player: 4,
            scatter_features: true,
            feature_density: 0.3,
            oil_drums: 6,
            scavengers: true,
            scavenger_bases: 3,
            seed: 0,
        }
    }
}

pub type GeneratorResult = anyhow::Result<wz_maplib::io_wz::WzMap>;

pub struct ProgressReporter {
    progress: Arc<AtomicU32>,
    label: Arc<Mutex<String>>,
}

impl ProgressReporter {
    pub fn noop() -> Self {
        Self {
            progress: Arc::new(AtomicU32::new(0)),
            label: Arc::new(Mutex::new(String::new())),
        }
    }

    pub fn set(&self, step: &str, fraction: f32) {
        if let Ok(mut l) = self.label.lock() {
            *l = step.to_string();
        }
        self.progress
            .store((fraction * 1000.0) as u32, Ordering::Relaxed);
    }
}
