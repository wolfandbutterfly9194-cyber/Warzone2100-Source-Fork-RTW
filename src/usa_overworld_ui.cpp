#include <fstream>
#include "wzmapgen_ffi.h"
extern bool bUsaSimulatorMode;
#include <array>
#include "usa_overworld_ui.h"
#include "levels.h"
extern LEVEL_LIST psLevels;
#include "usa_campaign_state.h"
#include "usa_battle_setup.h"
#include "usa_metagame_bridge.h"

#include "lib/framework/frame.h"
#include "lib/framework/input.h"
#include "lib/framework/physfs_ext.h"
#include "lib/ivis_opengl/pieblitfunc.h"
#include "lib/ivis_opengl/bitimage.h"
#include "intimage.h"
#include "frend.h"
#include <physfs.h>
#include "lib/framework/frameresource.h"
#include "intfac.h"
#include "lib/ivis_opengl/textdraw.h"
#include "lib/ivis_opengl/screen.h"
#include "lib/widget/widget.h"

#include "frontend.h"
#include "clparse.h"
extern std::string challengeName;
#include "main.h"
#include "multiint.h"
#include "multiplay.h"
#include "titleui/titleui.h"


#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>

namespace
{
    int activeRightTab = 0; // 0=SECTOR, 1=RESEARCH, 2=DESIGN, 3=GENERAL
    bool systemMenuOpen = false;
    bool generalDesignBayOpen = false;
    bool avatarSkillTreeOpen = false;
    bool equipAvatarOpen = false;
}
bool gUsaShowTacOpsCompletionScreen = false;
namespace {
    int equipAvatarCategory = 0; // 0=MG, 1=Cannon, 2=Rocket, 3=Missile, 4=Energy, 5=Flamer/Mortar
    int equipAvatarTargetSlot = 0; // 0=Slot 1, 1=Slot 2, 2=Slot 3


    int generalDesignCategory = 0;
    int selBodyIdx = 1;
    int selPropIdx = 1;
    int selWeapIdx = 1;
    std::string overworldStatus = "Click any state on the USA map to inspect, build your base, or invade.";

    bool hitRect(int mx, int my, int x, int y, int w, int h)
    {
        return mx >= x && mx <= (x + w) && my >= y && my <= (y + h);
    }

    void drawPanelBox(int x, int y, int w, int h, PIELIGHT fill, PIELIGHT border)
    {
        pie_UniTransBoxFill(x, y, x + w, y + h, fill);
        iV_Box(x, y, x + w, y + h, border);
    }

    void drawActionBtn(int x, int y, int w, int h, const std::string& label, PIELIGHT fill, PIELIGHT border)
    {
        drawPanelBox(x, y, w, h, fill, border);
        iV_SetTextColour(WZCOL_WHITE); { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(label.c_str(), static_cast<float>(x + 10), static_cast<float>(y + (h / 2) + 4), font_regular); }
    }

    void launchStateMission(int targetIdx, bool isBaseMode)
    {
        UsaCampaignState& camp = getUsaCampaignState();
        if (targetIdx < 0 || targetIdx >= static_cast<int>(camp.states.size())) return;

        camp.activeTargetIndex = targetIdx;
        camp.activeSessionIsBaseMode = isBaseMode;
        camp.activeSessionIsDefense = false;
        camp.saveToPhysfs();

        rebuildSearchPath(mod_multiplay, true);
        SPinit(LEVEL_TYPE::SKIRMISH);

        const Territory& target = camp.states[targetIdx];
        bool isScav = (!isBaseMode && isUsaScavFaction(target.owner));

        // Deterministic per-state seed so every US state generates its own unique wzmapeditor landscape
        uint64_t stateSeed = 14695981039346656037ULL;
        for (char c : target.code) { stateSeed = (stateSeed ^ static_cast<uint64_t>(c)) * 1099511628211ULL; }
        stateSeed ^= static_cast<uint64_t>(targetIdx + 1) * 2654435761ULL;

        // State-accurate biome & terrain profile
        uint8_t tilesetId = 2; // Rockies default
        uint8_t waterCount = 1;
        float hVar = 0.72f;
        float flatAmt = 0.30f;
        float featDens = 0.35f;

        const std::string& sc = target.code;
        if (sc == "NY" || sc == "NJ" || sc == "IL" || sc == "MA" || sc == "PA" || sc == "OH" ||
            sc == "MI" || sc == "CT" || sc == "RI" || sc == "MD" || sc == "DE" || sc == "IN")
        {
            tilesetId = 1; // Urban
            waterCount = (sc == "MI" || sc == "NY" || sc == "NJ" || sc == "RI" || sc == "MD" || sc == "IL") ? 2 : 1;
            hVar = 0.72f;
            flatAmt = 0.28f;
            featDens = 0.40f;
        }
        else if (sc == "AZ" || sc == "NV" || sc == "UT" || sc == "NM" || sc == "TX" || sc == "CA" ||
                 sc == "OK" || sc == "KS" || sc == "NE" || sc == "SD" || sc == "ND" || sc == "IA" ||
                 sc == "MO" || sc == "AR" || sc == "FL" || sc == "HI" || sc == "LA" || sc == "SC" ||
                 sc == "GA" || sc == "AL" || sc == "MS")
        {
            tilesetId = 0; // Arizona
            if (sc == "FL" || sc == "HI" || sc == "LA" || sc == "MS" || sc == "SC") { waterCount = 4; hVar = 0.50f; }
            else if (sc == "KS" || sc == "NE" || sc == "OK" || sc == "IA" || sc == "ND") { waterCount = 1; waterCount = 2; hVar = 0.65f; flatAmt = 0.30f; }
            else { waterCount = 1; waterCount = 2; hVar = 0.88f; flatAmt = 0.18f; }
        }
        else
        {
            tilesetId = 2; // Rockies / Alpine / Forest
            waterCount = (sc == "MN" || sc == "WI" || sc == "WA" || sc == "ME" || sc == "AK") ? 3 : 2;
            hVar = 0.96f;
            flatAmt = 0.14f;
            featDens = 0.45f;
        }

        if (bUsaTacOpsMode) {
            stateSeed = static_cast<uint32_t>(SDL_GetTicks() ^ (camp.turn * 7919u) ^ (camp.general.nextItemUid * 104729u) ^ 0xA5A51234u);
            tilesetId = ((stateSeed % 2u) == 0u) ? 0 : 2; flatAmt = 0.68f; hVar = 0.35f; waterCount = 0;
            usaClearTacOpsSessionDrops();
        }
        WzMapGenParams genParams{};
        genParams.seed = stateSeed;
        genParams.width = bUsaTacOpsMode ? 80 : 144;
        genParams.height = bUsaTacOpsMode ? 176 : 144;
        genParams.players = 2;
        genParams.tileset = tilesetId;
        genParams.symmetry = 0; // Organic asymmetrical natural terrain
        genParams.water_spawns = waterCount;
        genParams.scavengers = (isScav || bUsaTacOpsMode) ? 1 : 0;
        genParams.scavenger_bases = bUsaTacOpsMode ? 1 : (isScav ? 4 : 1);
        genParams.height_levels = 5;
        genParams.base_oil = 4;
        genParams.extra_oil = 10;
        genParams.trucks_per_player = bUsaTacOpsMode ? 0 : 2;
        genParams.feature_density = featDens;
        genParams.height_variation = hVar;
        genParams.flatness = flatAmt;

        std::string genMapName = bUsaTacOpsMode ? ("USA_TACOP_" + std::to_string(stateSeed & 0xFFFFFu)) : ((target.code == "MB") ? "2p-TMarz" : ("USA_" + target.code + "_" + std::to_string(stateSeed & 0xFFFFu)));
        clearSpecialInMemoryMap();

        uint8_t* memPtr = nullptr;
        size_t memLen = 0;
        LEVEL_DATASET* psLev = nullptr;
        if (target.code == "MB" && !bUsaTacOpsMode)
        {
            std::ifstream mf("C:/Games/2p-TMarz.wz", std::ios::binary);
            if (mf)
            {
                std::vector<uint8_t> wzBytes((std::istreambuf_iterator<char>(mf)), std::istreambuf_iterator<char>());
                if (!wzBytes.empty() && setSpecialInMemoryMap(std::move(wzBytes)))
                {
                    for (LEVEL_DATASET* lv : psLevels)
                    {
                        if (lv && lv->realFileName != nullptr &&
                            std::string(lv->realFileName).rfind("<in-memory>::mapArchive::", 0) == 0)
                        {
                            psLev = lv;
                            break;
                        }
                    }
                }
            }
            if (!psLev) psLev = levFindDataSet("2p-TMarz");
        }
        else if (wz_generate_map_mem(genParams, genMapName.c_str(), &memPtr, &memLen) == 0 && memPtr != nullptr && memLen > 0)
        {
            std::vector<uint8_t> wzBytes(memPtr, memPtr + memLen);
            wz_free_map_mem(memPtr, memLen);
            if (setSpecialInMemoryMap(std::move(wzBytes)))
            {
                for (LEVEL_DATASET* lv : psLevels)
                {
                    if (lv && lv->realFileName != nullptr &&
                        std::string(lv->realFileName).rfind("<in-memory>::mapArchive::", 0) == 0)
                    {
                        psLev = lv;
                        break;
                    }
                }
            }
        }

        std::string resolvedMap = psLev ? psLev->pName : genMapName;
        if (camp.states[targetIdx].wzMap != resolvedMap)
        {
            camp.states[targetIdx].wzMap = resolvedMap;
            camp.saveToPhysfs();
        }

        int maxP = (psLev && psLev->players >= 2 && psLev->players <= 8) ? psLev->players : 2;
        std::string enemyName = bUsaTacOpsMode ? "Scavenger Syndicate" : (isBaseMode ? "Garrison Simulation" : getUsaFactionName(target.owner));
        int enemyCol = (target.owner == UsaFaction::NEW_PARADIGM) ? 1 : ((target.owner == UsaFaction::THE_COLLECTIVE) ? 5 : ((target.owner == UsaFaction::NEXUS_REMNANT) ? 6 : 7));

        std::ostringstream json;
        json << "{\n  \"challenge\": {\n"
             << "    \"name\": \"" << (isBaseMode ? "Base Ops: " : "Sector Assault: ") << target.name << "\",\n"
             << "    \"map\": \"" << resolvedMap << "\",\n"
             << "    \"maxPlayers\": " << maxP << ",\n    \"scavengers\": false,\n    \"allowPositionChange\": false,\n"
             << "    \"bases\": 0,\n    \"powerLevel\": 1,\n    \"alliances\": 0,\n    \"techLevel\": 1,\n"
             << "    \"player_0\": { \"name\": \"The Project\", \"team\": 0, \"position\": 0, \"colour\": " << camp.playerColorIndex << " }";
        for (int pIdx = 1; pIdx < maxP; ++pIdx)
        {
            json << ",\n    \"player_" << pIdx << "\": { \"name\": \"" << enemyName << "\", \"team\": 1, \"position\": " << pIdx << ", \"colour\": " << enemyCol << ((isBaseMode || isScav || bUsaTacOpsMode) ? " }" : ", \"ai\": \"cobra.json\" }");
        }
        json << "\n  }\n}\n";

        PHYSFS_mkdir("tests");
        std::string jStr = json.str();
        if (PHYSFS_File* f = PHYSFS_openWrite("tests/usa.json"))
        {
            PHYSFS_writeBytes(f, jStr.data(), jStr.size());
            PHYSFS_close(f);
        }
        std::ostringstream brief;
        brief << "{\n  \"stateName\": \"" << target.name << " (" << target.code << ")\",\n"
              << "  \"factionName\": \"" << enemyName << "\",\n"
              << "  \"mapName\": \"" << resolvedMap << "\",\n"
              << "  \"mode\": \"" << (isBaseMode ? "base" : "battle") << "\",\n"
              << "  \"turn\": " << camp.turn << ",\n  \"power\": " << camp.power << "\n}\n";
        std::string bStr = brief.str();
        if (PHYSFS_File* bf = PHYSFS_openWrite("tests/usa_briefing.json"))
        {
            PHYSFS_writeBytes(bf, bStr.data(), bStr.size());
            PHYSFS_close(bf);
        }

        bUsaSimulatorMode = false; PHYSFS_delete("tests/usa_sim.flag"); bUsaPrebattle = false;
        bUsaStripVanillaLobby = (USA_RESTORE_VANILLA_SKIRMISH == 0);
        bUsaSessionActive = true;

        usaSetSkirmishTestName("usa.json");
        challengeName = "usa.json";
        setHostLaunch(HostLaunch::Skirmish);
        sstrcpy(game.map, resolvedMap.c_str());
        game.hash = psLev ? psLev->realFileHash : levGetMapNameHash(game.map);
        game.maxPlayers = maxP;
        bMultiPlayer = true;
        ingame.side = InGameSide::HOST_OR_SINGLEPLAYER;
        game.type = LEVEL_TYPE::SKIRMISH;
        changeTitleMode(TITLE);
        changeTitleUI(std::make_shared<WzMultiplayerOptionsTitleUI>(wzTitleUICurrent));
    }
}
void usaInitOverworldUi()
{
    UsaCampaignState& camp = getUsaCampaignState();
    std::vector<std::string> mapPool;
    for (int cam = 1; cam <= 3; ++cam)
    {
        LEVEL_LIST lst = enumerateMultiMaps(cam, 0);
        for (LEVEL_DATASET* lev : lst)
        {
            if (!lev || lev->pName.empty()) continue;
            std::string nm = lev->pName;
            if (nm.rfind("Tc-", 0) == 0) continue;
            if (lev->players < 2 || lev->players > 8) continue;
            if (std::find(mapPool.begin(), mapPool.end(), nm) == mapPool.end())
                mapPool.push_back(nm);
        }
    }
    std::sort(mapPool.begin(), mapPool.end());
    if (!mapPool.empty())
    {
        bool changed = false;
        for (size_t i = 0; i < camp.states.size(); ++i)
        {
            auto& st = camp.states[i];
            if (st.code != "MB" && (st.wzMap.empty() || st.wzMap.rfind("Tc-", 0) == 0 || !levFindDataSet(st.wzMap.c_str())))
            {
                uint32_t h = 2166136261u;
                for (char c : st.code) h = (h ^ uint32_t(c)) * 16777619u;
                st.wzMap = mapPool[(i * 29u + (h % 97u)) % mapPool.size()];
                changed = true;
            }
        }
        if (changed) camp.saveToPhysfs();
    }
    if (camp.selectedIndex < 0 || camp.selectedIndex >= static_cast<int>(camp.states.size()))
    {
        camp.selectedIndex = 2; // CA
    }
    if (!PHYSFS_exists("tests/usa.json"))
    {
        PHYSFS_mkdir("tests");
        std::string defJson = "{\n  \"challenge\": {\n    \"name\": \"Sector Assault: Oregon\",\n    \"map\": \"Sk-ThePit\",\n    \"maxPlayers\": 2,\n    \"scavengers\": false,\n    \"allowPositionChange\": false,\n    \"bases\": 0,\n    \"powerLevel\": 1,\n    \"alliances\": 0,\n    \"techLevel\": 1,\n    \"player_0\": { \"name\": \"The Project\", \"team\": 0, \"position\": 0, \"colour\": 0 },\n    \"player_1\": { \"name\": \"Western Scav Syndicate\", \"team\": 1, \"position\": 1, \"colour\": 7, \"ai\": \"null\" }\n  }\n}\n";
        if (PHYSFS_File* f = PHYSFS_openWrite("tests/usa.json"))
        {
            PHYSFS_writeBytes(f, defJson.data(), defJson.size());
            PHYSFS_close(f);
        }
    }
}

bool runUsaOverworldUi()
{
    UsaCampaignState& camp = getUsaCampaignState();
    const int sw = std::max(1024, static_cast<int>(screenWidth)), sh = std::max(700, static_cast<int>(screenHeight));
    const float sx = static_cast<float>(sw) / 1360.0f, sy = static_cast<float>(sh) / 780.0f;
    const int mx = mouseX(), my = mouseY();
    if (!camp.campaignConfigured)
    {
        if (keyPressed(KEY_BACKSPACE) && !camp.playerFactionName.empty()) camp.playerFactionName.pop_back();
        for (int k = KEY_A; k <= KEY_Z; ++k) { if (keyPressed(static_cast<KEY_CODE>(k)) && camp.playerFactionName.size() < 22) { bool shf = keyDown(KEY_LSHIFT) || keyDown(KEY_RSHIFT) || camp.playerFactionName.empty() || camp.playerFactionName.back() == ' '; char ch = static_cast<char>((shf ? 'A' : 'a') + (k - KEY_A)); camp.playerFactionName.push_back(ch); } }
        if (keyPressed(KEY_SPACE) && !camp.playerFactionName.empty() && camp.playerFactionName.back() != ' ' && camp.playerFactionName.size() < 22) camp.playerFactionName.push_back(' ');
        if (mousePressed(MOUSE_LMB))
        {
            const char* presets[5] = { "The Project", "Iron Vanguard", "Pacific Union", "Liberty Command", "Solar Coalition" };
            for (int p = 0; p < 5; ++p) { int px = static_cast<int>((310 + p * 150) * sx), py = static_cast<int>(296 * sy); if (hitRect(mx, my, px, py, static_cast<int>(142 * sx), static_cast<int>(30 * sy))) { camp.playerFactionName = presets[p]; return true; } }
            for (int c = 0; c < 8; ++c) { int cx = static_cast<int>((310 + (c % 4) * 188) * sx), cy = static_cast<int>((395 + (c / 4) * 52) * sy); if (hitRect(mx, my, cx, cy, static_cast<int>(178 * sx), static_cast<int>(42 * sy))) { camp.playerColorIndex = c; return true; } }
            if (hitRect(mx, my, static_cast<int>(460 * sx), static_cast<int>(585 * sy), static_cast<int>(440 * sx), static_cast<int>(48 * sy))) { if (camp.playerFactionName.empty()) camp.playerFactionName = "The Project"; camp.campaignConfigured = true; camp.saveToPhysfs(); return true; }
        }
        return true;
    }

    if (keyPressed(KEY_ESC))
    {
        if (gUsaShowTacOpsCompletionScreen) { gUsaShowTacOpsCompletionScreen = false; return true; } if (equipAvatarOpen) { equipAvatarOpen = false; return true; } if (gUsaShowTacOpsCompletionScreen) { gUsaShowTacOpsCompletionScreen = false; return true; } if (equipAvatarOpen) { equipAvatarOpen = false; return true; } if (gUsaShowTacOpsCompletionScreen) { gUsaShowTacOpsCompletionScreen = false; return true; } if (equipAvatarOpen) { equipAvatarOpen = false; return true; } if (avatarSkillTreeOpen) { avatarSkillTreeOpen = false; return true; } if (generalDesignBayOpen) { generalDesignBayOpen = false; return true; }
        systemMenuOpen = !systemMenuOpen;
        return true;
    }

    if (mousePressed(MOUSE_LMB))
    {
        if (hitRect(mx, my, static_cast<int>(1175 * sx), static_cast<int>(17 * sy), static_cast<int>(160 * sx), static_cast<int>(34 * sy)))
        {
            generalDesignBayOpen = false;
            avatarSkillTreeOpen = false;
            equipAvatarOpen = false;
            equipAvatarOpen = false;
            equipAvatarOpen = false;
            systemMenuOpen = !systemMenuOpen;
            return true;
        }
        if (gUsaShowTacOpsCompletionScreen)
        {
            const int dw = static_cast<int>(1060 * sx), dh = static_cast<int>(610 * sy);
            const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(80 * sy);
            if (hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy))
                || hitRect(mx, my, dx0 + dw - static_cast<int>(250 * sx), dy0 + dh - static_cast<int>(56 * sy), static_cast<int>(230 * sx), static_cast<int>(40 * sy)))
            {
                gUsaShowTacOpsCompletionScreen = false;
                overworldStatus = "Tac-Ops rewards transferred to Command Avatar Armory.";
                return true;
            }
            return true;
        }
        if (equipAvatarOpen)
        {
            const int dw = static_cast<int>(1040 * sx), dh = static_cast<int>(600 * sy);
            const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(85 * sy);
            if (hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy))
                || hitRect(mx, my, dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(54 * sy), static_cast<int>(190 * sx), static_cast<int>(38 * sy)))
            {
                equipAvatarOpen = false;
                overworldStatus = "Closed Command Avatar Equipment Armory.";
                return true;
            }
            // Active Turret Slot selector (SLOT 1, SLOT 2, SLOT 3) + Unequip Slot
            for (int sl = 0; sl < 3; ++sl)
            {
                int sxBtn = dx0 + static_cast<int>((24 + sl * 245) * sx), syBtn = dy0 + static_cast<int>(54 * sy);
                if (hitRect(mx, my, sxBtn, syBtn, static_cast<int>(235 * sx), static_cast<int>(44 * sy)))
                {
                    equipAvatarTargetSlot = sl;
                    overworldStatus = "Selected Target Turret Slot " + std::to_string(sl + 1);
                    return true;
                }
            }
            if (hitRect(mx, my, dx0 + static_cast<int>(765 * sx), dy0 + static_cast<int>(54 * sy), static_cast<int>(250 * sx), static_cast<int>(44 * sy)))
            {
                camp.general.equippedSlotUid[equipAvatarTargetSlot] = 0;
                camp.saveToPhysfs();
                overworldStatus = "Unequipped Turret Slot " + std::to_string(equipAvatarTargetSlot + 1) + ".";
                return true;
            }
            // 6 Weapon Category Tabs
            const int catW = static_cast<int>(160 * sx), catH = static_cast<int>(34 * sy), catGap = static_cast<int>(6 * sx);
            for (int c = 0; c < 6; ++c)
            {
                int cxBtn = dx0 + static_cast<int>(24 * sx) + c * (catW + catGap);
                int cyBtn = dy0 + static_cast<int>(110 * sy);
                if (hitRect(mx, my, cxBtn, cyBtn, catW, catH))
                {
                    equipAvatarCategory = c;
                    return true;
                }
            }
            // Weapon cards in selected category
            int shown = 0;
            for (const auto& it : camp.general.weaponInventory)
            {
                if (it.category != equipAvatarCategory) continue;
                int row = shown / 2, col = shown % 2;
                int cardW = static_cast<int>(488 * sx), cardH = static_cast<int>(76 * sy);
                int cardX = dx0 + static_cast<int>(24 * sx) + col * (cardW + static_cast<int>(16 * sx));
                int cardY = dy0 + static_cast<int>(156 * sy) + row * (cardH + static_cast<int>(8 * sy));
                if (row < 4 && hitRect(mx, my, cardX, cardY, cardW, cardH))
                {
                    for (int sl = 0; sl < 3; ++sl) if (camp.general.equippedSlotUid[sl] == it.uid) camp.general.equippedSlotUid[sl] = 0;
                    camp.general.equippedSlotUid[equipAvatarTargetSlot] = it.uid;
                    camp.saveToPhysfs();
                    overworldStatus = std::string("Equipped [") + usaGetRarityName(it.rarity) + "] " + it.displayName + " into Slot " + std::to_string(equipAvatarTargetSlot + 1);
                    return true;
                }
                shown++;
            }
            return true;
        }
        if (gUsaShowTacOpsCompletionScreen)
        {
            const int dw = static_cast<int>(1060 * sx), dh = static_cast<int>(610 * sy);
            const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(80 * sy);
            if (hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy))
                || hitRect(mx, my, dx0 + dw - static_cast<int>(250 * sx), dy0 + dh - static_cast<int>(56 * sy), static_cast<int>(230 * sx), static_cast<int>(40 * sy)))
            {
                gUsaShowTacOpsCompletionScreen = false;
                overworldStatus = "Tac-Ops rewards transferred to Command Avatar Armory.";
                return true;
            }
            return true;
        }
        if (equipAvatarOpen)
        {
            const int dw = static_cast<int>(1040 * sx), dh = static_cast<int>(600 * sy);
            const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(85 * sy);
            if (hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy))
                || hitRect(mx, my, dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(54 * sy), static_cast<int>(190 * sx), static_cast<int>(38 * sy)))
            {
                equipAvatarOpen = false;
                overworldStatus = "Closed Command Avatar Equipment Armory.";
                return true;
            }
            for (int sl = 0; sl < 3; ++sl)
            {
                int sxBtn = dx0 + static_cast<int>((24 + sl * 245) * sx), syBtn = dy0 + static_cast<int>(54 * sy);
                if (hitRect(mx, my, sxBtn, syBtn, static_cast<int>(235 * sx), static_cast<int>(44 * sy)))
                {
                    equipAvatarTargetSlot = sl;
                    overworldStatus = "Selected Target Turret Slot " + std::to_string(sl + 1);
                    return true;
                }
            }
            if (hitRect(mx, my, dx0 + static_cast<int>(765 * sx), dy0 + static_cast<int>(54 * sy), static_cast<int>(250 * sx), static_cast<int>(44 * sy)))
            {
                camp.general.equippedSlotUid[equipAvatarTargetSlot] = 0;
                camp.saveToPhysfs();
                overworldStatus = "Unequipped Turret Slot " + std::to_string(equipAvatarTargetSlot + 1) + ".";
                return true;
            }
            const int catW = static_cast<int>(160 * sx), catH = static_cast<int>(34 * sy), catGap = static_cast<int>(6 * sx);
            for (int c = 0; c < 6; ++c)
            {
                int cxBtn = dx0 + static_cast<int>(24 * sx) + c * (catW + catGap);
                int cyBtn = dy0 + static_cast<int>(110 * sy);
                if (hitRect(mx, my, cxBtn, cyBtn, catW, catH))
                {
                    equipAvatarCategory = c;
                    return true;
                }
            }
            int shown = 0;
            for (const auto& it : camp.general.weaponInventory)
            {
                if (it.category != equipAvatarCategory) continue;
                int row = shown / 2, col = shown % 2;
                int cardW = static_cast<int>(488 * sx), cardH = static_cast<int>(76 * sy);
                int cardX = dx0 + static_cast<int>(24 * sx) + col * (cardW + static_cast<int>(16 * sx));
                int cardY = dy0 + static_cast<int>(156 * sy) + row * (cardH + static_cast<int>(8 * sy));
                if (row < 4 && hitRect(mx, my, cardX, cardY, cardW, cardH))
                {
                    for (int sl = 0; sl < 3; ++sl) if (camp.general.equippedSlotUid[sl] == it.uid) camp.general.equippedSlotUid[sl] = 0;
                    camp.general.equippedSlotUid[equipAvatarTargetSlot] = it.uid;
                    camp.saveToPhysfs();
                    overworldStatus = std::string("Equipped [") + usaGetRarityName(it.rarity) + "] " + it.displayName + " into Slot " + std::to_string(equipAvatarTargetSlot + 1);
                    return true;
                }
                shown++;
            }
            return true;
        }
        if (gUsaShowTacOpsCompletionScreen)
        {
            const int dw = static_cast<int>(1060 * sx), dh = static_cast<int>(610 * sy);
            const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(80 * sy);
            if (hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy))
                || hitRect(mx, my, dx0 + dw - static_cast<int>(250 * sx), dy0 + dh - static_cast<int>(56 * sy), static_cast<int>(230 * sx), static_cast<int>(40 * sy)))
            {
                gUsaShowTacOpsCompletionScreen = false;
                overworldStatus = "Tac-Ops rewards transferred to Command Avatar Armory.";
                return true;
            }
            return true;
        }
        if (equipAvatarOpen)
        {
            const int dw = static_cast<int>(1040 * sx), dh = static_cast<int>(600 * sy);
            const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(85 * sy);
            if (hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy))
                || hitRect(mx, my, dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(54 * sy), static_cast<int>(190 * sx), static_cast<int>(38 * sy)))
            {
                equipAvatarOpen = false;
                overworldStatus = "Closed Command Avatar Equipment Armory.";
                return true;
            }
            for (int sl = 0; sl < 3; ++sl)
            {
                int sxBtn = dx0 + static_cast<int>((24 + sl * 245) * sx), syBtn = dy0 + static_cast<int>(54 * sy);
                if (hitRect(mx, my, sxBtn, syBtn, static_cast<int>(235 * sx), static_cast<int>(44 * sy)))
                {
                    equipAvatarTargetSlot = sl;
                    overworldStatus = "Selected Target Turret Slot " + std::to_string(sl + 1);
                    return true;
                }
            }
            if (hitRect(mx, my, dx0 + static_cast<int>(765 * sx), dy0 + static_cast<int>(54 * sy), static_cast<int>(250 * sx), static_cast<int>(44 * sy)))
            {
                camp.general.equippedSlotUid[equipAvatarTargetSlot] = 0;
                camp.saveToPhysfs();
                overworldStatus = "Unequipped Turret Slot " + std::to_string(equipAvatarTargetSlot + 1) + ".";
                return true;
            }
            const int catW = static_cast<int>(160 * sx), catH = static_cast<int>(34 * sy), catGap = static_cast<int>(6 * sx);
            for (int c = 0; c < 6; ++c)
            {
                if (hitRect(mx, my, dx0 + static_cast<int>(24 * sx) + c * (catW + catGap), dy0 + static_cast<int>(110 * sy), catW, catH))
                {
                    equipAvatarCategory = c;
                    return true;
                }
            }
            int shown = 0;
            for (const auto& it : camp.general.weaponInventory)
            {
                if (it.category != equipAvatarCategory) continue;
                int row = shown / 2, col = shown % 2;
                int cardW = static_cast<int>(488 * sx), cardH = static_cast<int>(76 * sy);
                int cardX = dx0 + static_cast<int>(24 * sx) + col * (cardW + static_cast<int>(16 * sx));
                int cardY = dy0 + static_cast<int>(156 * sy) + row * (cardH + static_cast<int>(8 * sy));
                if (row < 4 && hitRect(mx, my, cardX, cardY, cardW, cardH))
                {
                    for (int sl = 0; sl < 3; ++sl) if (camp.general.equippedSlotUid[sl] == it.uid) camp.general.equippedSlotUid[sl] = 0;
                    camp.general.equippedSlotUid[equipAvatarTargetSlot] = it.uid;
                    camp.saveToPhysfs();
                    overworldStatus = std::string("Equipped [") + usaGetRarityName(it.rarity) + "] " + it.displayName + " into Slot " + std::to_string(equipAvatarTargetSlot + 1);
                    return true;
                }
                shown++;
            }
            return true;
        }
        if (avatarSkillTreeOpen)
        {
            const int dw = static_cast<int>(860 * sx), dh = static_cast<int>(520 * sy);
            const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(115 * sy);
            if (hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy))
                || hitRect(mx, my, dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(56 * sy), static_cast<int>(190 * sx), static_cast<int>(40 * sy)))
            {
                avatarSkillTreeOpen = false;
            equipAvatarOpen = false;
            equipAvatarOpen = false;
            equipAvatarOpen = false;
                overworldStatus = "Closed Command Avatar Skill Tree.";
                return true;
            }
            const int cardX = dx0 + static_cast<int>(24 * sx), cardW = dw - static_cast<int>(48 * sx), cardH = static_cast<int>(68 * sy);
            for (int g = 0; g < static_cast<int>(camp.general.upgrades.size()); ++g)
            {
                int cardY = dy0 + static_cast<int>((64 + g * 78) * sy);
                if (hitRect(mx, my, cardX, cardY, cardW, cardH))
                {
                    auto& node = camp.general.upgrades[g];
                    int cost = node.baseCost + node.level * 120;
                    if (node.level < node.maxLevel && camp.power >= cost)
                    {
                        camp.power -= cost;
                        node.level++;
                        camp.saveToPhysfs();
                        overworldStatus = "C-Avatar Skill Upgraded: " + node.label + " -> LVL " + std::to_string(node.level);
                    }
                    else if (node.level >= node.maxLevel)
                    {
                        overworldStatus = node.label + " is already MAX LEVEL (" + std::to_string(node.maxLevel) + "/" + std::to_string(node.maxLevel) + ").";
                    }
                    else
                    {
                        overworldStatus = "[!] Need " + std::to_string(cost) + " PWR for " + node.label;
                    }
                    return true;
                }
            }
            return true;
        }
        if (generalDesignBayOpen)
        {
            const int dw = static_cast<int>(920 * sx), dh = static_cast<int>(540 * sy);
            const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(105 * sy);

            // Top-right [X] Close button on header bar
            if (hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy)))
            {
                generalDesignBayOpen = false;
            avatarSkillTreeOpen = false;
            equipAvatarOpen = false;
            equipAvatarOpen = false;
            equipAvatarOpen = false;
                overworldStatus = "Closed Dragon Command General Design Bay.";
                return true;
            }

            // 4 Warzone 2100 Category Buttons: BODY, DRIVE, TURRET 1, TURRET 2
            const int catX = dx0 + static_cast<int>(20 * sx), catY = dy0 + static_cast<int>(52 * sy);
            const int catW = static_cast<int>(102 * sx), catH = static_cast<int>(38 * sy), catGap = static_cast<int>(6 * sx);
            for (int c = 0; c < 4; ++c)
            {
                if (hitRect(mx, my, catX + c * (catW + catGap), catY, catW, catH))
                {
                    generalDesignCategory = c;
                    return true;
                }
            }

            // Clickable Part Cards List
            std::vector<GeneralPartOption>* activeList = &camp.general.bodyOptions;
            std::string* activeTargetId = &camp.general.bodyId;
            if (generalDesignCategory == 1) { activeList = &camp.general.propOptions; activeTargetId = &camp.general.propId; }
            else if (generalDesignCategory == 2) { activeList = &camp.general.weap1Options; activeTargetId = &camp.general.weapon1Id; }
            else if (generalDesignCategory == 3) { activeList = &camp.general.weap2Options; activeTargetId = &camp.general.weapon2Id; }

            const int cardX = dx0 + static_cast<int>(20 * sx), cardW = static_cast<int>(426 * sx), cardH = static_cast<int>(54 * sy);
            for (int idx = 0; idx < static_cast<int>(activeList->size()); ++idx)
            {
                int cardY = dy0 + static_cast<int>((102 + idx * 62) * sy);
                if (hitRect(mx, my, cardX, cardY, cardW, cardH))
                {
                    *activeTargetId = (*activeList)[idx].id;
                    overworldStatus = "Equipped on General: " + (*activeList)[idx].name;
                    return true;
                }
            }

            // Bottom-Right [ SAVE & LOCK DESIGN ] and [ CLOSE BAY ] buttons
            const int rx = dx0 + static_cast<int>(466 * sx), rw = static_cast<int>(432 * sx);
            const int btnW = (rw - static_cast<int>(12 * sx)) / 2;
            const int btnY = dy0 + dh - static_cast<int>(60 * sy), btnH = static_cast<int>(44 * sy);
            if (hitRect(mx, my, rx, btnY, btnW, btnH))
            {
                camp.saveToPhysfs();
                generalDesignBayOpen = false;
            avatarSkillTreeOpen = false;
            equipAvatarOpen = false;
            equipAvatarOpen = false;
            equipAvatarOpen = false;
                overworldStatus = "Dragon Command General design saved & locked.";
                return true;
            }
            if (hitRect(mx, my, rx + btnW + static_cast<int>(12 * sx), btnY, btnW, btnH))
            {
                generalDesignBayOpen = false;
            avatarSkillTreeOpen = false;
            equipAvatarOpen = false;
            equipAvatarOpen = false;
            equipAvatarOpen = false;
                overworldStatus = "Exited Dragon Command General Design Bay.";
                return true;
            }
            return true;
        }
        if (systemMenuOpen)
        {
            const int mw = static_cast<int>(380 * sx), mx0 = (sw - mw) / 2, bw = mw - static_cast<int>(40 * sx), bx0 = mx0 + static_cast<int>(20 * sx), bh = static_cast<int>(40 * sy);
            if (hitRect(mx, my, bx0, static_cast<int>(220 * sy), bw, bh)) { camp.saveToPhysfs(); systemMenuOpen = false; overworldStatus = "Campaign saved to usa_campaign_save.txt."; return true; }
            if (hitRect(mx, my, bx0, static_cast<int>(270 * sy), bw, bh)) { camp.loadFromPhysfs(); systemMenuOpen = false; overworldStatus = "Campaign loaded from usa_campaign_save.txt."; return true; }
            if (hitRect(mx, my, bx0, static_cast<int>(320 * sy), bw, bh)) { systemMenuOpen = false; usaOpenOptionsMenu(); return true; }
            if (hitRect(mx, my, bx0, static_cast<int>(370 * sy), bw, bh)) { camp.initDefault(); camp.saveToPhysfs(); systemMenuOpen = false; overworldStatus = "Started fresh Global Reclamation Campaign."; return true; }
            if (hitRect(mx, my, bx0, static_cast<int>(420 * sy), bw, bh)) { systemMenuOpen = false; bUsaSimulatorMode = false; PHYSFS_delete("tests/usa_sim.flag"); bUsaPrebattle = false; bUsaTacOpsMode = false; bUsaSessionActive = false; bUsaStripVanillaLobby = false; changeTitleMode(TITLE); return false; }
            if (hitRect(mx, my, bx0, static_cast<int>(480 * sy), bw, bh)) { systemMenuOpen = false; return true; }
            return true;
        }
        const float mapScaleY = sy * 1.24f, mapOffY = -20.0f * sy;
        const UsaVec2 mapPt{ static_cast<float>(mx) / sx, (static_cast<float>(my) - mapOffY) / mapScaleY };
        for (int i = 0; i < static_cast<int>(camp.states.size()); ++i)
        {
            if (usaPointInPolygon(mapPt, camp.states[i].polygon))
            {
                camp.selectedIndex = i;
                activeRightTab = 0;
                overworldStatus = "Selected " + camp.states[i].name + " (" + camp.states[i].code + ")";
                return true;
            }
        }

        const int tabStartX = static_cast<int>(910 * sx), tabY = static_cast<int>(65 * sy), tabW = static_cast<int>(83 * sx), tabH = static_cast<int>(36 * sy), tabGap = static_cast<int>(5 * sx);
        std::array<const char*, 5> tabNames = {{ "SECTOR", "TAC-OPS", "RESEARCH", "DESIGN", "C-AVATAR" }};
        for (int tb = 0; tb < 5; ++tb)
        {
            if (hitRect(mx, my, tabStartX + tb * (tabW + tabGap), tabY, tabW, tabH)) { activeRightTab = tb; overworldStatus = std::string("Console Tab: ") + tabNames[tb]; if (tb == 3) usaOpenOverworldDesigner(UsaOverworldDesignMode::CAMPAIGN_DESIGN); return true; }
        }

        const int bx = static_cast<int>(922 * sx), bw = static_cast<int>(411 * sx);

        // Dedicated END TURN Button (always visible at bottom of right console)
        if (hitRect(mx, my, bx, static_cast<int>(666 * sy), bw, static_cast<int>(42 * sy)))
        {
            int inc = 0; for (const auto& s : camp.states) if (s.owner == UsaFaction::THE_PROJECT) inc += s.powerIncome;
            camp.turn++; camp.invadedThisTurn = false; camp.power += inc; camp.saveToPhysfs();
            overworldStatus = "Turn " + std::to_string(camp.turn) + ": Collected +" + std::to_string(inc) + " PWR across controlled territories.";
            return true;
        }

        if (activeRightTab == 0)
        {
            const Territory& sel = camp.states[camp.selectedIndex];
            if (sel.owner != UsaFaction::THE_PROJECT)
            {
                int genSlots = camp.general.bodyId.empty() ? 0 : 1, usedSlots = genSlots; for (const auto& m : camp.invasionLoadout) usedSlots += m.count;
                for (int s = 0; s < std::min<int>(5, static_cast<int>(camp.squad.size())); ++s)
                {
                    int ry = static_cast<int>((360 + s * 34) * sy); const auto& bp = camp.squad[s];
                    int curIn = 0; for (const auto& m : camp.invasionLoadout) if (m.name == bp.name && m.bodyId == bp.bodyId && m.weaponId == bp.weaponId) curIn = m.count;
                    if (hitRect(mx, my, bx + bw - static_cast<int>(78 * sx), ry, static_cast<int>(34 * sx), static_cast<int>(28 * sy)) && curIn > 0) { for (auto it = camp.invasionLoadout.begin(); it != camp.invasionLoadout.end(); ++it) { if (it->name == bp.name && it->bodyId == bp.bodyId && it->weaponId == bp.weaponId) { it->count--; if (it->count <= 0) camp.invasionLoadout.erase(it); break; } } return true; }
                    if (hitRect(mx, my, bx + bw - static_cast<int>(38 * sx), ry, static_cast<int>(34 * sx), static_cast<int>(28 * sy)) && usedSlots < 10) { bool f = false; for (auto& m : camp.invasionLoadout) { if (m.name == bp.name && m.bodyId == bp.bodyId && m.weaponId == bp.weaponId) { m.count++; f = true; break; } } if (!f) { DesignedBlueprint cp = bp; cp.count = 1; camp.invasionLoadout.push_back(cp); } return true; }
                }
            }
        }
        if (activeRightTab == 1)
        {
            for (int t = 0; t < 4; ++t)
            {
                int ty = static_cast<int>((296 + t * 52) * sy), th = static_cast<int>(44 * sy);
                if (hitRect(mx, my, bx, ty, bw, th))
                {
                    if (t == 0) { usaTacOpsTier = 1; overworldStatus = "Selected Tier 1 Tac-Op: Small Base Assault."; }
                    else { overworldStatus = "[!] Tier " + std::to_string(t + 1) + " Tac-Ops locked — complete Tier 1 first."; }
                    return true;
                }
            }
            if (hitRect(mx, my, bx, static_cast<int>(516 * sy), bw, static_cast<int>(46 * sy)))
            {
                bUsaTacOpsMode = true;
                usaTacOpsTier = 1;
                camp.activeSessionIsBaseMode = false;
                camp.activeSessionIsDefense = false;
                launchStateMission(camp.selectedIndex, false);
                return false;
            }
        }
        if (activeRightTab == 0 && hitRect(mx, my, bx, static_cast<int>(265 * sy), bw, static_cast<int>(44 * sy)))
        {
            const Territory& sel = camp.states[camp.selectedIndex];
            if (sel.owner == UsaFaction::THE_PROJECT) { launchStateMission(camp.selectedIndex, true); return false; }
            bool adj = false;
            for (const std::string& nb : sel.neighbors)
                for (const Territory& st : camp.states)
                    if (st.code == nb && st.owner == UsaFaction::THE_PROJECT) adj = true;
            if (adj) { if (camp.invadedThisTurn) { overworldStatus = "[!] Only 1 invasion per turn. Click END TURN to mount next assault."; return true; } camp.invadedThisTurn = true; launchStateMission(camp.selectedIndex, false); return false; }
            overworldStatus = "[!] Must border an owned state to invade " + sel.name;
            return true;
        }
        else if (activeRightTab == 2)
        {
            for (int t = 0; t < static_cast<int>(camp.techs.size()); ++t)
            {
                if (hitRect(mx, my, bx, static_cast<int>((150 + t * 92) * sy), bw, static_cast<int>(78 * sy)))
                {
                    TechUpgrade& tech = camp.techs[t];
                    if (!tech.unlocked && camp.power >= tech.cost) { camp.power -= tech.cost; tech.unlocked = true; camp.saveToPhysfs(); overworldStatus = "Unlocked: " + tech.label; }
                    return true;
                }
            }
        }
        else if (activeRightTab == 3)
        {
            int pBtnW = static_cast<int>(40 * sx), rowH = static_cast<int>(32 * sy);
            if (hitRect(mx, my, bx, static_cast<int>(158 * sy), pBtnW, rowH)) selBodyIdx = (selBodyIdx + static_cast<int>(camp.bodies.size()) - 1) % static_cast<int>(camp.bodies.size());
            if (hitRect(mx, my, bx + bw - pBtnW, static_cast<int>(158 * sy), pBtnW, rowH)) selBodyIdx = (selBodyIdx + 1) % static_cast<int>(camp.bodies.size());
            if (hitRect(mx, my, bx, static_cast<int>(198 * sy), pBtnW, rowH)) selPropIdx = (selPropIdx + static_cast<int>(camp.props.size()) - 1) % static_cast<int>(camp.props.size());
            if (hitRect(mx, my, bx + bw - pBtnW, static_cast<int>(198 * sy), pBtnW, rowH)) selPropIdx = (selPropIdx + 1) % static_cast<int>(camp.props.size());
            if (hitRect(mx, my, bx, static_cast<int>(238 * sy), pBtnW, rowH)) selWeapIdx = (selWeapIdx + static_cast<int>(camp.weapons.size()) - 1) % static_cast<int>(camp.weapons.size());
            if (hitRect(mx, my, bx + bw - pBtnW, static_cast<int>(238 * sy), pBtnW, rowH)) selWeapIdx = (selWeapIdx + 1) % static_cast<int>(camp.weapons.size());

            if (hitRect(mx, my, bx, static_cast<int>(290 * sy), bw, static_cast<int>(38 * sy)))
            {
                const auto& b = camp.bodies[selBodyIdx]; const auto& p = camp.props[selPropIdx]; const auto& w = camp.weapons[selWeapIdx];
                int cost = b.cost + p.cost + w.cost;
                if (camp.power >= cost)
                {
                    camp.power -= cost;
                    std::string bpName = b.name + " " + w.name;
                    bool merged = false;
                    for (auto& ex : camp.squad) if (ex.bodyId == b.id && ex.propId == p.id && ex.weaponId == w.id) { ex.count++; merged = true; break; }
                    if (!merged) camp.squad.push_back({ bpName, b.id, p.id, w.id, cost, 1 });
                    camp.saveToPhysfs();
                    overworldStatus = "Assembled " + bpName + " (-" + std::to_string(cost) + " PWR).";
                }
                return true;
            }
        }
        if (activeRightTab == 4)
        {
            for (int v = 0; v < std::min<int>(5, static_cast<int>(camp.general.variants.size())); ++v)
            {
                int vy = static_cast<int>((462 + v * 36) * sy);
                if (hitRect(mx, my, bx, vy, bw, static_cast<int>(32 * sy)))
                {
                    const auto& var = camp.general.variants[v];
                    camp.general.bodyId = var.bodyId; camp.general.propId = var.propId; camp.general.weapon1Id = var.weapon1Id; camp.general.weapon2Id = var.weapon2Id;
                    camp.saveToPhysfs();
                    overworldStatus = "Equipped General Variant: " + var.name + " [" + var.weapon1Id + " + " + var.weapon2Id + "]";
                    return true;
                }
            }
            if (hitRect(mx, my, bx, static_cast<int>(254 * sy), bw, static_cast<int>(38 * sy)))
            {
                extern bool bUsaSimulatorFromOverworld; bUsaSimulatorFromOverworld = true; extern void usaOpenCommandUnitEditor(); usaOpenCommandUnitEditor();
                overworldStatus = "Opened Command Avatar 3D Garage (EXIT to return).";
                return true;
            }
            if (hitRect(mx, my, bx, static_cast<int>(300 * sy), bw, static_cast<int>(38 * sy)))
            {
                avatarSkillTreeOpen = true;
                overworldStatus = "Opened Command Avatar Skill Tree.";
                return true;
            }
            if (hitRect(mx, my, bx, static_cast<int>(346 * sy), bw, static_cast<int>(38 * sy)))
            {
                equipAvatarOpen = true;
                overworldStatus = "Opened Command Avatar Weapon Armory (" + std::to_string(camp.general.weaponInventory.size()) + " items).";
                return true;
            }
            if (camp.general.statPoints > 0)
            {
                for (int s = 0; s < 6; ++s)
                {
                    int py = static_cast<int>((522 + s * 21) * sy);
                    if (hitRect(mx, my, bx + bw - static_cast<int>(44 * sx), py, static_cast<int>(36 * sx), static_cast<int>(18 * sy)))
                    {
                        camp.general.statPoints--;
                        if (s == 0) camp.general.ptsHp++; else if (s == 1) camp.general.ptsArmor++;
                        else if (s == 2) camp.general.ptsDamage++; else if (s == 3) camp.general.ptsRange++;
                        else if (s == 4) camp.general.ptsRof++; else camp.general.ptsSpeed++;
                        camp.saveToPhysfs();
                        overworldStatus = "Allocated Command Avatar attribute point!";
                        return true;
                    }
                }
            }


        }
    }
    return true;
}

namespace
{
    void fillUsaPolygon(const std::vector<UsaVec2>& poly, float sx, float sy, PIELIGHT color)
    {
        if (poly.size() < 3) return;
        float minY = 99999.0f, maxY = -99999.0f;
        for (const auto& v : poly) { minY = std::min(minY, v.y * sy); maxY = std::max(maxY, v.y * sy); }
        int yStart = static_cast<int>(std::ceil(minY));
        int yEnd = static_cast<int>(std::floor(maxY));
        std::vector<float> nodes;
        nodes.reserve(poly.size());

        for (int y = yStart; y <= yEnd; ++y)
        {
            nodes.clear();
            float fy = static_cast<float>(y) + 0.5f;
            size_t j = poly.size() - 1;
            for (size_t i = 0; i < poly.size(); ++i)
            {
                float yi = poly[i].y * sy, yj = poly[j].y * sy;
                float xi = poly[i].x * sx, xj = poly[j].x * sx;
                if ((yi < fy && yj >= fy) || (yj < fy && yi >= fy))
                {
                    nodes.push_back(xi + (fy - yi) / (yj - yi) * (xj - xi));
                }
                j = i;
            }
            std::sort(nodes.begin(), nodes.end());
            for (size_t k = 0; k + 1 < nodes.size(); k += 2)
            {
                int x0 = static_cast<int>(std::ceil(nodes[k]));
                int x1 = static_cast<int>(std::floor(nodes[k + 1]));
                if (x1 >= x0) pie_BoxFill(x0, y, x1 + 1, y + 1, color);
            }
        }
    }

    void drawWzPng(const char* imgName, int x, int y, int w, int h) { static bool a = false; if (!a) { a = true; PHYSFS_mount("C:/Games/warzone2100_source/data/base", nullptr, 1); PHYSFS_mount("../../data/base", nullptr, 1); PHYSFS_mount("../data/base", nullptr, 1); PHYSFS_mount("data/base", nullptr, 1); if (IntImages == nullptr) IntImages = iV_LoadImageFile("images/intfac.img"); } if (iV_GetImage(WzString::fromUtf8(imgName)) != nullptr) iV_DrawImage2(WzString::fromUtf8(imgName), static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h)); }
    void drawWzPlate(int x, int y, int w, int h, PIELIGHT fill, PIELIGHT border, bool ticks = true) { (void)fill; (void)border; pie_UniTransBoxFill(x, y, x + w, y + h, pal_RGBA(15, 22, 33, 246)); iV_Line(x, y, x + w, y, pal_RGBA(98, 124, 158, 235)); iV_Line(x, y, x, y + h, pal_RGBA(88, 112, 144, 225)); iV_Line(x, y + h, x + w, y + h, pal_RGBA(6, 9, 14, 255)); iV_Line(x + w, y, x + w, y + h, pal_RGBA(6, 9, 14, 255)); iV_Box(x + 1, y + 1, x + w - 1, y + h - 1, pal_RGBA(48, 64, 88, 255)); if (ticks) { PIELIGHT brk = pal_RGBA(130, 165, 205, 220); iV_Line(x + 2, y + 2, x + 12, y + 2, brk); iV_Line(x + 2, y + 2, x + 2, y + 12, brk); iV_Line(x + w - 12, y + 2, x + w - 2, y + 2, brk); iV_Line(x + w - 2, y + 2, x + w - 2, y + 12, brk); iV_Line(x + 2, y + h - 2, x + 12, y + h - 2, brk); iV_Line(x + 2, y + h - 12, x + 2, y + h - 2, brk); iV_Line(x + w - 12, y + h - 2, x + w - 2, y + h - 2, brk); iV_Line(x + w - 2, y + h - 12, x + w - 2, y + h - 2, brk); } }
    void drawWzButton(int x, int y, int w, int h, const std::string& label, PIELIGHT fill, PIELIGHT accent, bool hovered = false) { (void)fill; (void)accent; PIELIGHT bg = hovered ? pal_RGBA(36, 54, 80, 250) : pal_RGBA(21, 31, 46, 246); PIELIGHT edge = hovered ? pal_RGBA(140, 175, 220, 255) : pal_RGBA(58, 76, 102, 255); pie_UniTransBoxFill(x, y, x + w, y + h, bg); iV_Line(x, y, x + w, y, hovered ? pal_RGBA(165, 198, 240, 255) : pal_RGBA(88, 112, 144, 220)); iV_Line(x, y, x, y + h, hovered ? pal_RGBA(150, 182, 225, 245) : pal_RGBA(78, 98, 128, 210)); iV_Line(x, y + h, x + w, y + h, pal_RGBA(6, 9, 14, 255)); iV_Line(x + w, y, x + w, y + h, pal_RGBA(6, 9, 14, 255)); iV_Box(x + 1, y + 1, x + w - 1, y + h - 1, edge); drawWzPng(hovered ? "image_indicator_dot_expand.png" : "image_indicator_dot.png", x + 10, y + (h / 2) - 7, 14, 14); { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(label.c_str(), static_cast<float>(x + 32), static_cast<float>(y + (h / 2) + 4), font_regular); } }
    std::vector<UsaVec2> shiftPoly(const std::vector<UsaVec2>& poly, float mapScaleY, float mapOffY) { std::vector<UsaVec2> out; out.reserve(poly.size()); for (const auto& pt : poly) out.push_back({ pt.x, pt.y + (mapOffY / mapScaleY) }); return out; }
    void drawUsaTerrainUnderMap(int mapX, int mapY, int mapW, int mapH, float sx, float mapScaleY, float mapOffY, const std::vector<Territory>& states) { pie_BoxFill(mapX + 2, mapY + 2, mapX + mapW - 2, mapY + mapH - 2, pal_RGBA(9, 17, 27, 255)); for (int gx = mapX + 44; gx < mapX + mapW - 4; gx += 44) iV_Line(gx, mapY + 3, gx, mapY + mapH - 3, pal_RGBA(16, 29, 44, 130)); for (int gy = mapY + 44; gy < mapY + mapH - 4; gy += 44) iV_Line(mapX + 3, gy, mapX + mapW - 3, gy, pal_RGBA(16, 29, 44, 130)); for (const auto& st : states) { PIELIGHT b = pal_RGBA(34, 52, 42, 255); const auto& c = st.code; if (c == "WA" || c == "OR" || c == "ID") b = pal_RGBA(26, 54, 42, 255); else if (c == "MT" || c == "WY" || c == "CO" || c == "UT") b = pal_RGBA(68, 64, 56, 255); else if (c == "NV" || c == "AZ" || c == "NM") b = pal_RGBA(82, 62, 44, 255); else if (c == "CA") b = pal_RGBA(64, 62, 46, 255); else if (c == "ND" || c == "SD" || c == "NE" || c == "KS" || c == "OK" || c == "TX") b = pal_RGBA(56, 62, 44, 255); else if (c == "MN" || c == "IA" || c == "MO" || c == "WI" || c == "IL" || c == "MI" || c == "IN" || c == "OH") b = pal_RGBA(34, 58, 42, 255); else if (c == "AR" || c == "LA" || c == "MS" || c == "AL" || c == "GA" || c == "FL" || c == "SC" || c == "NC" || c == "TN" || c == "KY") b = pal_RGBA(28, 56, 44, 255); fillUsaPolygon(shiftPoly(st.polygon, mapScaleY, mapOffY), sx, mapScaleY, b); } auto lineM = [&](float x0, float y0, float x1, float y1, PIELIGHT col) { iV_Line(static_cast<int>(x0 * sx), static_cast<int>(y0 * mapScaleY + mapOffY), static_cast<int>(x1 * sx), static_cast<int>(y1 * mapScaleY + mapOffY), col); }; lineM(225,118,252,195,pal_RGBA(116,120,126,155)); lineM(252,195,295,275,pal_RGBA(122,126,132,165)); lineM(295,275,288,365,pal_RGBA(116,120,126,155)); lineM(132,122,128,215,pal_RGBA(96,108,102,145)); lineM(128,215,162,315,pal_RGBA(104,102,94,145)); lineM(665,345,735,265,pal_RGBA(78,92,76,145)); lineM(735,265,815,175,pal_RGBA(78,92,76,145)); PIELIGHT rv = pal_RGBA(34,102,158,200); lineM(536,145,558,245,rv); lineM(558,245,572,345,rv); lineM(572,345,582,458,rv); lineM(340,148,465,225,rv); lineM(465,225,558,278,rv); lineM(695,235,572,305,rv); lineM(245,275,212,385,rv); lineM(315,345,425,488,rv); auto lake = [&](std::vector<UsaVec2> pts) { fillUsaPolygon(shiftPoly(pts, mapScaleY, mapOffY), sx, mapScaleY, pal_RGBA(16,48,78,245)); for (size_t i = 0; i < pts.size(); ++i) lineM(pts[i].x, pts[i].y, pts[(i+1)%pts.size()].x, pts[(i+1)%pts.size()].y, pal_RGBA(58,122,175,215)); }; lake({{545,136},{598,128},{612,142},{565,150}}); lake({{594,156},{612,156},{614,212},{596,212}}); lake({{618,154},{646,162},{642,196},{618,188}}); lake({{644,206},{684,196},{686,208},{646,216}}); lake({{688,184},{718,178},{720,188},{690,192}}); }
    void drawRetroOceanAndRadar(int mapX, int mapY, int mapW, int mapH, float sx, float sy) { uint64_t ms = SDL_GetTicks(); pie_BoxFill(mapX + 2, mapY + 2, mapX + mapW - 2, mapY + mapH - 2, pal_RGBA(7, 15, 25, 255)); for (int y = mapY + 6; y < mapY + mapH - 4; y += 6) { uint8_t a = ((y / 6) % 2 == 0) ? 55 : 22; iV_Line(mapX + 3, y, mapX + mapW - 3, y, pal_RGBA(14, 38, 62, a)); } for (int gx = mapX + 44; gx < mapX + mapW - 4; gx += 44) { iV_Line(gx, mapY + 3, gx, mapY + mapH - 3, pal_RGBA(22, 56, 86, 135)); iV_Line(gx, mapY + 3, gx, mapY + 8, pal_RGBA(70, 175, 225, 190)); } for (int gy = mapY + 44; gy < mapY + mapH - 4; gy += 44) { iV_Line(mapX + 3, gy, mapX + mapW - 3, gy, pal_RGBA(22, 56, 86, 135)); iV_Line(mapX + 3, gy, mapX + 8, gy, pal_RGBA(70, 175, 225, 190)); } auto sonarRing = [&](int cx, int cy, int baseR) { int r = baseR + static_cast<int>((ms / 38ULL) % 75ULL); uint8_t al = static_cast<uint8_t>(std::max(0, 135 - (r - baseR) * 2)); for (int s = 0; s < 36; ++s) { float a0 = s * 0.17453f, a1 = (s + 1) * 0.17453f; iV_Line(cx + static_cast<int>(std::cos(a0) * r), cy + static_cast<int>(std::sin(a0) * r), cx + static_cast<int>(std::cos(a1) * r), cy + static_cast<int>(std::sin(a1) * r), pal_RGBA(45, 185, 230, al)); } iV_Line(cx - 6, cy, cx + 6, cy, pal_RGBA(75, 210, 245, 185)); iV_Line(cx, cy - 6, cx, cy + 6, pal_RGBA(75, 210, 245, 185)); }; sonarRing(mapX + static_cast<int>(58 * sx), mapY + static_cast<int>(385 * sy), 18); sonarRing(mapX + static_cast<int>(805 * sx), mapY + static_cast<int>(395 * sy), 22); for (int w = 0; w < 9; ++w) { int wy = mapY + static_cast<int>((140 + w * 54) * sy); int shift = static_cast<int>((ms / 55ULL + w * 13ULL) % 28ULL); iV_Line(mapX + 14 + shift, wy, mapX + 46 + shift, wy, pal_RGBA(42, 145, 195, 140)); iV_Line(mapX + mapW - 58 + shift, wy + 12, mapX + mapW - 22 + shift, wy + 12, pal_RGBA(42, 145, 195, 140)); } }
    void drawFlushStateBorder(int x0, int y0, int x1, int y1, PIELIGHT sh, PIELIGHT ln) { PIELIGHT glow = pal_RGBA(ln.byte.r, ln.byte.g, ln.byte.b, 85); iV_Line(x0 - 1, y0, x1 - 1, y1, glow); iV_Line(x0 + 1, y0, x1 + 1, y1, glow); iV_Line(x0, y0 - 1, x1, y1 - 1, glow); iV_Line(x0, y0 + 1, x1, y1 + 1, glow); (void)sh; iV_Line(x0, y0, x1, y1, pal_RGBA(std::min(255, ln.byte.r + 55), std::min(255, ln.byte.g + 55), std::min(255, ln.byte.b + 55), 255)); }
    void drawStateInitialBadge(const std::string& code, int cx, int cy, bool isSel, bool isHov) { int bx = cx - 12, by = cy - 7; pie_UniTransBoxFill(bx, by, bx + 24, by + 15, isSel ? pal_RGBA(36, 38, 32, 245) : (isHov ? pal_RGBA(22, 38, 58, 232) : pal_RGBA(10, 16, 25, 215))); iV_Box(bx, by, bx + 24, by + 15, isSel ? pal_RGBA(198, 182, 128, 255) : (isHov ? pal_RGBA(120, 175, 225, 235) : pal_RGBA(58, 78, 104, 200))); { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(code.c_str(), static_cast<float>(bx + 4), static_cast<float>(by + 11), font_regular); } }
}
void renderUsaOverworldUi()
{
    UsaCampaignState& camp = getUsaCampaignState();
    const int sw = std::max(1024, static_cast<int>(screenWidth)), sh = std::max(700, static_cast<int>(screenHeight));
    const float sx = static_cast<float>(sw) / 1360.0f, sy = static_cast<float>(sh) / 780.0f;
    const int mx = mouseX(), my = mouseY();
    if (!camp.campaignConfigured)
    {
        pie_BoxFill(0, 0, sw, sh, pal_RGBA(8, 13, 21, 255));
        for (int gx = 0; gx < sw; gx += 48) iV_Line(gx, 0, gx, sh, pal_RGBA(16, 26, 40, 140));
        for (int gy = 0; gy < sh; gy += 48) iV_Line(0, gy, sw, gy, pal_RGBA(16, 26, 40, 140));
        drawWzPlate(static_cast<int>(270 * sx), static_cast<int>(110 * sy), static_cast<int>(820 * sx), static_cast<int>(555 * sy), pal_RGBA(15, 22, 33, 248), pal_RGBA(98, 124, 158, 255), true);
        drawWzPng("image_intel_campaign.png", static_cast<int>(296 * sx), static_cast<int>(132 * sy), 30, 30);
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("STRATEGIC COMMAND // FACTION INITIALIZATION (STARTING SECTOR: CALIFORNIA)", 338.0f * sx, 153.0f * sy, font_regular); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("1. ENTER COMMAND FACTION NAME (TYPE ON KEYBOARD OR SELECT PRESET):", 310.0f * sx, 212.0f * sy, font_regular); }
        drawWzPlate(static_cast<int>(310 * sx), static_cast<int>(226 * sy), static_cast<int>(740 * sx), static_cast<int>(44 * sy), pal_RGBA(10, 16, 25, 255), pal_RGBA(120, 165, 215, 255), false);
        std::string typedStr = camp.playerFactionName + "_";
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(typedStr.c_str(), 328.0f * sx, 254.0f * sy, font_regular); }
        const char* presets[5] = { "The Project", "Iron Vanguard", "Pacific Union", "Liberty Command", "Solar Coalition" };
        for (int p = 0; p < 5; ++p) { int px = static_cast<int>((310 + p * 150) * sx), py = static_cast<int>(296 * sy); bool act = (camp.playerFactionName == presets[p]); drawWzButton(px, py, static_cast<int>(142 * sx), static_cast<int>(30 * sy), presets[p], pal_RGBA(21,31,46,246), pal_RGBA(88,112,144,220), act || hitRect(mx, my, px, py, static_cast<int>(142 * sx), static_cast<int>(30 * sy))); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("2. SELECT EXCLUSIVE FACTION COLOR (RESERVED ? AI OPPONENTS CANNOT USE THESE):", 310.0f * sx, 376.0f * sy, font_regular); }
        const char* colNames[8] = { "Cobalt Blue", "Emerald Cyan", "Crimson Red", "Royal Violet", "Arctic Gold", "Titanium Silver", "Deep Indigo", "Teal Horizon" };
        const uint8_t pCols[8][3] = { {44,84,136}, {32,108,96}, {136,46,52}, {92,56,128}, {148,122,42}, {102,112,126}, {52,58,124}, {36,96,118} };
        for (int c = 0; c < 8; ++c) { int cx = static_cast<int>((310 + (c % 4) * 188) * sx), cy = static_cast<int>((395 + (c / 4) * 52) * sy), cw = static_cast<int>(178 * sx), ch = static_cast<int>(42 * sy); bool selC = (camp.playerColorIndex == c); drawWzButton(cx, cy, cw, ch, colNames[c], pal_RGBA(21,31,46,246), pal_RGBA(88,112,144,220), selC || hitRect(mx, my, cx, cy, cw, ch)); pie_BoxFill(cx + cw - 26, cy + 11, cx + cw - 8, cy + 31, pal_RGBA(pCols[c][0], pCols[c][1], pCols[c][2], 255)); iV_Box(cx + cw - 26, cy + 11, cx + cw - 8, cy + 31, pal_RGBA(215, 230, 248, 255)); }
        UsaColor prev = getUsaFactionColor(UsaFaction::THE_PROJECT, false);
        drawWzPlate(static_cast<int>(310 * sx), static_cast<int>(512 * sy), static_cast<int>(740 * sx), static_cast<int>(50 * sy), pal_RGBA(12, 18, 28, 245), pal_RGBA(70, 100, 138, 240), false);
        pie_BoxFill(static_cast<int>(326 * sx), static_cast<int>(525 * sy), static_cast<int>(354 * sx), static_cast<int>(549 * sy), pal_RGBA(prev.r, prev.g, prev.b, 255));
        iV_Box(static_cast<int>(326 * sx), static_cast<int>(525 * sy), static_cast<int>(354 * sx), static_cast<int>(549 * sy), pal_RGBA(225, 240, 255, 255));
        std::string prevTxt = "MAP PREVIEW:  " + (camp.playerFactionName.empty() ? std::string("The Project") : camp.playerFactionName) + "   |   HQ: CALIFORNIA [CA]   |   VS. NEO PARADIGM [TX] & 12 SCAV WARLORD CLUSTERS";
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(prevTxt.c_str(), 368.0f * sx, 542.0f * sy, font_regular); }
        int lBtnX = static_cast<int>(460 * sx), lBtnY = static_cast<int>(585 * sy), lBtnW = static_cast<int>(440 * sx), lBtnH = static_cast<int>(48 * sy);
        drawWzButton(lBtnX, lBtnY, lBtnW, lBtnH, "LAUNCH RECLAMATION CAMPAIGN", pal_RGBA(24, 52, 86, 255), pal_RGBA(140, 185, 235, 255), hitRect(mx, my, lBtnX, lBtnY, lBtnW, lBtnH));
        return;
    }

    pie_BoxFill(0, 0, sw, sh, pal_RGBA(8, 13, 21, 255));
    for (int gx = 0; gx < sw; gx += 48) iV_Line(gx, 0, gx, sh, pal_RGBA(16, 26, 40, 140));
    for (int gy = 0; gy < sh; gy += 48) iV_Line(0, gy, sw, gy, pal_RGBA(16, 26, 40, 140));

    drawWzPlate(static_cast<int>(15 * sx), static_cast<int>(12 * sy), static_cast<int>(1330 * sx), static_cast<int>(44 * sy), pal_RGBA(15, 24, 38, 250), pal_RGBA(70, 135, 195, 255), true);
    int ownedCount = 0, totalIncome = 0;
    for (const auto& s : camp.states) if (s.owner == UsaFaction::THE_PROJECT) { ownedCount++; totalIncome += s.powerIncome; }
    std::string header = "WARZONE 2020 // GLOBAL RECLAMATION   |   TURN: " + std::to_string(camp.turn) +
                         "   |   POWER: " + std::to_string(camp.power) + " (+" + std::to_string(totalIncome) + "/T)" +
                         "   |   SECTORS: " + std::to_string(ownedCount) + "/" + std::to_string(camp.states.size());
    drawWzPng("image_intel_campaign.png", static_cast<int>(22 * sx), static_cast<int>(18 * sy), 28, 28);
    { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(header.c_str(), 58.0f * sx, 38.0f * sy, font_regular); }

    int sysBtnX = static_cast<int>(1175 * sx), sysBtnY = static_cast<int>(17 * sy), sysBtnW = static_cast<int>(160 * sx), sysBtnH = static_cast<int>(34 * sy);
    drawWzButton(sysBtnX, sysBtnY, sysBtnW, sysBtnH, "SYSTEM MENU",
                 systemMenuOpen ? pal_RGBA(45, 105, 175, 255) : pal_RGBA(24, 42, 68, 255),
                 pal_RGBA(135, 215, 255, 255), hitRect(mx, my, sysBtnX, sysBtnY, sysBtnW, sysBtnH));

    int mapX = static_cast<int>(15 * sx), mapY = static_cast<int>(65 * sy), mapW = static_cast<int>(880 * sx), mapH = static_cast<int>(655 * sy);
    drawWzPlate(mapX, mapY, mapW, mapH, pal_RGBA(9, 17, 28, 255), pal_RGBA(55, 105, 155, 255), true);

    const float mapScaleY = sy * 1.24f, mapOffY = -20.0f * sy;
    drawRetroOceanAndRadar(mapX, mapY, mapW, mapH, sx, sy);
    const UsaVec2 hoverPt{ static_cast<float>(mx) / sx, (static_cast<float>(my) - mapOffY) / mapScaleY };
    for (int i = 0; i < static_cast<int>(camp.states.size()); ++i) { const Territory& st = camp.states[i]; bool isSel = (i == camp.selectedIndex), isHov = usaPointInPolygon(hoverPt, st.polygon); UsaColor c = getUsaFactionColor(st.owner, isSel || isHov); fillUsaPolygon(shiftPoly(st.polygon, mapScaleY, mapOffY), sx, mapScaleY, pal_RGBA(c.r, c.g, c.b, 255)); }
    for (int i = 0; i < static_cast<int>(camp.states.size()); ++i) { if (i == camp.selectedIndex) continue; const Territory& st = camp.states[i]; bool isHov = usaPointInPolygon(hoverPt, st.polygon); UsaColor c = getUsaFactionColor(st.owner, isHov); PIELIGHT ln = pal_RGBA(std::min(255, c.r + (isHov ? 115 : 75)), std::min(255, c.g + (isHov ? 115 : 75)), std::min(255, c.b + (isHov ? 115 : 75)), 240); for (size_t p = 0; p < st.polygon.size(); ++p) { const auto& a = st.polygon[p]; const auto& b = st.polygon[(p + 1) % st.polygon.size()]; drawFlushStateBorder(static_cast<int>(std::lround(a.x * sx)), static_cast<int>(std::lround(a.y * mapScaleY + mapOffY)), static_cast<int>(std::lround(b.x * sx)), static_cast<int>(std::lround(b.y * mapScaleY + mapOffY)), pal_RGBA(8, 12, 18, 235), ln); } }
    if (camp.selectedIndex >= 0 && camp.selectedIndex < static_cast<int>(camp.states.size())) { const Territory& selSt = camp.states[camp.selectedIndex]; for (size_t p = 0; p < selSt.polygon.size(); ++p) { const auto& a = selSt.polygon[p]; const auto& b = selSt.polygon[(p + 1) % selSt.polygon.size()]; drawFlushStateBorder(static_cast<int>(std::lround(a.x * sx)), static_cast<int>(std::lround(a.y * mapScaleY + mapOffY)), static_cast<int>(std::lround(b.x * sx)), static_cast<int>(std::lround(b.y * mapScaleY + mapOffY)), pal_RGBA(12, 10, 4, 255), pal_RGBA(198, 182, 128, 255)); } }
    for (int i = 0; i < static_cast<int>(camp.states.size()); ++i) { const Territory& st = camp.states[i]; bool isSel = (i == camp.selectedIndex), isHov = usaPointInPolygon(hoverPt, st.polygon); int cx = static_cast<int>(std::lround((st.labelPos.x + 8.0f) * sx)), cy = static_cast<int>(std::lround((st.labelPos.y + 5.0f) * mapScaleY + mapOffY)); int ox = 0, oy = 0; if (st.code == "RI") { ox = 26; oy = 10; } else if (st.code == "CT") { ox = 24; oy = 22; } else if (st.code == "DE") { ox = 26; oy = 6; } else if (st.code == "NJ") { ox = 24; oy = -2; } else if (st.code == "MD") { ox = 22; oy = 18; } if (ox != 0 || oy != 0) { int lx = cx + static_cast<int>(ox * sx), ly = cy + static_cast<int>(oy * sy); iV_Line(cx, cy, lx, ly, pal_RGBA(165, 195, 230, 220)); drawStateInitialBadge(st.code, lx, ly, isSel, isHov); } else { drawStateInitialBadge(st.code, cx, cy, isSel, isHov); } }
    uint64_t rMs = SDL_GetTicks(); int scanX = mapX + 4 + static_cast<int>((static_cast<float>(rMs % 4400ULL) / 4400.0f) * static_cast<float>(mapW - 8)); for (int b = 1; b <= 14; ++b) { int bx0 = std::max(mapX + 4, scanX - b * 5); int bx1 = bx0 + 5; if (bx1 > mapX + 4) pie_UniTransBoxFill(bx0, mapY + 4, bx1, mapY + mapH - 4, pal_RGBA(45, 215, 255, static_cast<uint8_t>(std::max(0, 62 - b * 4)))); } iV_Line(scanX, mapY + 4, scanX, mapY + mapH - 4, pal_RGBA(155, 248, 255, 235)); { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("SAT-LINK // CONUS GRID 38N 97W", static_cast<float>(mapX + 14), static_cast<float>(mapY + 18), font_regular); }
    std::vector<UsaFaction> activeFactions = { UsaFaction::THE_PROJECT, UsaFaction::NEW_PARADIGM }; std::vector<int> factionCounts = { 0, 0 }; for (const auto& st : camp.states) { auto it = std::find(activeFactions.begin(), activeFactions.end(), st.owner); if (it == activeFactions.end()) { activeFactions.push_back(st.owner); factionCounts.push_back(1); } else { factionCounts[std::distance(activeFactions.begin(), it)]++; } } std::vector<size_t> visIdx; for (size_t f = 0; f < activeFactions.size(); ++f) { if (factionCounts[f] > 0 || activeFactions[f] == UsaFaction::THE_PROJECT || activeFactions[f] == UsaFaction::NEW_PARADIGM) visIdx.push_back(f); } int cols = 5, rows = std::max(1, (static_cast<int>(visIdx.size()) + cols - 1) / cols); int legH = rows * 18 + 8, legX = mapX + 10, legY = mapY + mapH - legH - 6, legW = mapW - 20; pie_UniTransBoxFill(legX, legY, legX + legW, legY + legH, pal_RGBA(10, 17, 27, 240)); iV_Box(legX, legY, legX + legW, legY + legH, pal_RGBA(56, 86, 122, 230)); int colW = (legW - 16) / cols; for (size_t idx = 0; idx < visIdx.size(); ++idx) { size_t f = visIdx[idx]; int r = static_cast<int>(idx) / cols, c = static_cast<int>(idx) % cols; int curX = legX + 10 + c * colW, curY = legY + 5 + r * 18; UsaColor fc = getUsaFactionColor(activeFactions[f], false); pie_BoxFill(curX, curY + 1, curX + 11, curY + 12, pal_RGBA(fc.r, fc.g, fc.b, 255)); iV_Box(curX, curY + 1, curX + 11, curY + 12, pal_RGBA(std::min(255, fc.r + 85), std::min(255, fc.g + 85), std::min(255, fc.b + 85), 255)); std::string entry = getUsaFactionName(activeFactions[f]) + " [" + std::to_string(factionCounts[f]) + "]"; { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(entry.c_str(), static_cast<float>(curX + 16), static_cast<float>(curY + 11), font_regular); } }
    const int tabStartX = static_cast<int>(910 * sx), tabY = static_cast<int>(65 * sy), tabW = static_cast<int>(83 * sx), tabH = static_cast<int>(36 * sy), tabGap = static_cast<int>(5 * sx);
    std::array<const char*, 5> tabNames = {{ "SECTOR", "TAC-OPS", "RESEARCH", "DESIGN", "C-AVATAR" }};
    for (int tb = 0; tb < 5; ++tb)
    {
        int tx = tabStartX + tb * (tabW + tabGap);
        bool active = (activeRightTab == tb);
        drawWzButton(tx, tabY, tabW, tabH, tabNames[tb],
            active ? pal_RGBA(32, 86, 145, 255) : pal_RGBA(16, 24, 36, 250),
            active ? pal_RGBA(135, 225, 255, 255) : pal_RGBA(60, 100, 145, 255),
            !systemMenuOpen && hitRect(mx, my, tx, tabY, tabW, tabH));
    }

    drawWzPlate(static_cast<int>(910 * sx), static_cast<int>(108 * sy), static_cast<int>(435 * sx), static_cast<int>(612 * sy), pal_RGBA(16, 24, 36, 250), pal_RGBA(65, 115, 165, 255), true);
    const int bx = static_cast<int>(922 * sx), bw = static_cast<int>(411 * sx);

    if (activeRightTab == 0)
    {
        const Territory& sel = camp.states[camp.selectedIndex];
        drawWzPlate(bx, static_cast<int>(122 * sy), bw, static_cast<int>(126 * sy), pal_RGBA(12, 18, 28, 250), pal_RGBA(50, 85, 125, 255), false);
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(("SECTOR: " + sel.name + " [" + sel.code + "]").c_str(), 934.0f * sx, 146.0f * sy, font_regular); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(("FACTION: " + getUsaFactionName(sel.owner)).c_str(), 934.0f * sx, 172.0f * sy, font_regular); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(("POWER YIELD: +" + std::to_string(sel.powerIncome) + " PWR / TURN").c_str(), 934.0f * sx, 198.0f * sy, font_regular); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(("COMBAT ZONE: " + sel.wzMap + "  |  ASSETS: " + std::to_string(sel.savedEntities.size())).c_str(), 934.0f * sx, 224.0f * sy, font_regular); }

        bool owned = (sel.owner == UsaFaction::THE_PROJECT);
        int depY = static_cast<int>(265 * sy), depH = static_cast<int>(44 * sy);
        drawWzButton(bx, depY, bw, depH, owned ? "ENTER BASE COMMAND & GARRISON" : "LAUNCH TACTICAL INVASION",
            owned ? pal_RGBA(24, 78, 132, 255) : pal_RGBA(135, 32, 32, 255),
            owned ? pal_RGBA(95, 185, 255, 255) : pal_RGBA(255, 105, 105, 255), !systemMenuOpen && hitRect(mx, my, bx, depY, bw, depH));
        if (!owned)
        {
            int genSlots = camp.general.bodyId.empty() ? 0 : 1, usedSlots = genSlots; for (const auto& m : camp.invasionLoadout) usedSlots += m.count;
            std::string capHdr = "PRE-BATTLE DEPLOYMENT MANIFEST (" + std::to_string(usedSlots) + "/10 SLOTS)";
            { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(capHdr.c_str(), static_cast<float>(bx), static_cast<float>(332 * sy), font_regular); }
            { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(genSlots > 0 ? "[1 SLOT] COMMAND AVATAR (AUTO-BOARDED)" : "[0 SLOTS] C-AVATAR UNBUILT (BUILD IN C-AVATAR TAB)", static_cast<float>(bx), static_cast<float>(350 * sy), font_regular); }
            for (int s = 0; s < std::min<int>(5, static_cast<int>(camp.squad.size())); ++s)
            {
                int ry = static_cast<int>((360 + s * 34) * sy); const auto& bp = camp.squad[s];
                int curIn = 0; for (const auto& m : camp.invasionLoadout) if (m.name == bp.name && m.bodyId == bp.bodyId && m.weaponId == bp.weaponId) curIn = m.count;
                drawWzPlate(bx, ry, bw - static_cast<int>(84 * sx), static_cast<int>(28 * sy), pal_RGBA(14,20,30,240), pal_RGBA(52,72,98,220), false);
                std::string rowTxt = bp.name + "  [DEPLOY: " + std::to_string(curIn) + "]";
                { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(rowTxt.c_str(), static_cast<float>(bx + 8), static_cast<float>(ry + 18), font_regular); }
                drawWzButton(bx + bw - static_cast<int>(78 * sx), ry, static_cast<int>(34 * sx), static_cast<int>(28 * sy), "-", pal_RGBA(22,32,48,245), pal_RGBA(95,130,175,255), hitRect(mx, my, bx + bw - static_cast<int>(78 * sx), ry, static_cast<int>(34 * sx), static_cast<int>(28 * sy)));
                drawWzButton(bx + bw - static_cast<int>(38 * sx), ry, static_cast<int>(34 * sx), static_cast<int>(28 * sy), "+", pal_RGBA(22,32,48,245), pal_RGBA(95,130,175,255), hitRect(mx, my, bx + bw - static_cast<int>(38 * sx), ry, static_cast<int>(34 * sx), static_cast<int>(28 * sy)));
            }
            { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("DROP: 10-CAP TRANSPORT | 4:00 PREP | 5 WAVES | FACTORY RAIDS", static_cast<float>(bx), static_cast<float>(550 * sy), font_regular); }
        }
    }
    else if (activeRightTab == 1)
    {
        drawWzPlate(bx, static_cast<int>(120 * sy), bw, static_cast<int>(164 * sy), pal_RGBA(12, 18, 28, 250), pal_RGBA(255, 165, 65, 255), false);
        { iV_SetTextColour(pal_RGBA(255, 195, 95, 255)); iV_DrawText("TAC-OPS // TIER 1: SMALL BASE ASSAULT", 934.0f * sx, 142.0f * sy, font_regular); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("Solo Command Avatar assault on a generated", 934.0f * sx, 168.0f * sy, font_regular); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("Scavenger outpost with active factories.", 934.0f * sx, 190.0f * sy, font_regular); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("OBJ: Destroy all base structures (walls detonate).", 934.0f * sx, 214.0f * sy, font_regular); }
        { iV_SetTextColour(pal_RGBA(120, 245, 175, 255)); iV_DrawText(("ARMORY STOCKPILE: " + std::to_string(camp.general.weaponInventory.size()) + " WEAPONS").c_str(), 934.0f * sx, 244.0f * sy, font_regular); }

        const char* kTiers[4] = {
            "[TIER 1] SMALL BASE ASSAULT  [AVAILABLE]",
            "[TIER 2] CONVOY INTERCEPT    [LOCKED]",
            "[TIER 3] NEXUS RELAY RAID    [LOCKED]",
            "[TIER 4] APEX CITADEL SIEGE  [LOCKED]"
        };
        for (int t = 0; t < 4; ++t)
        {
            int ty = static_cast<int>((296 + t * 52) * sy), th = static_cast<int>(44 * sy);
            bool open = (t == 0);
            drawWzButton(bx, ty, bw, th, kTiers[t],
                open ? pal_RGBA(32, 68, 108, 255) : pal_RGBA(18, 22, 30, 235),
                open ? pal_RGBA(125, 215, 255, 255) : pal_RGBA(75, 85, 105, 220),
                !systemMenuOpen && hitRect(mx, my, bx, ty, bw, th));
        }
        drawWzButton(bx, static_cast<int>(516 * sy), bw, static_cast<int>(46 * sy), "DEPLOY COMMAND AVATAR (TIER 1 OP)",
            pal_RGBA(135, 42, 28, 255), pal_RGBA(255, 165, 85, 255),
            !systemMenuOpen && hitRect(mx, my, bx, static_cast<int>(516 * sy), bw, static_cast<int>(46 * sy)));
    }
    else if (activeRightTab == 2)
    {
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("STRATEGIC RESEARCH MODULES:", 926.0f * sx, 134.0f * sy, font_regular); }
        for (int t = 0; t < static_cast<int>(camp.techs.size()); ++t)
        {
            const TechUpgrade& tech = camp.techs[t];
            int ty = static_cast<int>((150 + t * 92) * sy), th = static_cast<int>(78 * sy);
            drawWzButton(bx, ty, bw, th, (tech.unlocked ? "[ONLINE] " : "[" + std::to_string(tech.cost) + " PWR] ") + tech.label,
                tech.unlocked ? pal_RGBA(22, 78, 54, 255) : pal_RGBA(24, 34, 48, 255),
                tech.unlocked ? pal_RGBA(95, 225, 155, 255) : pal_RGBA(85, 140, 195, 255), !systemMenuOpen && hitRect(mx, my, bx, ty, bw, th));
        }
    }
    else if (activeRightTab == 3)
    {
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("EXPEDITIONARY UNIT BLUEPRINT:", 926.0f * sx, 138.0f * sy, font_regular); }
        const auto& curB = camp.bodies[selBodyIdx]; const auto& curP = camp.props[selPropIdx]; const auto& curW = camp.weapons[selWeapIdx];
        int unitCost = curB.cost + curP.cost + curW.cost, bh = static_cast<int>(32 * sy);
        drawWzButton(bx, static_cast<int>(158 * sy), bw, bh, "<  CHASSIS: " + curB.name + "  >", pal_RGBA(24, 34, 48, 255), pal_RGBA(85, 140, 195, 255), !systemMenuOpen && hitRect(mx, my, bx, static_cast<int>(158 * sy), bw, bh));
        drawWzButton(bx, static_cast<int>(198 * sy), bw, bh, "<  DRIVE:   " + curP.name + "  >", pal_RGBA(24, 34, 48, 255), pal_RGBA(85, 140, 195, 255), !systemMenuOpen && hitRect(mx, my, bx, static_cast<int>(198 * sy), bw, bh));
        drawWzButton(bx, static_cast<int>(238 * sy), bw, bh, "<  TURRET:  " + curW.name + "  >", pal_RGBA(24, 34, 48, 255), pal_RGBA(85, 140, 195, 255), !systemMenuOpen && hitRect(mx, my, bx, static_cast<int>(238 * sy), bw, bh));
        drawWzButton(bx, static_cast<int>(290 * sy), bw, static_cast<int>(38 * sy), "+ ASSEMBLE DIVISION UNIT (" + std::to_string(unitCost) + " PWR)",
                     pal_RGBA(26, 82, 136, 255), pal_RGBA(110, 195, 255, 255), !systemMenuOpen && hitRect(mx, my, bx, static_cast<int>(290 * sy), bw, static_cast<int>(38 * sy)));
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("ACTIVE EXPEDITIONARY ROSTER:", 926.0f * sx, 362.0f * sy, font_regular); }
        for (size_t i = 0; i < std::min<size_t>(9, camp.squad.size()); ++i)
            { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(("[" + std::to_string(camp.squad[i].count) + "x] " + camp.squad[i].name).c_str(), 928.0f * sx, (390.0f + i * 26.0f) * sy, font_regular); }
    }
    else if (activeRightTab == 4)
    {
        drawWzPlate(bx, static_cast<int>(120 * sy), bw, static_cast<int>(124 * sy), pal_RGBA(12, 18, 28, 250), pal_RGBA(245, 195, 75, 255), false);
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("UNIT: COMMAND AVATAR [DRAGON CHASSIS]", 934.0f * sx, 142.0f * sy, font_regular); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(("HULL: " + camp.general.bodyId + "  |  DRIVE: " + camp.general.propId).c_str(), 934.0f * sx, 166.0f * sy, font_regular); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(("SLOT 1: " + camp.general.weapon1Id + "  |  SLOT 2: " + camp.general.weapon2Id).c_str(), 934.0f * sx, 190.0f * sy, font_regular); }
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("COMMAND CORE: Built-In Tactical Uplink", 934.0f * sx, 214.0f * sy, font_regular); }

        drawWzButton(bx, static_cast<int>(254 * sy), bw, static_cast<int>(38 * sy), "AVATAR GARAGE",
                     pal_RGBA(32, 76, 132, 255), pal_RGBA(125, 210, 255, 255), !systemMenuOpen && !generalDesignBayOpen && !avatarSkillTreeOpen && hitRect(mx, my, bx, static_cast<int>(254 * sy), bw, static_cast<int>(38 * sy)));

        drawWzButton(bx, static_cast<int>(300 * sy), bw, static_cast<int>(38 * sy), "SKILL TREE",
                     pal_RGBA(78, 56, 22, 255), pal_RGBA(245, 195, 75, 255), !systemMenuOpen && !generalDesignBayOpen && !avatarSkillTreeOpen && !equipAvatarOpen && hitRect(mx, my, bx, static_cast<int>(300 * sy), bw, static_cast<int>(38 * sy)));

        drawWzButton(bx, static_cast<int>(346 * sy), bw, static_cast<int>(38 * sy), "EQUIP AVATAR (" + std::to_string(camp.general.weaponInventory.size()) + ")",
                     pal_RGBA(58, 34, 88, 255), pal_RGBA(195, 125, 255, 255), !systemMenuOpen && !generalDesignBayOpen && !avatarSkillTreeOpen && !equipAvatarOpen && hitRect(mx, my, bx, static_cast<int>(346 * sy), bw, static_cast<int>(38 * sy)));

        drawWzPlate(bx, static_cast<int>(394 * sy), bw, static_cast<int>(256 * sy), pal_RGBA(12, 18, 28, 240), pal_RGBA(55, 85, 125, 230), false);
        { iV_SetTextColour(pal_RGBA(135, 220, 255, 255)); iV_DrawText("EQUIPPED TAC-OPS ARMAMENTS:", 934.0f * sx, 416.0f * sy, font_regular); }
        for (int sl = 0; sl < 3; ++sl)
        {
            const AvatarWeaponItem* eq = usaGetEquippedAvatarSlotItem(sl);
            std::string line = "SLOT " + std::to_string(sl + 1) + ": " + (eq ? (std::string("[") + usaGetRarityName(eq->rarity) + "] " + eq->displayName) : "STANDARD ISSUE");
            iV_SetTextColour(eq ? pal_RGBA(255, 215, 105, 255) : pal_RGBA(185, 200, 220, 255));
            iV_DrawText(line.c_str(), 934.0f * sx, (438.0f + sl * 21.0f) * sy, font_regular);
        }
        int nextXp = usaGetHeroXpForNextLevel(camp.general.heroLevel);
        std::string lvHdr = "LVL " + std::to_string(camp.general.heroLevel) + "  |  XP: " + std::to_string(camp.general.heroXp) + "/" + std::to_string(nextXp) + "  |  PTS: " + std::to_string(camp.general.statPoints);
        iV_SetTextColour(pal_RGBA(255, 220, 95, 255));
        iV_DrawText(lvHdr.c_str(), 934.0f * sx, 506.0f * sy, font_regular);
        const char* sNames[6] = { "HULLPOINTS", "ARMOR", "DAMAGE", "RANGE", "ROF", "SPEED" };
        int sVals[6] = { camp.general.ptsHp, camp.general.ptsArmor, camp.general.ptsDamage, camp.general.ptsRange, camp.general.ptsRof, camp.general.ptsSpeed };
        for (int s = 0; s < 6; ++s)
        {
            int py = static_cast<int>((522 + s * 21) * sy);
            std::string sTxt = std::string(sNames[s]) + ": +" + std::to_string(sVals[s]);
            iV_SetTextColour(WZCOL_WHITE);
            iV_DrawText(sTxt.c_str(), 934.0f * sx, static_cast<float>(py + 14), font_regular);
            if (camp.general.statPoints > 0)
            {
                drawWzButton(bx + bw - static_cast<int>(44 * sx), py, static_cast<int>(36 * sx), static_cast<int>(18 * sy), "+",
                             pal_RGBA(28, 92, 58, 255), pal_RGBA(120, 245, 175, 255),
                             !systemMenuOpen && !equipAvatarOpen && !avatarSkillTreeOpen && hitRect(mx, my, bx + bw - static_cast<int>(44 * sx), py, static_cast<int>(36 * sx), static_cast<int>(18 * sy)));
            }
        }
    }
    // Dedicated END TURN Button at bottom of Right Console
    int etY = static_cast<int>(666 * sy), etH = static_cast<int>(42 * sy);
    drawWzButton(bx, etY, bw, etH, "END TURN  (+" + std::to_string(totalIncome) + " PWR)",
                 pal_RGBA(24, 92, 60, 255), pal_RGBA(95, 235, 160, 255), !systemMenuOpen && hitRect(mx, my, bx, etY, bw, etH));

    // Bottom Telemetry Ticker
    drawWzPlate(static_cast<int>(15 * sx), static_cast<int>(730 * sy), static_cast<int>(1330 * sx), static_cast<int>(36 * sy), pal_RGBA(12, 18, 28, 255), pal_RGBA(55, 95, 140, 255), false);
    { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(("SYS // " + overworldStatus).c_str(), 28.0f * sx, 753.0f * sy, font_regular); }

    // Modal System Menu Overlay (Save, Load, Audio/GFX Options, New Campaign, Quit, Resume)
    if (generalDesignBayOpen)
    {
        pie_UniTransBoxFill(0, 0, sw, sh, pal_RGBA(3, 7, 16, 215));
        const int dw = static_cast<int>(920 * sx), dh = static_cast<int>(540 * sy);
        const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(105 * sy);

        drawWzPlate(dx0, dy0, dw, dh, pal_RGBA(10, 20, 42, 252), pal_RGBA(64, 145, 230, 255), true);
        drawWzPlate(dx0 + 6, dy0 + 6, dw - 12, static_cast<int>(34 * sy), pal_RGBA(16, 36, 74, 255), pal_RGBA(85, 170, 250, 255), false);
        drawWzPng("image_design_down.png", dx0 + 12, dy0 + 8, 28, 28);
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("UNIT DESIGN // DRAGON COMMAND GENERAL (BUILT-IN COMMAND BRAIN)", static_cast<float>(dx0 + 46), static_cast<float>(dy0 + 28), font_regular); }

        // Top-Right [X] Close Button
        int closeX = dx0 + dw - static_cast<int>(44 * sx), closeY = dy0 + 6, closeW = static_cast<int>(38 * sx), closeH = static_cast<int>(34 * sy);
        drawWzPlate(closeX, closeY, closeW, closeH, pal_RGBA(120, 32, 32, 255), pal_RGBA(255, 115, 105, 255), false);
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("X", static_cast<float>(closeX + 14), static_cast<float>(closeY + 22), font_regular); }

        // 4 Native Warzone 2100 Design Category Buttons (BODY, DRIVE, TURRET 1, TURRET 2)
        const int catX = dx0 + static_cast<int>(20 * sx), catY = dy0 + static_cast<int>(52 * sy);
        const int catW = static_cast<int>(102 * sx), catH = static_cast<int>(38 * sy), catGap = static_cast<int>(6 * sx);
        std::array<const char*, 4> catLabels = {{ "BODY", "DRIVE", "SLOT 1", "SLOT 2" }};
        std::array<const char*, 4> catPngUp   = {{ "image_des_body.png", "image_des_propulsion.png", "image_des_turret.png", "image_des_turret.png" }};
        std::array<const char*, 4> catPngDown = {{ "image_des_bodyh.png", "image_des_propulsionh.png", "image_des_turreth.png", "image_des_turreth.png" }};
        for (int c = 0; c < 4; ++c)
        {
            int tx = catX + c * (catW + catGap);
            bool active = (generalDesignCategory == c);
            bool hov = hitRect(mx, my, tx, catY, catW, catH);
            drawWzPlate(tx, catY, catW, catH,
                active ? pal_RGBA(28, 78, 148, 255) : (hov ? pal_RGBA(20, 44, 84, 255) : pal_RGBA(14, 26, 52, 255)),
                active ? pal_RGBA(145, 225, 255, 255) : pal_RGBA(55, 110, 175, 255), false);
            drawWzPng(active ? catPngDown[c] : catPngUp[c], tx + 6, catY + 4, 30, 30);
            { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(catLabels[c], static_cast<float>(tx + 42), static_cast<float>(catY + (catH / 2) + 4), font_regular); }
        }

        const std::vector<GeneralPartOption>* activeList = &camp.general.bodyOptions;
        std::string activeId = camp.general.bodyId;
        const char* cardPng = "image_des_body.png";
        if (generalDesignCategory == 1) { activeList = &camp.general.propOptions; activeId = camp.general.propId; cardPng = "image_des_propulsion.png"; }
        else if (generalDesignCategory == 2) { activeList = &camp.general.weap1Options; activeId = camp.general.weapon1Id; cardPng = "image_des_turret.png"; }
        else if (generalDesignCategory == 3) { activeList = &camp.general.weap2Options; activeId = camp.general.weapon2Id; cardPng = "image_des_turret.png"; }

        const int cardX = dx0 + static_cast<int>(20 * sx), cardW = static_cast<int>(426 * sx), cardH = static_cast<int>(54 * sy);
        for (int idx = 0; idx < static_cast<int>(activeList->size()); ++idx)
        {
            const auto& item = (*activeList)[idx];
            int cardY = dy0 + static_cast<int>((102 + idx * 62) * sy);
            bool selected = (item.id == activeId);
            bool hov = hitRect(mx, my, cardX, cardY, cardW, cardH);

            drawWzPlate(cardX, cardY, cardW, cardH,
                selected ? pal_RGBA(24, 66, 128, 255) : (hov ? pal_RGBA(20, 44, 84, 255) : pal_RGBA(13, 24, 48, 255)),
                selected ? pal_RGBA(255, 215, 80, 255) : pal_RGBA(58, 120, 195, 255), false);

            drawWzPng(cardPng, cardX + 10, cardY + 11, 32, 32);
            if (selected) drawWzPng("image_des_hilight.png", cardX + 4, cardY + 4, cardW - 8, cardH - 8);

            { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(item.name.c_str(), static_cast<float>(cardX + static_cast<int>(58 * sx)), static_cast<float>(cardY + 22), font_regular); }
            std::string subLine = "RATING: " + std::to_string(item.statBonus) + "%   |   ID: " + item.id;
            { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(subLine.c_str(), static_cast<float>(cardX + static_cast<int>(58 * sx)), static_cast<float>(cardY + 42), font_regular); }
        }
        const int rx = dx0 + static_cast<int>(466 * sx), rw = static_cast<int>(432 * sx);
        const int prevY = dy0 + static_cast<int>(52 * sy), prevH = static_cast<int>(215 * sy);
        drawWzPlate(rx, prevY, rw, prevH, pal_RGBA(6, 12, 26, 255), pal_RGBA(64, 145, 230, 255), true);
        for (int gx = rx + 24; gx < rx + rw; gx += 32) iV_Line(gx, prevY + 4, gx, prevY + prevH - 4, pal_RGBA(16, 36, 68, 130));
        for (int gy = prevY + 24; gy < prevY + prevH; gy += 32) iV_Line(rx + 4, gy, rx + rw - 4, gy, pal_RGBA(16, 36, 68, 130));

        float angle = static_cast<float>(SDL_GetTicks() % 6000ULL) * (6.28318f / 6000.0f);
        float ca = std::cos(angle), sa = std::sin(angle);
        int cx = rx + rw / 2, cy = prevY + prevH / 2 + 6;
        auto proj = [&](float lx, float ly, float lz) -> std::pair<int, int> {
            float rx3 = lx * ca - ly * sa;
            float ry3 = lx * sa + ly * ca;
            return { cx + static_cast<int>(rx3 * sx), cy + static_cast<int>((ry3 * 0.52f - lz) * sy) };
        };

        auto drawBox3D = [&](float x0, float y0, float z0, float x1, float y1, float z1, PIELIGHT col) {
            auto p000 = proj(x0,y0,z0), p100 = proj(x1,y0,z0), p110 = proj(x1,y1,z0), p010 = proj(x0,y1,z0);
            auto p001 = proj(x0,y0,z1), p101 = proj(x1,y0,z1), p111 = proj(x1,y1,z1), p011 = proj(x0,y1,z1);
            iV_Line(p000.first,p000.second,p100.first,p100.second,col); iV_Line(p100.first,p100.second,p110.first,p110.second,col);
            iV_Line(p110.first,p110.second,p010.first,p010.second,col); iV_Line(p010.first,p010.second,p000.first,p000.second,col);
            iV_Line(p001.first,p001.second,p101.first,p101.second,col); iV_Line(p101.first,p101.second,p111.first,p111.second,col);
            iV_Line(p111.first,p111.second,p011.first,p011.second,col); iV_Line(p011.first,p011.second,p001.first,p001.second,col);
            iV_Line(p000.first,p000.second,p001.first,p001.second,col); iV_Line(p100.first,p100.second,p101.first,p101.second,col);
            iV_Line(p110.first,p110.second,p111.first,p111.second,col); iV_Line(p010.first,p010.second,p011.first,p011.second,col);
        };
        drawBox3D(-68, -42, -10, 68, -26, 8, pal_RGBA(95, 165, 235, 220));
        drawBox3D(-68,  26, -10, 68,  42, 8, pal_RGBA(95, 165, 235, 220));
        drawBox3D(-56, -26,  -4, 56,  26, 18, pal_RGBA(115, 215, 255, 255));
        drawBox3D(-22, -22,  18, 12,  -4, 32, pal_RGBA(255, 125, 95, 255));
        drawBox3D(-22,   4,  18, 12,  22, 32, pal_RGBA(255, 125, 95, 255));
        drawBox3D( 12, -15,  23, 66, -11, 27, pal_RGBA(255, 175, 120, 255));
        drawBox3D( 12,  11,  23, 66,  15, 27, pal_RGBA(255, 175, 120, 255));
        drawBox3D(-38, -10,  18, -22, 10, 36, pal_RGBA(255, 225, 95, 255));
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("DRAGON TWIN-TURRET TURNTABLE  [CMD BRAIN BUILT-IN]", static_cast<float>(rx + 12), static_cast<float>(prevY + 20), font_regular); }

        auto findStat = [](const std::string& id, const std::vector<GeneralPartOption>& opts) -> int {
            for (const auto& o : opts) if (o.id == id) return o.statBonus;
            return 80;
        };
        int sBody = findStat(camp.general.bodyId, camp.general.bodyOptions);
        int sProp = findStat(camp.general.propId, camp.general.propOptions);
        int sW1   = findStat(camp.general.weapon1Id, camp.general.weap1Options);
        int sW2   = findStat(camp.general.weapon2Id, camp.general.weap2Options);

        const int statY = prevY + prevH + static_cast<int>(10 * sy), statH = static_cast<int>(190 * sy);
        drawWzPlate(rx, statY, rw, statH, pal_RGBA(12, 24, 48, 255), pal_RGBA(58, 125, 205, 255), false);

        auto drawWzSegmentedBar = [&](int rowY, const char* lbl, int pct, PIELIGHT litCol) {
            { iV_SetTextColour(WZCOL_WHITE); iV_DrawText(lbl, static_cast<float>(rx + 14), static_cast<float>(rowY + 13), font_regular); }
            int segX0 = rx + static_cast<int>(138 * sx);
            int totalSegs = 20, segW = static_cast<int>(11 * sx), segGap = static_cast<int>(2 * sx);
            int litCount = std::max(1, std::min(totalSegs, (pct * totalSegs) / 100));
            for (int s = 0; s < totalSegs; ++s)
            {
                int sx0 = segX0 + s * (segW + segGap);
                pie_BoxFill(sx0, rowY, sx0 + segW, rowY + 14, (s < litCount) ? litCol : pal_RGBA(18, 32, 58, 255));
            }
        };
        drawWzPng("image_des_armour_kinetic.png", rx + 8, statY + static_cast<int>(12 * sy), 22, 22);
        drawWzSegmentedBar(statY + static_cast<int>(16 * sy),  "  ARMOR:",  sBody, pal_RGBA(70, 185, 255, 255));
        drawWzPng("image_des_crosscountry.png", rx + 8, statY + static_cast<int>(44 * sy), 22, 22);
        drawWzSegmentedBar(statY + static_cast<int>(48 * sy),  "  DRIVE:",  sProp, pal_RGBA(80, 235, 145, 255));
        drawWzPng("image_des_damage.png", rx + 8, statY + static_cast<int>(76 * sy), 22, 22);
        drawWzSegmentedBar(statY + static_cast<int>(80 * sy),  "  SLOT 1:", sW1,   pal_RGBA(255, 115, 85, 255));
        drawWzPng("image_des_firerate.png", rx + 8, statY + static_cast<int>(108 * sy), 22, 22);
        drawWzSegmentedBar(statY + static_cast<int>(112 * sy), "  SLOT 2:", sW2,   pal_RGBA(255, 155, 75, 255));
        drawWzPng("image_des_command.png", rx + 8, statY + static_cast<int>(140 * sy), 22, 22);
        drawWzSegmentedBar(statY + static_cast<int>(144 * sy), "  HQ CORE:", 100,  pal_RGBA(255, 220, 85, 255));

        const int btnW = (rw - static_cast<int>(12 * sx)) / 2;
        const int btnY = dy0 + dh - static_cast<int>(60 * sy), btnH = static_cast<int>(44 * sy);
        (void)hitRect(mx, my, rx, btnY, btnW, btnH);
        bool hovExit = hitRect(mx, my, rx + btnW + static_cast<int>(12 * sx), btnY, btnW, btnH);

        drawWzPlate(rx, btnY, btnW, btnH, pal_RGBA(22, 82, 56, 255), pal_RGBA(95, 235, 160, 255), false);
        drawWzPng("image_des_save.png", rx + 10, btnY + 8, 28, 28);
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("SAVE DESIGN", static_cast<float>(rx + 46), static_cast<float>(btnY + 26), font_regular); }

        int exX = rx + btnW + static_cast<int>(12 * sx);
        drawWzPlate(exX, btnY, btnW, btnH, pal_RGBA(115, 36, 32, 255), pal_RGBA(245, 115, 105, 255), false);
        drawWzPng(hovExit ? "image_des_deleteh.png" : "image_des_delete.png", exX + 10, btnY + 8, 28, 28);
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("CLOSE BAY", static_cast<float>(exX + 46), static_cast<float>(btnY + 26), font_regular); }
    }

    if (equipAvatarOpen)
    {
        pie_UniTransBoxFill(0, 0, sw, sh, pal_RGBA(4, 8, 14, 195));
        const int dw = static_cast<int>(1040 * sx), dh = static_cast<int>(600 * sy);
        const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(85 * sy);
        drawWzPlate(dx0, dy0, dw, dh, pal_RGBA(12, 18, 28, 252), pal_RGBA(195, 125, 255, 255), true);
        iV_SetTextColour(pal_RGBA(215, 165, 255, 255));
        iV_DrawText("EQUIP COMMAND AVATAR  //  TAC-OPS 5-TIER WEAPON ARMORY", static_cast<float>(dx0 + 24 * sx), static_cast<float>(dy0 + 28 * sy), font_large);
        drawWzButton(dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy), "X",
                     pal_RGBA(115, 28, 28, 255), pal_RGBA(255, 115, 115, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy)));

        for (int sl = 0; sl < 3; ++sl)
        {
            int sxBtn = dx0 + static_cast<int>((24 + sl * 245) * sx), syBtn = dy0 + static_cast<int>(54 * sy);
            const AvatarWeaponItem* eq = usaGetEquippedAvatarSlotItem(sl);
            bool selSl = (equipAvatarTargetSlot == sl);
            std::string slTxt = "SLOT " + std::to_string(sl + 1) + ": " + (eq ? eq->displayName : "EMPTY");
            drawWzButton(sxBtn, syBtn, static_cast<int>(235 * sx), static_cast<int>(44 * sy), slTxt,
                         selSl ? pal_RGBA(46, 32, 78, 255) : pal_RGBA(20, 28, 42, 245),
                         selSl ? pal_RGBA(225, 165, 255, 255) : pal_RGBA(85, 125, 175, 240),
                         hitRect(mx, my, sxBtn, syBtn, static_cast<int>(235 * sx), static_cast<int>(44 * sy)));
        }
        drawWzButton(dx0 + static_cast<int>(765 * sx), dy0 + static_cast<int>(54 * sy), static_cast<int>(250 * sx), static_cast<int>(44 * sy),
                     "UNEQUIP SLOT " + std::to_string(equipAvatarTargetSlot + 1),
                     pal_RGBA(88, 28, 34, 245), pal_RGBA(255, 120, 120, 255),
                     hitRect(mx, my, dx0 + static_cast<int>(765 * sx), dy0 + static_cast<int>(54 * sy), static_cast<int>(250 * sx), static_cast<int>(44 * sy)));

        const char* kCats[6] = { "MACHINEGUNS", "CANNONS", "ROCKETS", "MISSILES", "ENERGY / LASER", "FLAMER / MORTAR" };
        const int catW = static_cast<int>(160 * sx), catH = static_cast<int>(34 * sy), catGap = static_cast<int>(6 * sx);
        for (int c = 0; c < 6; ++c)
        {
            int cxBtn = dx0 + static_cast<int>(24 * sx) + c * (catW + catGap);
            int cyBtn = dy0 + static_cast<int>(110 * sy);
            bool activeC = (equipAvatarCategory == c);
            drawWzButton(cxBtn, cyBtn, catW, catH, kCats[c],
                         activeC ? pal_RGBA(32, 82, 138, 255) : pal_RGBA(18, 26, 38, 245),
                         activeC ? pal_RGBA(130, 220, 255, 255) : pal_RGBA(65, 105, 150, 240),
                         hitRect(mx, my, cxBtn, cyBtn, catW, catH));
        }

        auto getRarityCol = [](AvatarWeaponRarity r) -> PIELIGHT {
            switch (r) {
                case AvatarWeaponRarity::UNCOMMON:  return pal_RGBA(85, 235, 125, 255);
                case AvatarWeaponRarity::RARE:      return pal_RGBA(80, 175, 255, 255);
                case AvatarWeaponRarity::EPIC:      return pal_RGBA(195, 105, 255, 255);
                case AvatarWeaponRarity::LEGENDARY: return pal_RGBA(255, 195, 55, 255);
                default:                            return pal_RGBA(210, 215, 225, 255);
            }
        };

        int shown = 0;
        for (const auto& it : camp.general.weaponInventory)
        {
            if (it.category != equipAvatarCategory) continue;
            int row = shown / 2, col = shown % 2;
            if (row >= 4) break;
            int cardW = static_cast<int>(488 * sx), cardH = static_cast<int>(76 * sy);
            int cardX = dx0 + static_cast<int>(24 * sx) + col * (cardW + static_cast<int>(16 * sx));
            int cardY = dy0 + static_cast<int>(156 * sy) + row * (cardH + static_cast<int>(8 * sy));
            PIELIGHT rCol = getRarityCol(it.rarity);
            bool isEq = (camp.general.equippedSlotUid[0] == it.uid || camp.general.equippedSlotUid[1] == it.uid || camp.general.equippedSlotUid[2] == it.uid);
            drawWzPlate(cardX, cardY, cardW, cardH, isEq ? pal_RGBA(28, 44, 68, 250) : pal_RGBA(16, 22, 34, 245), rCol, false);

            std::string hdr = std::string("[") + usaGetRarityName(it.rarity) + "] " + it.displayName + (isEq ? "  [EQUIPPED]" : "");
            iV_SetTextColour(rCol);
            iV_DrawText(hdr.c_str(), static_cast<float>(cardX + 12 * sx), static_cast<float>(cardY + 22 * sy), font_regular);

            std::string stats;
            if (it.bonusDamagePct > 0) stats += "+" + std::to_string(it.bonusDamagePct) + "% DMG  ";
            if (it.bonusRofPct > 0) stats += "+" + std::to_string(it.bonusRofPct) + "% ROF  ";
            if (it.bonusArmorPenPct > 0) stats += "+" + std::to_string(it.bonusArmorPenPct) + "% PEN  ";
            if (it.bonusRangePct > 0) stats += "+" + std::to_string(it.bonusRangePct) + "% RNG  ";
            if (it.bonusRotPct > 0) stats += "+" + std::to_string(it.bonusRotPct) + "% ROT";
            if (stats.empty()) stats = "BASE FACTORY SPEC";
            iV_SetTextColour(WZCOL_WHITE);
            iV_DrawText(stats.c_str(), static_cast<float>(cardX + 12 * sx), static_cast<float>(cardY + 44 * sy), font_regular);

            if (it.affix != AvatarWeaponAffix::NONE)
            {
                std::string affTxt = std::string("SPECIAL EFFECT: ") + usaGetAffixName(it.affix);
                iV_SetTextColour(pal_RGBA(255, 220, 110, 255));
                iV_DrawText(affTxt.c_str(), static_cast<float>(cardX + 12 * sx), static_cast<float>(cardY + 64 * sy), font_regular);
            }
            shown++;
        }
        if (shown == 0)
        {
            iV_SetTextColour(pal_RGBA(165, 185, 210, 240));
            iV_DrawText("NO WEAPONS IN THIS CATEGORY YET — COMPLETE TAC-OPS MISSIONS TO RECOVER LOOT.", static_cast<float>(dx0 + 28 * sx), static_cast<float>(dy0 + 190 * sy), font_regular);
        }
        drawWzButton(dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(54 * sy), static_cast<int>(190 * sx), static_cast<int>(38 * sy), "CLOSE ARMORY",
                     pal_RGBA(32, 62, 98, 255), pal_RGBA(120, 210, 255, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(54 * sy), static_cast<int>(190 * sx), static_cast<int>(38 * sy)));
    }
    if (avatarSkillTreeOpen)
    {
        pie_UniTransBoxFill(0, 0, sw, sh, pal_RGBA(4, 8, 14, 185));
        const int dw = static_cast<int>(860 * sx), dh = static_cast<int>(520 * sy);
        const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(115 * sy);
        drawWzPlate(dx0, dy0, dw, dh, pal_RGBA(12, 18, 28, 252), pal_RGBA(245, 195, 75, 255), true);
        iV_SetTextColour(pal_RGBA(255, 215, 110, 255));
        iV_DrawText(("COMMAND AVATAR SKILL TREE   |   AVAILABLE POWER: " + std::to_string(camp.power) + " PWR").c_str(), static_cast<float>(dx0 + 24 * sx), static_cast<float>(dy0 + 28 * sy), font_large);
        drawWzButton(dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy), "X",
                     pal_RGBA(115, 28, 28, 255), pal_RGBA(255, 115, 115, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy)));

        const int cardX = dx0 + static_cast<int>(24 * sx), cardW = dw - static_cast<int>(48 * sx), cardH = static_cast<int>(68 * sy);
        for (int g = 0; g < static_cast<int>(camp.general.upgrades.size()); ++g)
        {
            const auto& node = camp.general.upgrades[g];
            int cardY = dy0 + static_cast<int>((64 + g * 78) * sy);
            int cost = node.baseCost + node.level * 120;
            bool maxed = (node.level >= node.maxLevel);
            bool canBuy = (!maxed && camp.power >= cost);
            bool hov = hitRect(mx, my, cardX, cardY, cardW, cardH);
            drawWzPlate(cardX, cardY, cardW, cardH,
                maxed ? pal_RGBA(18, 56, 40, 245) : (canBuy ? pal_RGBA(22, 36, 56, 245) : pal_RGBA(18, 22, 30, 240)),
                maxed ? pal_RGBA(95, 235, 160, 255) : (hov && canBuy ? pal_RGBA(255, 215, 95, 255) : pal_RGBA(80, 120, 165, 235)), false);
            std::string title = "[TIER " + std::to_string(g + 1) + "]  " + node.label + "   —   LEVEL " + std::to_string(node.level) + " / " + std::to_string(node.maxLevel);
            iV_SetTextColour(maxed ? pal_RGBA(120, 250, 175, 255) : WZCOL_WHITE);
            iV_DrawText(title.c_str(), static_cast<float>(cardX + 16 * sx), static_cast<float>(cardY + 26 * sy), font_regular);
            std::string sub = maxed ? "STATUS: MAX RANK UNLOCKED" : ("CLICK TO UPGRADE: " + std::to_string(cost) + " PWR" + (canBuy ? "  [READY]" : "  [INSUFFICIENT POWER]"));
            iV_SetTextColour(maxed ? pal_RGBA(120, 250, 175, 255) : (canBuy ? pal_RGBA(255, 215, 95, 255) : pal_RGBA(165, 180, 200, 255)));
            iV_DrawText(sub.c_str(), static_cast<float>(cardX + 16 * sx), static_cast<float>(cardY + 50 * sy), font_regular);
        }
        drawWzButton(dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(56 * sy), static_cast<int>(190 * sx), static_cast<int>(40 * sy), "CLOSE SKILL TREE",
                     pal_RGBA(32, 62, 98, 255), pal_RGBA(120, 210, 255, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(56 * sy), static_cast<int>(190 * sx), static_cast<int>(40 * sy)));
    }
    if (equipAvatarOpen)
    {
        pie_UniTransBoxFill(0, 0, sw, sh, pal_RGBA(4, 8, 14, 195));
        const int dw = static_cast<int>(1040 * sx), dh = static_cast<int>(600 * sy);
        const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(85 * sy);
        drawWzPlate(dx0, dy0, dw, dh, pal_RGBA(12, 18, 28, 252), pal_RGBA(195, 125, 255, 255), true);
        iV_SetTextColour(pal_RGBA(215, 165, 255, 255));
        iV_DrawText("EQUIP COMMAND AVATAR  //  TAC-OPS 5-TIER WEAPON ARMORY", static_cast<float>(dx0 + 24 * sx), static_cast<float>(dy0 + 28 * sy), font_large);
        drawWzButton(dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy), "X",
                     pal_RGBA(115, 28, 28, 255), pal_RGBA(255, 115, 115, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy)));

        for (int sl = 0; sl < 3; ++sl)
        {
            int sxBtn = dx0 + static_cast<int>((24 + sl * 245) * sx), syBtn = dy0 + static_cast<int>(54 * sy);
            const AvatarWeaponItem* eq = usaGetEquippedAvatarSlotItem(sl);
            bool selSl = (equipAvatarTargetSlot == sl);
            std::string slTxt = "SLOT " + std::to_string(sl + 1) + ": " + (eq ? eq->displayName : "EMPTY");
            drawWzButton(sxBtn, syBtn, static_cast<int>(235 * sx), static_cast<int>(44 * sy), slTxt,
                         selSl ? pal_RGBA(46, 32, 78, 255) : pal_RGBA(20, 28, 42, 245),
                         selSl ? pal_RGBA(225, 165, 255, 255) : pal_RGBA(85, 125, 175, 240),
                         hitRect(mx, my, sxBtn, syBtn, static_cast<int>(235 * sx), static_cast<int>(44 * sy)));
        }
        drawWzButton(dx0 + static_cast<int>(765 * sx), dy0 + static_cast<int>(54 * sy), static_cast<int>(250 * sx), static_cast<int>(44 * sy),
                     "UNEQUIP SLOT " + std::to_string(equipAvatarTargetSlot + 1),
                     pal_RGBA(88, 28, 34, 245), pal_RGBA(255, 120, 120, 255),
                     hitRect(mx, my, dx0 + static_cast<int>(765 * sx), dy0 + static_cast<int>(54 * sy), static_cast<int>(250 * sx), static_cast<int>(44 * sy)));

        const char* kCats[6] = { "MACHINEGUNS", "CANNONS", "ROCKETS", "MISSILES", "ENERGY / LASER", "FLAMER / MORTAR" };
        const int catW = static_cast<int>(160 * sx), catH = static_cast<int>(34 * sy), catGap = static_cast<int>(6 * sx);
        for (int c = 0; c < 6; ++c)
        {
            int cxBtn = dx0 + static_cast<int>(24 * sx) + c * (catW + catGap);
            int cyBtn = dy0 + static_cast<int>(110 * sy);
            bool activeC = (equipAvatarCategory == c);
            drawWzButton(cxBtn, cyBtn, catW, catH, kCats[c],
                         activeC ? pal_RGBA(32, 82, 138, 255) : pal_RGBA(18, 26, 38, 245),
                         activeC ? pal_RGBA(130, 220, 255, 255) : pal_RGBA(65, 105, 150, 240),
                         hitRect(mx, my, cxBtn, cyBtn, catW, catH));
        }

        auto getRarityCol = [](AvatarWeaponRarity r) -> PIELIGHT {
            switch (r) {
                case AvatarWeaponRarity::UNCOMMON:  return pal_RGBA(85, 235, 125, 255);
                case AvatarWeaponRarity::RARE:      return pal_RGBA(80, 175, 255, 255);
                case AvatarWeaponRarity::EPIC:      return pal_RGBA(195, 105, 255, 255);
                case AvatarWeaponRarity::LEGENDARY: return pal_RGBA(255, 195, 55, 255);
                default:                            return pal_RGBA(210, 215, 225, 255);
            }
        };

        int shown = 0;
        for (const auto& it : camp.general.weaponInventory)
        {
            if (it.category != equipAvatarCategory) continue;
            int row = shown / 2, col = shown % 2;
            if (row >= 4) break;
            int cardW = static_cast<int>(488 * sx), cardH = static_cast<int>(76 * sy);
            int cardX = dx0 + static_cast<int>(24 * sx) + col * (cardW + static_cast<int>(16 * sx));
            int cardY = dy0 + static_cast<int>(156 * sy) + row * (cardH + static_cast<int>(8 * sy));
            PIELIGHT rCol = getRarityCol(it.rarity);
            bool isEq = (camp.general.equippedSlotUid[0] == it.uid || camp.general.equippedSlotUid[1] == it.uid || camp.general.equippedSlotUid[2] == it.uid);
            drawWzPlate(cardX, cardY, cardW, cardH, isEq ? pal_RGBA(28, 44, 68, 250) : pal_RGBA(16, 22, 34, 245), rCol, false);

            std::string hdr = std::string("[") + usaGetRarityName(it.rarity) + "] " + it.displayName + (isEq ? "  [EQUIPPED]" : "");
            iV_SetTextColour(rCol);
            iV_DrawText(hdr.c_str(), static_cast<float>(cardX + 12 * sx), static_cast<float>(cardY + 22 * sy), font_regular);

            std::string stats;
            if (it.bonusDamagePct > 0) stats += "+" + std::to_string(it.bonusDamagePct) + "% DMG  ";
            if (it.bonusRofPct > 0) stats += "+" + std::to_string(it.bonusRofPct) + "% ROF  ";
            if (it.bonusArmorPenPct > 0) stats += "+" + std::to_string(it.bonusArmorPenPct) + "% PEN  ";
            if (it.bonusRangePct > 0) stats += "+" + std::to_string(it.bonusRangePct) + "% RNG  ";
            if (it.bonusRotPct > 0) stats += "+" + std::to_string(it.bonusRotPct) + "% ROT";
            if (stats.empty()) stats = "BASE FACTORY SPEC";
            iV_SetTextColour(WZCOL_WHITE);
            iV_DrawText(stats.c_str(), static_cast<float>(cardX + 12 * sx), static_cast<float>(cardY + 44 * sy), font_regular);

            if (it.affix != AvatarWeaponAffix::NONE)
            {
                std::string affTxt = std::string("SPECIAL EFFECT: ") + usaGetAffixName(it.affix);
                iV_SetTextColour(pal_RGBA(255, 220, 110, 255));
                iV_DrawText(affTxt.c_str(), static_cast<float>(cardX + 12 * sx), static_cast<float>(cardY + 64 * sy), font_regular);
            }
            shown++;
        }
        if (shown == 0)
        {
            iV_SetTextColour(pal_RGBA(165, 185, 210, 240));
            iV_DrawText("NO WEAPONS IN THIS CATEGORY YET — COMPLETE TAC-OPS MISSIONS TO RECOVER LOOT.", static_cast<float>(dx0 + 28 * sx), static_cast<float>(dy0 + 190 * sy), font_regular);
        }
        drawWzButton(dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(54 * sy), static_cast<int>(190 * sx), static_cast<int>(38 * sy), "CLOSE ARMORY",
                     pal_RGBA(32, 62, 98, 255), pal_RGBA(120, 210, 255, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(54 * sy), static_cast<int>(190 * sx), static_cast<int>(38 * sy)));
    }
    if (gUsaShowTacOpsCompletionScreen)
    {
        pie_UniTransBoxFill(0, 0, sw, sh, pal_RGBA(4, 8, 14, 210));
        const int dw = static_cast<int>(1060 * sx), dh = static_cast<int>(610 * sy);
        const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(80 * sy);
        drawWzPlate(dx0, dy0, dw, dh, pal_RGBA(12, 18, 28, 254), pal_RGBA(255, 195, 65, 255), true);
        std::string hdrTitle = camp.lastBattleTitle.empty() ? (camp.lastBattleWon ? "OPERATION SUCCEEDED  //  DEBRIEFING & RECOVERED CACHE" : "OPERATION FAILED  //  MISSION DEBRIEFING") : camp.lastBattleTitle;
        std::string hdrSub = camp.lastBattleSubtitle.empty()
            ? ("+" + std::to_string(camp.lastOpPowerGained) + " PWR  |  +" + std::to_string(camp.lastOpTechScrapGained) + " TECH SCRAP (TOTAL: " + std::to_string(camp.techScrap) + ")")
            : camp.lastBattleSubtitle;
        iV_SetTextColour(camp.lastBattleWon ? pal_RGBA(255, 215, 95, 255) : pal_RGBA(255, 95, 95, 255));
        iV_DrawText(hdrTitle.c_str(), static_cast<float>(dx0 + 24 * sx), static_cast<float>(dy0 + 30 * sy), font_large);
        iV_SetTextColour(camp.lastBattleWon ? pal_RGBA(125, 245, 175, 255) : pal_RGBA(255, 175, 130, 255));
        iV_DrawText(hdrSub.c_str(), static_cast<float>(dx0 + 24 * sx), static_cast<float>(dy0 + 56 * sy), font_regular);

        const auto& drops = usaGetTacOpsSessionDrops();
        if (drops.empty())
        {
            iV_SetTextColour(pal_RGBA(190, 205, 225, 255));
            iV_DrawText(camp.lastBattleWon
                ? "TERRITORY COMMAND REPORT: Strategic sector control updated and salvage transferred to HQ."
                : "COMMAND DEBRIEF: Forces withdrew or were lost in action. No salvage or weapon cache recovered.",
                static_cast<float>(dx0 + 28 * sx), static_cast<float>(dy0 + 130 * sy), font_regular);
        }
        float spinYaw = static_cast<float>(SDL_GetTicks() % 8000u) / 8000.0f * 6.2831853f;
        auto getRCol = [](AvatarWeaponRarity r) -> PIELIGHT {
            switch (r) {
                case AvatarWeaponRarity::UNCOMMON:  return pal_RGBA(85, 235, 125, 255);
                case AvatarWeaponRarity::RARE:      return pal_RGBA(80, 175, 255, 255);
                case AvatarWeaponRarity::EPIC:      return pal_RGBA(195, 105, 255, 255);
                case AvatarWeaponRarity::LEGENDARY: return pal_RGBA(255, 195, 55, 255);
                default:                            return pal_RGBA(210, 215, 225, 255);
            }
        };

        int maxCards = std::min<int>(5, static_cast<int>(drops.size()));
        int cardW = static_cast<int>(194 * sx), cardH = static_cast<int>(430 * sy);
        for (int i = 0; i < maxCards; ++i)
        {
            const auto& it = drops[drops.size() - 1 - i];
            int cx = dx0 + static_cast<int>(24 * sx) + i * (cardW + static_cast<int>(14 * sx));
            int cy = dy0 + static_cast<int>(76 * sy);
            PIELIGHT rc = getRCol(it.rarity);
            drawWzPlate(cx, cy, cardW, cardH, pal_RGBA(16, 24, 38, 250), rc, false);

            // Render rotating 3D weapon model inside top viewport of card
            int pvCx = cx + cardW / 2, pvCy = cy + static_cast<int>(130 * sy);
            pie_UniTransBoxFill(cx + 8, cy + 8, cx + cardW - 8, cy + static_cast<int>(235 * sy), pal_RGBA(8, 12, 20, 255));
            iV_Box(cx + 8, cy + 8, cx + cardW - 8, cy + static_cast<int>(235 * sy), rc);
            extern void usaDrawRotatingWeapon3D(const std::string& weaponId, int cx, int cy, float yawRad, int teamCol); usaDrawRotatingWeapon3D(it.weaponId, pvCx, pvCy, spinYaw, camp.playerColorIndex); 

            iV_SetTextColour(rc);
            iV_DrawText(usaGetRarityName(it.rarity), static_cast<float>(cx + 14 * sx), static_cast<float>(cy + 260 * sy), font_regular);
            iV_SetTextColour(WZCOL_WHITE);
            iV_DrawText(it.displayName.c_str(), static_cast<float>(cx + 14 * sx), static_cast<float>(cy + 284 * sy), font_regular);

            int lineY = 312;
            auto drawStat = [&](const std::string& s) { iV_SetTextColour(pal_RGBA(145, 235, 185, 255)); iV_DrawText(s.c_str(), static_cast<float>(cx + 14 * sx), static_cast<float>(cy + lineY * sy), font_regular); lineY += 22; };
            if (it.bonusDamagePct > 0) drawStat("+" + std::to_string(it.bonusDamagePct) + "% DAMAGE");
            if (it.bonusRofPct > 0) drawStat("+" + std::to_string(it.bonusRofPct) + "% RATE OF FIRE");
            if (it.bonusArmorPenPct > 0) drawStat("+" + std::to_string(it.bonusArmorPenPct) + "% ARMOR PEN");
            if (it.bonusRangePct > 0) drawStat("+" + std::to_string(it.bonusRangePct) + "% RANGE");
            if (it.bonusRotPct > 0) drawStat("+" + std::to_string(it.bonusRotPct) + "% TURRET ROT");
            if (it.affix != AvatarWeaponAffix::NONE) {
                iV_SetTextColour(pal_RGBA(255, 215, 95, 255));
                iV_DrawText((std::string("AFFIX: ") + usaGetAffixName(it.affix)).c_str(), static_cast<float>(cx + 14 * sx), static_cast<float>(cy + 414 * sy), font_regular);
            }
        }
        drawWzButton(dx0 + dw - static_cast<int>(250 * sx), dy0 + dh - static_cast<int>(56 * sy), static_cast<int>(230 * sx), static_cast<int>(40 * sy), "CLAIM & RETURN TO MAP",
                     pal_RGBA(28, 92, 58, 255), pal_RGBA(110, 245, 175, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(250 * sx), dy0 + dh - static_cast<int>(56 * sy), static_cast<int>(230 * sx), static_cast<int>(40 * sy)));
    }
    if (equipAvatarOpen)
    {
        pie_UniTransBoxFill(0, 0, sw, sh, pal_RGBA(4, 8, 14, 195));
        const int dw = static_cast<int>(1040 * sx), dh = static_cast<int>(600 * sy);
        const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(85 * sy);
        drawWzPlate(dx0, dy0, dw, dh, pal_RGBA(12, 18, 28, 252), pal_RGBA(195, 125, 255, 255), true);
        iV_SetTextColour(pal_RGBA(215, 165, 255, 255));
        iV_DrawText("EQUIP COMMAND AVATAR  //  TAC-OPS 5-TIER WEAPON ARMORY", static_cast<float>(dx0 + 24 * sx), static_cast<float>(dy0 + 28 * sy), font_large);
        drawWzButton(dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy), "X",
                     pal_RGBA(115, 28, 28, 255), pal_RGBA(255, 115, 115, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy)));

        for (int sl = 0; sl < 3; ++sl)
        {
            int sxBtn = dx0 + static_cast<int>((24 + sl * 245) * sx), syBtn = dy0 + static_cast<int>(54 * sy);
            const AvatarWeaponItem* eq = usaGetEquippedAvatarSlotItem(sl);
            bool selSl = (equipAvatarTargetSlot == sl);
            std::string slTxt = "SLOT " + std::to_string(sl + 1) + ": " + (eq ? eq->displayName : "EMPTY");
            drawWzButton(sxBtn, syBtn, static_cast<int>(235 * sx), static_cast<int>(44 * sy), slTxt,
                         selSl ? pal_RGBA(46, 32, 78, 255) : pal_RGBA(20, 28, 42, 245),
                         selSl ? pal_RGBA(225, 165, 255, 255) : pal_RGBA(85, 125, 175, 240),
                         hitRect(mx, my, sxBtn, syBtn, static_cast<int>(235 * sx), static_cast<int>(44 * sy)));
        }
        drawWzButton(dx0 + static_cast<int>(765 * sx), dy0 + static_cast<int>(54 * sy), static_cast<int>(250 * sx), static_cast<int>(44 * sy),
                     "UNEQUIP SLOT " + std::to_string(equipAvatarTargetSlot + 1),
                     pal_RGBA(88, 28, 34, 245), pal_RGBA(255, 120, 120, 255),
                     hitRect(mx, my, dx0 + static_cast<int>(765 * sx), dy0 + static_cast<int>(54 * sy), static_cast<int>(250 * sx), static_cast<int>(44 * sy)));

        const char* kCats[6] = { "MACHINEGUNS", "CANNONS", "ROCKETS", "MISSILES", "ENERGY / LASER", "FLAMER / MORTAR" };
        const int catW = static_cast<int>(160 * sx), catH = static_cast<int>(34 * sy), catGap = static_cast<int>(6 * sx);
        for (int c = 0; c < 6; ++c)
        {
            int cxBtn = dx0 + static_cast<int>(24 * sx) + c * (catW + catGap);
            int cyBtn = dy0 + static_cast<int>(110 * sy);
            bool activeC = (equipAvatarCategory == c);
            drawWzButton(cxBtn, cyBtn, catW, catH, kCats[c],
                         activeC ? pal_RGBA(32, 82, 138, 255) : pal_RGBA(18, 26, 38, 245),
                         activeC ? pal_RGBA(130, 220, 255, 255) : pal_RGBA(65, 105, 150, 240),
                         hitRect(mx, my, cxBtn, cyBtn, catW, catH));
        }

        auto getRarityCol = [](AvatarWeaponRarity r) -> PIELIGHT {
            switch (r) {
                case AvatarWeaponRarity::UNCOMMON:  return pal_RGBA(85, 235, 125, 255);
                case AvatarWeaponRarity::RARE:      return pal_RGBA(80, 175, 255, 255);
                case AvatarWeaponRarity::EPIC:      return pal_RGBA(195, 105, 255, 255);
                case AvatarWeaponRarity::LEGENDARY: return pal_RGBA(255, 195, 55, 255);
                default:                            return pal_RGBA(210, 215, 225, 255);
            }
        };

        int shown = 0;
        for (const auto& it : camp.general.weaponInventory)
        {
            if (it.category != equipAvatarCategory) continue;
            int row = shown / 2, col = shown % 2;
            if (row >= 4) break;
            int cardW = static_cast<int>(488 * sx), cardH = static_cast<int>(76 * sy);
            int cardX = dx0 + static_cast<int>(24 * sx) + col * (cardW + static_cast<int>(16 * sx));
            int cardY = dy0 + static_cast<int>(156 * sy) + row * (cardH + static_cast<int>(8 * sy));
            PIELIGHT rCol = getRarityCol(it.rarity);
            bool isEq = (camp.general.equippedSlotUid[0] == it.uid || camp.general.equippedSlotUid[1] == it.uid || camp.general.equippedSlotUid[2] == it.uid);
            drawWzPlate(cardX, cardY, cardW, cardH, isEq ? pal_RGBA(28, 44, 68, 250) : pal_RGBA(16, 22, 34, 245), rCol, false);

            std::string hdr = std::string("[") + usaGetRarityName(it.rarity) + "] " + it.displayName + (isEq ? "  [EQUIPPED]" : "");
            iV_SetTextColour(rCol);
            iV_DrawText(hdr.c_str(), static_cast<float>(cardX + 12 * sx), static_cast<float>(cardY + 22 * sy), font_regular);

            std::string stats;
            if (it.bonusDamagePct > 0) stats += "+" + std::to_string(it.bonusDamagePct) + "% DMG  ";
            if (it.bonusRofPct > 0) stats += "+" + std::to_string(it.bonusRofPct) + "% ROF  ";
            if (it.bonusArmorPenPct > 0) stats += "+" + std::to_string(it.bonusArmorPenPct) + "% PEN  ";
            if (it.bonusRangePct > 0) stats += "+" + std::to_string(it.bonusRangePct) + "% RNG  ";
            if (it.bonusRotPct > 0) stats += "+" + std::to_string(it.bonusRotPct) + "% ROT";
            if (stats.empty()) stats = "BASE FACTORY SPEC";
            iV_SetTextColour(WZCOL_WHITE);
            iV_DrawText(stats.c_str(), static_cast<float>(cardX + 12 * sx), static_cast<float>(cardY + 44 * sy), font_regular);

            if (it.affix != AvatarWeaponAffix::NONE)
            {
                std::string affTxt = std::string("SPECIAL EFFECT: ") + usaGetAffixName(it.affix);
                iV_SetTextColour(pal_RGBA(255, 220, 110, 255));
                iV_DrawText(affTxt.c_str(), static_cast<float>(cardX + 12 * sx), static_cast<float>(cardY + 64 * sy), font_regular);
            }
            shown++;
        }
        if (shown == 0)
        {
            iV_SetTextColour(pal_RGBA(165, 185, 210, 240));
            iV_DrawText("NO WEAPONS IN THIS CATEGORY YET — COMPLETE TAC-OPS MISSIONS TO RECOVER LOOT.", static_cast<float>(dx0 + 28 * sx), static_cast<float>(dy0 + 190 * sy), font_regular);
        }
        drawWzButton(dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(54 * sy), static_cast<int>(190 * sx), static_cast<int>(38 * sy), "CLOSE ARMORY",
                     pal_RGBA(32, 62, 98, 255), pal_RGBA(120, 210, 255, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(54 * sy), static_cast<int>(190 * sx), static_cast<int>(38 * sy)));
    }
    if (avatarSkillTreeOpen)
    {
        pie_UniTransBoxFill(0, 0, sw, sh, pal_RGBA(4, 8, 14, 185));
        const int dw = static_cast<int>(860 * sx), dh = static_cast<int>(520 * sy);
        const int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(115 * sy);
        drawWzPlate(dx0, dy0, dw, dh, pal_RGBA(12, 18, 28, 252), pal_RGBA(245, 195, 75, 255), true);
        iV_SetTextColour(pal_RGBA(255, 215, 110, 255));
        iV_DrawText(("COMMAND AVATAR SKILL TREE   |   AVAILABLE POWER: " + std::to_string(camp.power) + " PWR").c_str(), static_cast<float>(dx0 + 24 * sx), static_cast<float>(dy0 + 28 * sy), font_large);
        drawWzButton(dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy), "X",
                     pal_RGBA(115, 28, 28, 255), pal_RGBA(255, 115, 115, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(44 * sx), dy0 + 6, static_cast<int>(38 * sx), static_cast<int>(34 * sy)));

        const int cardX = dx0 + static_cast<int>(24 * sx), cardW = dw - static_cast<int>(48 * sx), cardH = static_cast<int>(68 * sy);
        for (int g = 0; g < static_cast<int>(camp.general.upgrades.size()); ++g)
        {
            const auto& node = camp.general.upgrades[g];
            int cardY = dy0 + static_cast<int>((64 + g * 78) * sy);
            int cost = node.baseCost + node.level * 120;
            bool maxed = (node.level >= node.maxLevel);
            bool canBuy = (!maxed && camp.power >= cost);
            bool hov = hitRect(mx, my, cardX, cardY, cardW, cardH);
            drawWzPlate(cardX, cardY, cardW, cardH,
                maxed ? pal_RGBA(18, 56, 40, 245) : (canBuy ? pal_RGBA(22, 36, 56, 245) : pal_RGBA(18, 22, 30, 240)),
                maxed ? pal_RGBA(95, 235, 160, 255) : (hov && canBuy ? pal_RGBA(255, 215, 95, 255) : pal_RGBA(80, 120, 165, 235)), false);
            std::string title = "[TIER " + std::to_string(g + 1) + "]  " + node.label + "   —   LEVEL " + std::to_string(node.level) + " / " + std::to_string(node.maxLevel);
            iV_SetTextColour(maxed ? pal_RGBA(120, 250, 175, 255) : WZCOL_WHITE);
            iV_DrawText(title.c_str(), static_cast<float>(cardX + 16 * sx), static_cast<float>(cardY + 26 * sy), font_regular);
            std::string sub = maxed ? "STATUS: MAX RANK UNLOCKED" : ("CLICK TO UPGRADE: " + std::to_string(cost) + " PWR" + (canBuy ? "  [READY]" : "  [INSUFFICIENT POWER]"));
            iV_SetTextColour(maxed ? pal_RGBA(120, 250, 175, 255) : (canBuy ? pal_RGBA(255, 215, 95, 255) : pal_RGBA(165, 180, 200, 255)));
            iV_DrawText(sub.c_str(), static_cast<float>(cardX + 16 * sx), static_cast<float>(cardY + 50 * sy), font_regular);
        }
        drawWzButton(dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(56 * sy), static_cast<int>(190 * sx), static_cast<int>(40 * sy), "CLOSE SKILL TREE",
                     pal_RGBA(32, 62, 98, 255), pal_RGBA(120, 210, 255, 255), hitRect(mx, my, dx0 + dw - static_cast<int>(210 * sx), dy0 + dh - static_cast<int>(56 * sy), static_cast<int>(190 * sx), static_cast<int>(40 * sy)));
    }
    if (systemMenuOpen)
    {
        pie_UniTransBoxFill(0, 0, sw, sh, pal_RGBA(4, 8, 14, 185));
        const int mw = static_cast<int>(380 * sx), mh = static_cast<int>(375 * sy);
        const int mx0 = (sw - mw) / 2, my0 = static_cast<int>(165 * sy);
        const int mbw = mw - static_cast<int>(40 * sx), mbx = mx0 + static_cast<int>(20 * sx), mbh = static_cast<int>(40 * sy);

        drawWzPlate(mx0, my0, mw, mh, pal_RGBA(14, 22, 34, 255), pal_RGBA(110, 195, 255, 255), true);
        { iV_SetTextColour(WZCOL_WHITE); iV_DrawText("WARZONE 2020 // SYSTEM COMMAND MENU", static_cast<float>(mbx), static_cast<float>(my0 + 30), font_regular); }

        drawWzButton(mbx, static_cast<int>(220 * sy), mbw, mbh, "SAVE CAMPAIGN", pal_RGBA(26, 68, 122, 255), pal_RGBA(115, 185, 255, 255), hitRect(mx, my, mbx, static_cast<int>(220 * sy), mbw, mbh));
        drawWzButton(mbx, static_cast<int>(270 * sy), mbw, mbh, "LOAD CAMPAIGN", pal_RGBA(26, 68, 122, 255), pal_RGBA(115, 185, 255, 255), hitRect(mx, my, mbx, static_cast<int>(270 * sy), mbw, mbh));
        drawWzButton(mbx, static_cast<int>(320 * sy), mbw, mbh, "AUDIO & GFX OPTIONS", pal_RGBA(32, 54, 82, 255), pal_RGBA(135, 215, 255, 255), hitRect(mx, my, mbx, static_cast<int>(320 * sy), mbw, mbh));
        drawWzButton(mbx, static_cast<int>(370 * sy), mbw, mbh, "NEW CAMPAIGN", pal_RGBA(115, 42, 36, 255), pal_RGBA(245, 120, 110, 255), hitRect(mx, my, mbx, static_cast<int>(370 * sy), mbw, mbh));
        drawWzButton(mbx, static_cast<int>(420 * sy), mbw, mbh, "QUIT TO MAIN MENU", pal_RGBA(115, 36, 32, 255), pal_RGBA(245, 115, 105, 255), hitRect(mx, my, mbx, static_cast<int>(420 * sy), mbw, mbh));
        drawWzButton(mbx, static_cast<int>(480 * sy), mbw, mbh, "RESUME COMMAND", pal_RGBA(24, 88, 58, 255), pal_RGBA(95, 225, 155, 255), hitRect(mx, my, mbx, static_cast<int>(480 * sy), mbw, mbh));
    }
}








