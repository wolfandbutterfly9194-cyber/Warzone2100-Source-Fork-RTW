# Warzone 2120: Blue Project — Design & Architecture Document

## 1. Repository & Build Overview
* **Repository:** `https://github.com` (`main` branch)
* **Upstream Base:** Warzone 2100 v4.7.0 (custom `data/base/texpages/bdrops/backdrop0..6.png`, stripped vanilla logo, uppercase main menu: `GLOBAL RECLAMATION CAMPAIGN`, `OPTIONS`, `EDITOR SUITE`, `QUIT`)
* **Windows Build Pipeline:** CMake + MSVC Release (`build/src/Release/warzone2100.exe`) linked against prebuilt Rust static library `3rdparty/wzmapeditor/target/release/wzmapgen_ffi.lib`

---

## 2. USA Risk-Style Overworld Campaign & Procedural Mapgen
* **Overworld Campaign (`src/usa_campaign_state.h/.cpp`, `src/usa_overworld_ui.h/.cpp`):**
  * 49 territories (48 contiguous US states + offshore `Motherbase [MB]`), custom faction name + 8 AI-excluded colors, 1 invasion per turn (`END TURN` collects power income), 10-slot expeditionary loadout manifest, and persistent per-territory base saves (`usa_campaign/usa_campaign_save.txt` and `usa_campaign/bases/<CODE>.base`).
* **Procedural Map Generation (`3rdparty/wzmapeditor/crates/wzmapgen-ffi`, `src/wzmapgen_ffi.h`):**
  * Deterministic per-state `144x144` maps (Arizona/Urban/Rockies tilesets) loaded via `setSpecialInMemoryMap()` (`MB` loads `2p-TMarz`).
* **Battle Setup & ScavGen (`src/usa_battle_setup.h/.cpp`, `src/usa_scav_gen.h/.cpp`):**
  * Vanilla+ Alpha 1 starting tech, beachhead LZ selection + kinematic Invasion Dropship unloading, and 5 escalating Scavenger waves after a 300s awareness timer.

---

## 3. Command Avatar (`C-AVATAR`), Skill Tree & Tac-Ops ARPG Loot System
* **Unit Designer 2.0 & Command Avatar (`src/usa_unit_editor.h/.cpp`, `src/design.cpp`):**
  * 4 hull tiers (`1T` Standard, `2T` Double-Wide, `3T` Assault Wedge, `4T` Siege Platform), up to 4 fused sub-hulls, surface-raycast turret placement (`MAX_WEAPONS 4`), and `Sk-Rush` Combat Simulator (`bUsaSimulatorMode`).
  * `Body14SUP` (Dragon Chassis) reserved exclusively for the **Command Avatar** (`AVATAR GARAGE` + `SKILL TREE` modal overlay on the `C-AVATAR` tab).
* **Tac-Ops Mode & ARPG Weapon Inventory (`src/usa_campaign_state.cpp`, `src/combat.cpp`, `src/action.cpp`):**
  * Isolated to **Tac-Ops** (`bUsaTacOpsMode`, accessible via the `TAC-OPS` button next to `SECTOR` on the World Map).
  * 5 ARPG rarity tiers (`Common`, `Uncommon`, `Rare`, `Epic`, `Legendary`) rolling randomized stat buffs across **Damage, ROF, Armor Penetration, Range, and Turret Rotation**, plus 4 special effects on Rare+ drops (**High Explosive**, **Incendiary**, **Electrical**, **Double Shot**) and a category-organized **`EQUIP AVATAR`** screen.

---

## 4. Custom Base Structures, `2048x2048` Atlas & Truck Build HUD
* **Hab Unit Complex (`A0HabTower` — `hab_tower.pie` & `hab_tower_mk2.pie`):**
  * **Stage 1 (`hab_tower.pie`):** High-rise residential tower (`HAB UNIT 1`) with 7 glowing blue/purple neon window rows, 3D window brow/sill ledges, 4-column subdivided ribbed concrete base plinth & upper crown band, cantilevered double sci-fi bulkhead entrance lobby, rooftop yellow-ringed `H` helipad with railed stairs + single-bulkhead roof access penthouse, and 6-sided 3D flowering shrubbery perimeter gardens—paired on a weathered black tarmac compound pad (`raised concrete hump curb`) with an unattached ground-level **Administration Building** (clerestory windows, front bulkhead awning, roof access hatch, parabolic satellite dish, and 4 staggered comms antennae).
  * **Stage 2 Upgrade (`hab_tower_mk2.pie`):** Triggered vanilla-style by selecting Trucks and clicking an existing Hab Unit Tower (`SS_BEING_BUILT` rising blue construction animation from 50% to 100%). Expands the tarmac compound uniformly and constructs **`HAB UNIT 2`** connected via an enclosed **ground corridor**, **mid-height glass skybridge**, and **rooftop railing scaffold walk-bridge** leading to a **rooftop Children's Park** (safety turf court, slide, twin swingset, merry-go-round) bordered by 3D flowering shrubs.
* **Asphalt Road Tile (`A0RoadTile` — `hab_road.pie` / `HabTarmac.png`):**
  * `1x1` weathered asphalt road tile with tire wear tracks, surface grain, and yellow dashed center striping engineered to sit flush with the Hab Complex tarmac compound.
* **High-Resolution Texture Atlas (`data/mp/texpages/HabComplex2048.png`):**
  * `2048x2048` atlas separating the 4 tower wall bays (`512x1024` each) from isolated `512x512` material quadrants (Helipad, Children's Park Turf & Play Swatches, Flowering Shrubbery, Dark Garden Soil, Weathered Tarmac, Ribbed Concrete, Single/Double Chamfered Bulkhead Doors, and Brushed Titanium Roof Decking) to eliminate mipmap bleed.
* **Custom Structures HUD Drawer (`src/usa_metagame_bridge.cpp`):**
  * Compact **Blue Star + Hammer** icon docked beside the bottom-left command reticule when Trucks are selected, opening an opaque dark-grey drawer for **`HAB UNIT TOWER (3x2)`** and **`ASPHALT ROAD (1x1)`**.
