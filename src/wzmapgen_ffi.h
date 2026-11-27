#pragma once
#include <cstddef>
#include <cstdint>

extern "C" {
    struct WzMapGenParams {
        uint64_t seed;
        uint32_t width;
        uint32_t height;
        uint8_t players;
        uint8_t tileset;         // 0 = Arizona, 1 = Urban, 2 = Rockies
        uint8_t symmetry;        // 0 = None, 1 = Vertical, 2 = Horizontal, 3 = Both, 4 = Diagonal, 5 = Central
        uint8_t water_spawns;    // 0..=5
        uint8_t scavengers;      // 0 = false, 1 = true
        uint8_t scavenger_bases; // 0..=8
        uint8_t height_levels;   // 3..=5
        uint8_t base_oil;        // 0..=16
        uint8_t extra_oil;       // 0..=99
        uint8_t trucks_per_player;
        float feature_density;
        float height_variation;
        float flatness;
    };

    int32_t wz_generate_map_wz(
        WzMapGenParams params,
        const char* map_name,
        const char* out_wz_path
    );

    int32_t wz_generate_map_mem(
        WzMapGenParams params,
        const char* map_name,
        uint8_t** out_buf,
        size_t* out_len
    );

    void wz_free_map_mem(uint8_t* ptr, size_t len);
}
