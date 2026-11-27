#![allow(dead_code, unused_imports, unused_variables)]

pub mod app;
pub mod config;
pub mod generator;
pub mod tools;

use std::ffi::{CStr, c_char};
use std::io::Cursor;
use std::path::Path;

use config::Tileset;
use generator::{GeneratorConfig, ProgressReporter};
use tools::MirrorMode;
use wz_maplib::OutputFormat;
use wz_maplib::io_wz::{save_to_wz_archive, save_to_wz_writer};

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct WzMapGenParams {
    pub seed: u64,
    pub width: u32,
    pub height: u32,
    pub players: u8,
    pub tileset: u8,         // 0 = Arizona, 1 = Urban, 2 = Rockies
    pub symmetry: u8,        // 0 = None, 1 = Vertical, 2 = Horizontal, 3 = Both, 4 = Diagonal, 5 = Central
    pub water_spawns: u8,    // 0..=5
    pub scavengers: u8,      // 0 = false, 1 = true
    pub scavenger_bases: u8, // 0..=8
    pub height_levels: u8,   // 3..=5
    pub base_oil: u8,        // 0..=16
    pub extra_oil: u8,       // 0..=99
    pub trucks_per_player: u8,
    pub feature_density: f32,
    pub height_variation: f32,
    pub flatness: f32,
}

fn build_config(params: WzMapGenParams, map_name: String) -> GeneratorConfig {
    let tileset = match params.tileset {
        1 => Tileset::Urban,
        2 => Tileset::Rockies,
        _ => Tileset::Arizona,
    };
    let symmetry = match params.symmetry {
        0 => MirrorMode::None,
        2 => MirrorMode::Horizontal,
        3 => MirrorMode::Both,
        4 => MirrorMode::Diagonal,
        5 => MirrorMode::Central,
        _ => MirrorMode::Vertical,
    };

    GeneratorConfig {
        map_name,
        width: params.width.clamp(48, 250),
        height: params.height.clamp(48, 250),
        tileset,
        players: params.players.clamp(2, 10),
        symmetry,
        height_levels: params.height_levels.clamp(3, 5),
        base_level: -1,
        level_frequency: 0.6,
        height_variation: params.height_variation.clamp(0.0, 1.0),
        flatness: params.flatness.clamp(0.0, 1.0),
        water_spawns: params.water_spawns.clamp(0, 5),
        base_oil: params.base_oil.clamp(0, 16),
        extra_oil: params.extra_oil.clamp(0, 99),
        oil_cluster_min: 1,
        oil_cluster_max: 3,
        trucks_per_player: params.trucks_per_player.clamp(0, 15),
        scatter_features: params.feature_density > 0.0,
        feature_density: params.feature_density.clamp(0.0, 1.0),
        oil_drums: 6,
        scavengers: params.scavengers != 0,
        scavenger_bases: params.scavenger_bases.clamp(0, 8),
        seed: params.seed,
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn wz_generate_map_wz(
    params: WzMapGenParams,
    map_name: *const c_char,
    out_wz_path: *const c_char,
) -> i32 {
    if out_wz_path.is_null() {
        return -1;
    }
    let out_str = match unsafe { CStr::from_ptr(out_wz_path) }.to_str() {
        Ok(s) => s,
        Err(_) => return -2,
    };
    let name_str = if !map_name.is_null() {
        unsafe { CStr::from_ptr(map_name) }
            .to_str()
            .unwrap_or("UsaStateMap")
            .to_string()
    } else {
        "UsaStateMap".to_string()
    };

    let cfg = build_config(params, name_str);
    let reporter = ProgressReporter::noop();
    let Ok(wz_map) = generator::pipeline::generate_map(&cfg, &reporter) else {
        return -3;
    };

    if save_to_wz_archive(&wz_map, Path::new(out_str), OutputFormat::Ver3).is_err() {
        return -4;
    }
    0
}

#[unsafe(no_mangle)]
pub extern "C" fn wz_generate_map_mem(
    params: WzMapGenParams,
    map_name: *const c_char,
    out_buf: *mut *mut u8,
    out_len: *mut usize,
) -> i32 {
    if out_buf.is_null() || out_len.is_null() {
        return -1;
    }
    let name_str = if !map_name.is_null() {
        unsafe { CStr::from_ptr(map_name) }
            .to_str()
            .unwrap_or("UsaStateMap")
            .to_string()
    } else {
        "UsaStateMap".to_string()
    };

    let cfg = build_config(params, name_str);
    let reporter = ProgressReporter::noop();
    let Ok(wz_map) = generator::pipeline::generate_map(&cfg, &reporter) else {
        return -3;
    };

    let Ok(cursor) = save_to_wz_writer(&wz_map, Cursor::new(Vec::new()), OutputFormat::Ver3) else {
        return -4;
    };

    let mut bytes = cursor.into_inner();
    bytes.shrink_to_fit();
    let len = bytes.len();
    let ptr = bytes.as_mut_ptr();
    std::mem::forget(bytes);

    unsafe {
        *out_buf = ptr;
        *out_len = len;
    }
    0
}

#[unsafe(no_mangle)]
pub extern "C" fn wz_free_map_mem(ptr: *mut u8, len: usize) {
    if !ptr.is_null() && len > 0 {
        unsafe {
            let _ = Vec::from_raw_parts(ptr, len, len);
        }
    }
}
