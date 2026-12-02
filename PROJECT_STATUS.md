# Warzone 2120: Blue Project — Game Design & Architecture Document

**Repository:** `https://github.com`  
**Status:** Active Development — Core Loop, Command Avatar ARPG Loot/Inventory & Tac-Ops Console Functional  

---

## 1. High-Level Vision & Core Pillars
**Warzone 2120: Blue Project** transforms *Warzone 2100* into a persistent grand-strategy and tactical action-RTS campaign set across a 50-state North American theater:
- **Strategic Overworld Campaign (`src/usa_overworld_ui.cpp`, `src/usa_campaign_state.cpp`)**: Turn-based territorial conquest across 50 US states/sectors with persistent base layouts, power economy, strategic research, expeditionary unit design, and **Tac-Ops** special operations.
- **Persistent Base & Defense Architecture (`src/usa_metagame_bridge.cpp`)**: Player-built structures and defensive emplacements are serialized per territory (`usa_campaign/bases/<STATE>.base`) and restored automatically on re-entry or enemy counter-attacks.
- **Command Avatar (`Body14SUP` — Dragon Command Chassis)**: A persistent hero commander unit (`Command Avatar`) with live XP leveling (`1–100`), 6-stat attribute allocation, active **Rapid Fire Salvo** skill, a dedicated **Skill Tree**, a **3D Avatar Garage**, and a **5-Tier ARPG Weapon Armory (`EQUIP AVATAR`)** exclusive to **Tac-Ops**.
- **In-Engine Creation Suite (`src/usa_unit_editor.cpp`, `src/frontend.cpp`)**: Integrated **Unit Designer 2.0**, **Command Unit Editor**, **Mapgen**, and a live **Combat Sandbox Simulator** with instant scavenger squad/horde spawning and clean return-to-origin routing.

---

## 2. Implemented Systems & Recent Milestones

### A. Command Avatar (`C-AVATAR`) & 5-Tier ARPG Weapon Loot System
- **5 ARPG Rarity Tiers (`AvatarWeaponRarity`)**:
  - **Common** (White): `0–1` random stat boosted by `+3%` to `+8%`.
  - **Uncommon** (Green): `2` random stats boosted by `+10%` to `+20%`.
  - **Rare** (Blue): `3` random stats boosted by `+22%` to `+38%` + **1 Special Combat Affix**.
  - **Epic** (Purple): `4` random stats boosted by `+40%` to `+60%` + **1 Special Combat Affix**.
  - **Legendary** (Gold): All `5` stats boosted by `+65%` to `+100%` + **1 Special Combat Affix**.
- **5 Scalable Weapon Attributes**:
  1. **Damage (`bonusDamagePct`)** — scales projectile impact damage in `src/combat.cpp`.
  2. **Rate of Fire (`bonusRofPct`)** — reduces `firePause` cooldown in `src/combat.cpp`.
  3. **Armor Penetration (`bonusArmorPenPct`)** — reduces effective target armor up to `95%` in `src/combat.cpp`.
  4. **Range (`bonusRangePct`)** — scales short and long weapon engagement range in `src/combat.cpp`.
  5. **Turret Rotation (`bonusRotPct`)** — scales turret tracking rotation rate (`rotRate`) in `src/action.cpp`.
- **Rare+ Special Combat Affixes (`AvatarWeaponAffix`)**:
  - **High Explosive**: `+40%` bonus high-explosive impact damage.
  - **Incendiary**: `+30%` thermal incendiary damage bonus.
  - **Electrical**: Arc lightning chains to up to `2` nearby enemy droids within `3` tiles on hit.
  - **Double Shot**: Immediately fires a second bonus projectile (`+25` tick offset) on every attack.
- **`EQUIP AVATAR` Category Armory (`src/usa_overworld_ui.cpp`)**:
  - Accessible from the **`C-AVATAR`** tab alongside **`AVATAR GARAGE`** and **`SKILL TREE`**.
  - Organizes all looted weapons into **6 categories** (*Machineguns*, *Cannons*, *Rockets*, *Missiles*, *Energy / Laser*, *Flamer / Mortar*) with rarity borders, exact rolled stat percentages, special affix callouts, and 3-slot turret assignment (`SLOT 1`, `SLOT 2`, `SLOT 3`) persisted in `usa_campaign_save.txt`.
- **Tac-Ops Mode Isolation (`bUsaTacOpsMode`)**:
  - Weapon loot drops (`usaTryDropTacOpsLoot`) and live HUD loot toast notifications (`[TAC-OPS DROP]`) trigger exclusively during **Tac-Ops** operations, keeping standard overworld campaign battles separate.

### B. Overworld Console & Navigation (`src/usa_overworld_ui.cpp`)
- **5-Tab Strategic Console**: **`SECTOR`** | **`TAC-OPS`** | **`RESEARCH`** | **`DESIGN`** | **`C-AVATAR`**.
- **Clean Menu & Editor Transitions (`src/frontend.cpp`, `src/usa_overworld_ui.cpp`)**:
  - Quitting from the USA World Map calls `changeTitleMode(TITLE)` so the Main Menu renders cleanly without greyed-out overlays.
  - Exiting the Combat Simulator returns directly to whichever editor launched it (**USA Overworld `AVATAR GARAGE`** vs. **Main Menu `EDITOR SUITE`**).
  - Clean simulator sandbox initialization with zero pre-spawned enemy target clutter and working HUD controls (`SPAWN SCAV SQUAD (8)`, `SPAWN SCAV HORDE (24)`, `KILL ALL ENEMIES`, `LEAVE SIMULATION`).

---

## 3. Next Planned Milestones
1. **Tac-Ops Mission Launcher & Deployment Loop**:
   - Build out the **`TAC-OPS`** tab mission selector (difficulty tiers, enemy factions, wave/boss encounters, and extraction rules) that sets `bUsaTacOpsMode = true` so players can deploy their Command Avatar and farm 5-tier weapon loot drops live.
2. **Interactive Tech Tree Integration (`RESEARCH` Tab)**:
   - Connect the **`RESEARCH`** tab to an interactive visual tech tree supporting custom pre-vanilla and post-vanilla research nodes.