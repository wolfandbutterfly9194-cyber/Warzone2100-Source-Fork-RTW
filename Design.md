# Warzone 2100: Global Reclamation — System Design (`DESIGN.md`)

## 1. Continental USA Strategic Overworld (`usa_overworld_ui.cpp`, `usa_campaign_state.cpp`)
- **Interactive 48-State Map**: Real-time radar sweep, state ownership colors, troop counts, PWR income yields, and sector tactical previews.
- **Right Command Console (5 Tabs)**:
  1. **`SECTOR`**: Inspect sector owner, PWR yield, combat map, and enter Base Command & Garrison.
  2. **`TAC-OPS`**: Launch Tactical Operations (Tier 1–5) to earn PWR, Tech Scrap, Hero XP, and recovered armament loot drops.
  3. **`RESEARCH`**: Unlock campaign technologies using Tech Scrap.
  4. **`MF DESIGN` (Main Force Design)**: Launches **Unit Designer 2.0** directly from the World Map (and Editor Suite) with streamlined chassis selection (**Tiger Super**, **Retribution**, **Bug Heavy**) and manual 3D hull turret placement.
  5. **`C-AVATAR`**:
     - **Avatar Selector (`<` / `>`)**: Cycle through up to **10 saved/deployed Command Avatars**, dynamically updating the active Avatar blueprint (`campaign/command_avatar.json`), mounted Main Gun, full turret list, and live hover tooltips (`DMG`, `RNG`, `ROF`, loot rolls, and special affixes).
     - **Live Enhanced Stat Bars**: Displays real-time **HP, Armor, Attack Damage, Range, Fire Rate, and Speed** numbers with **dark blue embossed progress bars** scaling with Avatar level, spent attribute points, and equipped loot bonuses.
     - **`AVATAR GARAGE`**: Full 3D hull & chassis customizer (`BodyUltra6` variants, 6/12 turret capacity, Main Gun & secondary turret hardpoints, and combat simulator).
     - **`SKILL TREE`**: Spend PWR on multi-tier Command Avatar upgrades.
     - **`EQUIP AVATAR` (3D Avatar Loot Garage)**: Edited 3D Garage dedicated to equipping recovered loot weapons—features a **Deployed Avatars (Max 10)** selector, **3D Main Gun Loot Gallery**, **3D Secondary Loot Armory** with red `[X]` item deletion, manual **3D hull snap placement (`LMB` / `RMB`)**, and **`SAVE TURRET LAYOUT`**.
- **Fresh Campaign Reset**: Starting a new campaign (`initDefault()`) resets map ownership, turn/PWR/Tech Scrap, Command Avatar level (`LVL 1`), unspent & spent stat points, and all earned/equipped loot.

## 2. Tactical Operations, Loot System & In-Stage Debriefing (`usa_metagame_bridge.cpp`)
- **Loot Rarity & Affixes**: Recovered armaments drop across **Common, Uncommon, Rare, Epic, and Legendary** tiers with bonus percentage stat rolls (`+DMG`, `+ROF`, `+PEN`, `+RNG`, `+ROT`) and special affixes (**High Explosive, Incendiary, Electrical, Double Shot**).
- **Rare Main Gun Loot Pool**: Main Guns (`Vulcan Autocannon`, `Titan Siege Cannon`, `Heavy Lance Battery`, `Salvo Rocket Battery`, `Hellfire Inferno`, `Hyper-Gauss Railgun`, `Nova Plasma Cannon`) drop at a **10% rare drop rate** relative to standard secondary turret loot (`90%`).
- **In-Stage Debriefing Overlay**: Clearing all enemies on a Tac-Op (via combat or `[TEST] NUKE ALL ENEMIES` / `Ctrl+K`) immediately triggers the **OPERATION SUCCEEDED** debriefing screen directly **on the active stage**, displaying gained PWR, Tech Scrap, and all 5 recovered loot cards until clicking **`RETURN TO WORLD MAP`**.