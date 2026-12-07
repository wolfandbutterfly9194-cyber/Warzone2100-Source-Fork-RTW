#include <physfs.h>
#include "display.h"
#include "display3d.h"
#include "usa_unit_editor.h"
#include "usa_battle_setup.h"
#include "usa_scav_gen.h"
#include "usa_map_gen.h"
#include "usa_campaign_state.h"
#include "lib/framework/frame.h"
#include "droid.h"
#include "display.h"
#include "display3d.h"
#include "feature.h"
#include "objmem.h"
#include "order.h"
#include "structure.h"
#include "research.h"
#include "template.h"
#include "component.h"
#include "map.h"
#include "multiplay.h"
#include "power.h"
#include "hci.h"
#include "fpath.h"
#include <algorithm>
#include <cmath>
#include <vector>

int usaBeachheadLzX = 24;
int usaBeachheadLzY = 24;

namespace
{
    STRUCTURE_STATS* findStructStats(const std::string& id)
    {
        for (UDWORD i = 0; i < numStructureStats; ++i)
        {
            if (asStructureStats[i].id.toUtf8() == id) return &asStructureStats[i];
        }
        return nullptr;
    }

    STRUCTURE* spawnExactStruct(const std::string& id, int tileX, int tileY, UDWORD player, uint16_t dir = 0)
    {
        STRUCTURE_STATS* psStats = findStructStats(id);
        if (psStats == nullptr || tileX < 5 || tileX >= mapWidth - 5 || tileY < 5 || tileY >= mapHeight - 5) return nullptr;
        int offX = (psStats->baseWidth % 2 == 0) ? 0 : (TILE_UNITS / 2);
        int offY = (psStats->baseBreadth % 2 == 0) ? 0 : (TILE_UNITS / 2);
        int wx = world_coord(tileX) + offX;
        int wy = world_coord(tileY) + offY;
        if (TileHasStructure(mapTile(tileX, tileY)) || (!bUsaTacOpsMode && !validLocation(psStats, Vector2i(wx, wy), dir, player, false))) return nullptr;
        STRUCTURE* built = buildStructureDir(psStats, static_cast<UDWORD>(wx), static_cast<UDWORD>(wy), dir, player, false);
        if (built != nullptr) { built->rot.direction = dir; built->status = SS_BUILT; built->body = built->structureBody(); }
        return built;
    }

    bool isFlatCompoundSite(int cx, int cy, int halfSpan)
    {
        if (cx - halfSpan < 6 || cx + halfSpan >= mapWidth - 6 || cy - halfSpan < 6 || cy + halfSpan >= mapHeight - 6) return false;
        int minH = 999999, maxH = -999999;
        for (int dx = -halfSpan; dx <= halfSpan; ++dx)
        {
            for (int dy = -halfSpan; dy <= halfSpan; ++dy)
            {
                MAPTILE* t = mapTile(cx + dx, cy + dy);
                if (!t || t->psObject != nullptr) return false;
                auto tt = terrainType(t);
                if (tt == TER_WATER || tt == TER_CLIFFFACE) return false;
                int h = map_TileHeight(cx + dx, cy + dy);
                minH = std::min(minH, h); maxH = std::max(maxH, h);
            }
        }
        return (maxH - minH) <= 14;
    }
    STRUCTURE* spawnNativeStruct(const std::string& id, int tileX, int tileY, UDWORD player)
    {
        STRUCTURE_STATS* psStats = findStructStats(id);
        if (psStats == nullptr) return nullptr;
        for (int r = 0; r <= 10; ++r)
        {
            for (int dx = -r; dx <= r; ++dx)
            {
                for (int dy = -r; dy <= r; ++dy)
                {
                    int tx = std::max(4, std::min(mapWidth - 5, tileX + dx));
                    int ty = std::max(4, std::min(mapHeight - 5, tileY + dy));
                    int wx = world_coord(tx) + TILE_UNITS / 2;
                    int wy = world_coord(ty) + TILE_UNITS / 2;
                    if (!TileHasStructure(mapTile(tx, ty)) && !TileHasFeature(mapTile(tx, ty)) && !(player == 0 && id.find("BaBa") != std::string::npos) && validLocation(psStats, Vector2i(wx, wy), 0, player, false))
                    {
                        STRUCTURE* built = buildStructureDir(psStats, static_cast<UDWORD>(wx), static_cast<UDWORD>(wy), 0, player, false);
                        if (built != nullptr) { built->status = SS_BUILT; built->body = built->structureBody(); }
                        return built;
                    }
                }
            }
        }
        return nullptr;
    }

    DROID_TEMPLATE* getOrRegisterTemplate(const std::string& name, const std::string& bodyId, const std::string& propId, const std::string& weaponId, const std::string& weapon2Id, bool isCommander, UDWORD player)
    {
        int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(bodyId));
        if (bIdx < 0) bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("Body1REC"));
        int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(propId));
        if (pIdx < 0) pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("wheeled01"));
        if (bIdx < 0 || pIdx < 0) return nullptr;
        auto tmpl = std::make_unique<DROID_TEMPLATE>();
        tmpl->name = WzString::fromUtf8(name);
        tmpl->id = WzString::fromUtf8(name);
        for (int i = 0; i < DROID_MAXCOMP; ++i) tmpl->asParts[i] = 0;
        tmpl->asParts[COMP_BODY] = bIdx;
        tmpl->asParts[COMP_PROPULSION] = pIdx;
        int w1Idx = weaponId.empty() ? -1 : getCompFromID(COMP_WEAPON, WzString::fromUtf8(weaponId));
        int w2Idx = weapon2Id.empty() ? -1 : getCompFromID(COMP_WEAPON, WzString::fromUtf8(weapon2Id));
        int cIdx = (w1Idx < 0 && !weaponId.empty()) ? getCompFromID(COMP_CONSTRUCT, WzString::fromUtf8(weaponId)) : -1;
        if (isCommander)
        {
            int brainIdx = getCompFromID(COMP_BRAIN, WzString::fromUtf8("CommandBrain01"));
            if (brainIdx >= 0) tmpl->asParts[COMP_BRAIN] = brainIdx;
        }
        if (w1Idx >= 0)
        {
            tmpl->numWeaps = (w2Idx >= 0) ? 2 : 1;
            *(tmpl->asWeaps) = w1Idx;
            if (w2Idx >= 0) *(tmpl->asWeaps + 1) = w2Idx;
        }
        else if (cIdx >= 0) { tmpl->asParts[COMP_CONSTRUCT] = cIdx; }
        else { tmpl->numWeaps = 0; }
        tmpl->droidType = isCommander ? DROID_COMMAND : (cIdx >= 0 ? DROID_CONSTRUCT : (bodyId.find("Transport") != std::string::npos ? DROID_SUPERTRANSPORTER : droidTemplateType(tmpl.get())));
        return addTemplate(player, std::move(tmpl));
    }

    DROID* spawnNativeDroid(const std::string& name, const std::string& bodyId, const std::string& propId, const std::string& weaponId, int tileX, int tileY, UDWORD player, const std::string& weapon2Id = "", bool isCommander = false)
    {
        DROID_TEMPLATE* psTmpl = getOrRegisterTemplate(name, bodyId, propId, weaponId, weapon2Id, isCommander, player);
        if (psTmpl == nullptr) return nullptr;
        int tx = std::max(4, std::min(mapWidth - 5, tileX));
        int ty = std::max(4, std::min(mapHeight - 5, tileY));
        int wx = world_coord(tx) + TILE_UNITS / 2;
        int wy = world_coord(ty) + TILE_UNITS / 2;
        DROID* psDroid = reallyBuildDroid(psTmpl, Position(wx, wy, map_Height(wx, wy)), player, false);
        if (psDroid != nullptr)
        {
            if (psTmpl->droidType == DROID_CONSTRUCT) psDroid->droidType = DROID_CONSTRUCT;
            psDroid->baseSpeed = static_cast<UDWORD>(psDroid->baseSpeed * 1.10);
            psDroid->body = static_cast<UDWORD>(psDroid->body * 1.10);
            psDroid->originalBody = static_cast<UDWORD>(psDroid->originalBody * 1.10);
            addDroid(psDroid, apsDroidLists);
        }
        return psDroid;
    }

    void grantNativeResearch(const std::string& researchId, UDWORD player)
    {
        for (size_t i = 0; i < asResearch.size(); ++i)
        {
            if (asResearch[i].id.toUtf8() == researchId) { researchResult(i, player, false, nullptr, false); return; }
        }
    }
}
void usaApplyNativeBattleSetup()
{
    if (bUsaSimulatorMode || PHYSFS_exists("tests/usa_sim.flag"))
    {
        std::vector<STRUCTURE*> rmS; for (int p = 0; p < 2; ++p) for (STRUCTURE* s : apsStructLists.at(p)) if (s && !s->died) rmS.push_back(s); for (STRUCTURE* s : rmS) removeStruct(s, true);
        int lzX = mapWidth / 2, lzY = std::min(mapHeight - 10, (mapHeight * 2) / 3); if (!apsDroidLists.at(0).empty() && apsDroidLists.at(0).front()) { lzX = map_coord(apsDroidLists.at(0).front()->pos.x); lzY = map_coord(apsDroidLists.at(0).front()->pos.y); } std::vector<DROID*> rmD; for (int p = 0; p < MAX_PLAYERS; ++p) for (DROID* d : apsDroidLists.at(p)) if (d && !d->died) rmD.push_back(d); for (DROID* d : rmD) vanishDroid(d);
        setPower(0, 50000);
        
        for (int r = 0; r < 12; ++r) { if (!fpathBlockingTile(lzX, lzY + r, PROPULSION_TYPE_TRACKED) && !TileHasStructure(mapTile(lzX, lzY + r))) { lzY += r; break; } if (!fpathBlockingTile(lzX, lzY - r, PROPULSION_TYPE_TRACKED) && !TileHasStructure(mapTile(lzX, lzY - r))) { lzY -= r; break; } }
        usaBeachheadLzX = lzX; usaBeachheadLzY = lzY;
        SuperHeavyBlueprint avSimStorage;
        const SuperHeavyBlueprint* bp = usaFindSuperHeavyByName(usaSimulatorClassName);
        extern bool bUsaSimulatorWasCommandAvatar; if ((bUsaSimulatorWasCommandAvatar || usaSimulatorClassName == "Command Avatar") && usaLoadCommandAvatarBlueprint(avSimStorage)) {
            bp = &avSimStorage;
        }
        if (!bp && !usaGetSuperHeavyBlueprints().empty()) bp = &usaGetSuperHeavyBlueprints().front();
        if (bp)
        {
            int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(bp->bodyId));
            if (bIdx < 0) {
                for (int bi = 0; bi < static_cast<int>(asBodyStats.size()); ++bi) {
                    if (asBodyStats[bi].id == WzString::fromUtf8(bp->bodyId)) { bIdx = bi; break; }
                }
            }
            if (bIdx < 0 && bp->bodyId.rfind("BodyUltra6", 0) == 0) {
                int u6 = getCompFromID(COMP_BODY, WzString::fromUtf8("BodyUltra6"));
                if (u6 >= 0) {
                    const char* uPie = (bp->bodyId == "BodyUltra6Trk") ? "drhbod_ultra6_trk.pie" : ((bp->bodyId == "BodyUltra6Htr") ? "drhbod_ultra6_htr.pie" : ((bp->bodyId == "BodyUltra6Hov") ? "drhbod_ultra6_hov.pie" : "drhbod_ultra6.pie"));
                    extern iIMDBaseShape* modelGet(const WzString& filename);
                    BODY_STATS cp = asBodyStats[u6];
                    cp.id = WzString::fromUtf8(bp->bodyId);
                    cp.ref = STAT_BODY + asBodyStats.size();
                    if (iIMDBaseShape* dSh = modelGet(WzString::fromUtf8(uPie))) cp.pIMD = dSh;
                    asBodyStats.push_back(std::move(cp));
                    bIdx = static_cast<int>(asBodyStats.size()) - 1;
                }
            }
            if (bIdx >= 0 && bp->bodyId.rfind("BodyUltra6", 0) == 0) {
                const char* uPie = (bp->bodyId == "BodyUltra6Trk") ? "drhbod_ultra6_trk.pie" : ((bp->bodyId == "BodyUltra6Htr") ? "drhbod_ultra6_htr.pie" : ((bp->bodyId == "BodyUltra6Hov") ? "drhbod_ultra6_hov.pie" : "drhbod_ultra6.pie"));
                extern iIMDBaseShape* modelGet(const WzString& filename);
                if (iIMDBaseShape* dSh = modelGet(WzString::fromUtf8(uPie))) asBodyStats[bIdx].pIMD = dSh;
            }
            int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(bp->propId));
            if (bIdx >= 0 && pIdx >= 0)
            {
                auto tmpl = std::make_unique<DROID_TEMPLATE>();
                tmpl->name = WzString::fromUtf8(bp->name);
                tmpl->id = WzString::fromUtf8("SimActive_" + std::to_string(gameTime));
                for (int k = 0; k < DROID_MAXCOMP; ++k) tmpl->asParts[k] = 0;
                tmpl->asParts[COMP_BODY] = bIdx; tmpl->asParts[COMP_PROPULSION] = pIdx;
                int wc = 0; for (int t = 0; t < std::min<int>(MAX_WEAPONS, bp->numTurrets); ++t) { int wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(bp->turrets[t].weaponId)); if (wi >= 0) { *(tmpl->asWeaps + wc) = wi; wc++; } }
                tmpl->numWeaps = wc; tmpl->droidType = DROID_WEAPON;
                DROID_TEMPLATE* pt = addTemplate(0, std::move(tmpl));
                if (pt) { DROID* sh = reallyBuildDroid(pt, Position(world_coord(lzX) + TILE_UNITS / 2, world_coord(lzY) + TILE_UNITS / 2, 0), 0, false); if (sh) { addDroid(sh, apsDroidLists); sh->selected = true; } }
            }
        }
        return;
    }
    UsaCampaignState& camp = getUsaCampaignState();
    if (bUsaTacOpsMode)
    {
        // Wipe all default skirmish/tech bases & units so only our corridor Scavenger bases exist
        for (int p = 0; p < MAX_PLAYERS; ++p) {
            std::vector<STRUCTURE*> rmS(apsStructLists.at(p).begin(), apsStructLists.at(p).end());
            for (STRUCTURE* s : rmS) if (s && !s->died) removeStruct(s, true);
            std::vector<DROID*> rmD(apsDroidLists.at(p).begin(), apsDroidLists.at(p).end());
            for (DROID* d : rmD) if (d && !d->died) vanishDroid(d);
        }

        // Player Command Avatar starts at South end of the corridor
        int lzX = mapWidth / 2;
        int lzY = std::max(20, mapHeight - 16);
        for (int r = 0; r < 14; ++r) {
            for (int dx = -8; dx <= 8; dx += 2) {
                int tx = std::max(8, std::min(mapWidth - 9, lzX + dx));
                int ty = std::max(14, std::min(mapHeight - 10, lzY - r));
                if (!fpathBlockingTile(tx, ty, PROPULSION_TYPE_WHEELED) && !TileHasStructure(mapTile(tx, ty))) { lzX = tx; lzY = ty; r = 99; break; }
            }
        }
        usaBeachheadLzX = lzX; usaBeachheadLzY = lzY;
        playerPos.p.x = world_coord(lzX); playerPos.p.z = world_coord(lzY);
        setPlayerColour(0, camp.playerColorIndex);
        setPlayerColour(1, 7);
        setPower(0, 2500);
        setPower(1, 30000); if (apStructTypeLists[1] != nullptr && numStructureStats > 0) std::memset(apStructTypeLists[1], AVAILABLE, numStructureStats);

        // Spawn Player Command Avatar with equipped ARPG weapons
        auto tmpl = std::make_unique<DROID_TEMPLATE>();
        tmpl->name = WzString::fromUtf8("Command Avatar");
        tmpl->id = WzString::fromUtf8("TacOpsAvatar_" + std::to_string(gameTime));
        for (int k = 0; k < DROID_MAXCOMP; ++k) tmpl->asParts[k] = 0;
        int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(camp.general.bodyId.empty() ? "Body14SUP" : camp.general.bodyId));
        int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(camp.general.propId.empty() ? "wheeled01" : camp.general.propId));
        tmpl->asParts[COMP_BODY] = std::max(0, bIdx);
        tmpl->asParts[COMP_PROPULSION] = std::max(0, pIdx);
        SuperHeavyBlueprint avBp;
        bool hasGarageBp = usaLoadCommandAvatarBlueprint(avBp);
        if (hasGarageBp && !avBp.bodyId.empty()) {
            int gb = getCompFromID(COMP_BODY, WzString::fromUtf8(avBp.bodyId));
        if (gb < 0) {
            for (int bi = 0; bi < static_cast<int>(asBodyStats.size()); ++bi) {
                if (asBodyStats[bi].id == WzString::fromUtf8(avBp.bodyId)) { gb = bi; break; }
            }
        }
        if (gb < 0 && avBp.bodyId.rfind("BodyUltra6", 0) == 0) {
            int u6 = getCompFromID(COMP_BODY, WzString::fromUtf8("BodyUltra6"));
            if (u6 >= 0) {
                const char* uPie = (avBp.bodyId == "BodyUltra6Trk") ? "drhbod_ultra6_trk.pie" : ((avBp.bodyId == "BodyUltra6Htr") ? "drhbod_ultra6_htr.pie" : ((avBp.bodyId == "BodyUltra6Hov") ? "drhbod_ultra6_hov.pie" : "drhbod_ultra6.pie"));
                extern iIMDBaseShape* modelGet(const WzString& filename);
                BODY_STATS cp = asBodyStats[u6];
                cp.id = WzString::fromUtf8(avBp.bodyId);
                cp.ref = STAT_BODY + asBodyStats.size();
                if (iIMDBaseShape* dSh = modelGet(WzString::fromUtf8(uPie))) cp.pIMD = dSh;
                asBodyStats.push_back(std::move(cp));
                gb = static_cast<int>(asBodyStats.size()) - 1;
            }
        }
            if (gb >= 0) tmpl->asParts[COMP_BODY] = gb;
        }
        if (hasGarageBp && !avBp.propId.empty()) {
            int gp = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(avBp.propId));
            if (gp >= 0) tmpl->asParts[COMP_PROPULSION] = gp;
        }
        int wc = 0;
        int capSlots = usaGetAvatarTurretCapacity();
        int numSlots = std::min<int>(MAX_WEAPONS, std::max(capSlots, hasGarageBp ? avBp.numTurrets : 6));
        for (int sl = 0; sl < numSlots; ++sl) {
            std::string wId = (hasGarageBp && sl < 12) ? avBp.turrets[sl].weaponId : "";
            if (sl == 0 && !camp.general.equippedMainGunId.empty()) {
                wId = camp.general.equippedMainGunId;
            }
            if (const AvatarWeaponItem* eq = usaGetEquippedAvatarSlotItem(sl)) {
                if (!eq->weaponId.empty()) wId = eq->weaponId;
            }
            if (!wId.empty()) {
                int wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(wId));
                if (wi >= 0 && wc < MAX_WEAPONS) { *(tmpl->asWeaps + wc) = wi; wc++; }
            }
        }
        if (wc == 0) {
            const char* defW[2] = { camp.general.weapon1Id.empty() ? "MG3Mk1" : camp.general.weapon1Id.c_str(), camp.general.weapon2Id.empty() ? "MG3Mk1" : camp.general.weapon2Id.c_str() };
            for (int d = 0; d < 2; ++d) { int wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(defW[d])); if (wi >= 0 && wc < MAX_WEAPONS) { *(tmpl->asWeaps + wc) = wi; wc++; } }
        }
        tmpl->numWeaps = std::max(1, wc);
        tmpl->droidType = DROID_WEAPON;
        if (DROID_TEMPLATE* pt = addTemplate(0, std::move(tmpl))) {
            if (DROID* sh = reallyBuildDroid(pt, Position(world_coord(lzX) + TILE_UNITS / 2, world_coord(lzY) + TILE_UNITS / 2, 0), 0, false)) {
                addDroid(sh, apsDroidLists); sh->selected = true;
            }
        }

        // Use ScavGen templates & authentic Scavenger walls at 3 sequential corridor checkpoints
        std::vector<std::pair<int, int>> corridorValleys = {
            { mapWidth / 2 - 4, (mapHeight * 70) / 100 },
            { mapWidth / 2 + 4, (mapHeight * 44) / 100 },
            { mapWidth / 2,     std::max(22, (mapHeight * 18) / 100) }
        };
        ScavGen::generateAll(lzX, lzY, corridorValleys);
        for (const auto& cv : corridorValleys) {
            bool hasPrinter = false;
            for (STRUCTURE* s : apsStructLists.at(1)) {
                if (s && !s->died && s->pStructureType && s->pStructureType->id == "ScavMatterPrinter" && std::hypot(map_coord(s->pos.x) - cv.first, map_coord(s->pos.y) - cv.second) < 18.0) { hasPrinter = true; break; }
            }
            if (!hasPrinter) { spawnNativeStruct("ScavMatterPrinter", cv.first, cv.second, 1); }
        }
        return;
    }
    if (camp.activeTargetIndex < 0 || camp.activeTargetIndex >= static_cast<int>(camp.states.size())) return;
    Territory& target = camp.states[camp.activeTargetIndex];
    setPower(0, camp.power);
    int lzX = 16, lzY = 16;
    for (STRUCTURE* psS : apsStructLists.at(0))
    {
        if (psS && !psS->died) { lzX = map_coord(psS->pos.x); lzY = map_coord(psS->pos.y); break; }
    }
    usaBeachheadLzX = lzX;
    usaBeachheadLzY = lzY;

    if (!camp.activeSessionIsBaseMode)
    {
        int mapScavP = scavengerPlayer();
        if (mapScavP >= 0 && mapScavP < MAX_PLAYERS && mapScavP != 1)
        {
            std::vector<DROID*> strayD(apsDroidLists.at(mapScavP).begin(), apsDroidLists.at(mapScavP).end());
            for (DROID* d : strayD) { if (d && !d->died) vanishDroid(d); }
            std::vector<STRUCTURE*> strayS(apsStructLists.at(mapScavP).begin(), apsStructLists.at(mapScavP).end());
            for (STRUCTURE* s : strayS) { if (s && !s->died) removeStruct(s, true); }
        }
        bool isScav = isUsaScavFaction(target.owner);
        int enemyCol = (target.owner == UsaFaction::NEW_PARADIGM) ? 1 : 7;
        setPlayerColour(0, camp.playerColorIndex);
        setPlayerColour(1, enemyCol);
        setPower(1, isScav ? 15000 : 6000); auto unlockP1 = [](COMPONENT_TYPE t, size_t n) { if (apCompLists[1][t] != nullptr && n > 0) std::memset(apCompLists[1][t], AVAILABLE, n); }; unlockP1(COMP_BODY, asBodyStats.size()); unlockP1(COMP_PROPULSION, asPropulsionStats.size()); unlockP1(COMP_WEAPON, asWeaponStats.size()); unlockP1(COMP_SENSOR, asSensorStats.size()); unlockP1(COMP_ECM, asECMStats.size()); unlockP1(COMP_CONSTRUCT, asConstructStats.size()); unlockP1(COMP_REPAIRUNIT, asRepairStats.size()); unlockP1(COMP_BRAIN, asBrainStats.size());

        std::vector<std::pair<int, int>> valleyBases;
        for (int p = 1; p < MAX_PLAYERS; ++p)
        {
            if (p == scavengerPlayer()) continue;
            for (STRUCTURE* ps : apsStructLists.at(p))
            {
                if (ps && !ps->died && (ps->pStructureType->type == REF_HQ || ps->pStructureType->type == REF_FACTORY || ps->pStructureType->type == REF_POWER_GEN))
                {
                    int bx = map_coord(ps->pos.x), by = map_coord(ps->pos.y);
                    if (std::hypot(bx - lzX, by - lzY) >= 22.0) { valleyBases.push_back({ bx, by }); break; }
                }
            }
            if (p > 1)
            {
                std::vector<STRUCTURE*> extraS(apsStructLists.at(p).begin(), apsStructLists.at(p).end());
                for (STRUCTURE* s : extraS) { if (s && !s->died) removeStruct(s, true); }
                std::vector<DROID*> extraD(apsDroidLists.at(p).begin(), apsDroidLists.at(p).end());
                for (DROID* d : extraD) { if (d && !d->died) vanishDroid(d); }
            }
        }
        int origP1X = valleyBases.empty() ? std::max(16, std::min(mapWidth - 16, mapWidth - lzX)) : valleyBases.front().first;
        int origP1Y = valleyBases.empty() ? std::max(16, std::min(mapHeight - 16, mapHeight - lzY)) : valleyBases.front().second;
        std::vector<STRUCTURE*> oldS(apsStructLists.at(1).begin(), apsStructLists.at(1).end());
        std::vector<DROID*> oldD(apsDroidLists.at(1).begin(), apsDroidLists.at(1).end());

        bool isWzEditorMap = (strncmp(game.map, "USA_", 4) == 0 || strcmp(game.map, "2p-TMarz") == 0);
        if (isWzEditorMap)
        {
            // Scan all 4 map edges for the largest, flattest, uncontested open beachhead
            int bestLzX = mapWidth / 2;
            int bestLzY = std::max(14, mapHeight - 18);
            int bestScore = -999999;

            for (int y = 14; y <= mapHeight - 15; y += 3)
            {
                for (int x = 14; x <= mapWidth - 15; x += 3)
                {
                    bool nearEdge = (x <= 26 || x >= mapWidth - 27 || y <= 26 || y >= mapHeight - 27);
                    if (!nearEdge) continue;

                    MAPTILE* ct = mapTile(x, y);
                    if (!ct || terrainType(ct) == TER_CLIFFFACE || terrainType(ct) == TER_WATER) continue;

                    int flatCount = 0;
                    int minH = 999999, maxH = -999999;
                    for (int dy = -10; dy <= 10; dy += 2)
                    {
                        for (int dx = -10; dx <= 10; dx += 2)
                        {
                            int tx = x + dx, ty = y + dy;
                            if (tx < 6 || ty < 6 || tx >= mapWidth - 6 || ty >= mapHeight - 6) continue;
                            MAPTILE* t = mapTile(tx, ty);
                            if (!t || terrainType(t) == TER_CLIFFFACE || terrainType(t) == TER_WATER) continue;
                            ++flatCount;
                            if (std::abs(dx) <= 4 && std::abs(dy) <= 4)
                            {
                                int h = map_TileHeight(tx, ty);
                                minH = std::min(minH, h);
                                maxH = std::max(maxH, h);
                            }
                        }
                    }
                    int reliefPenalty = (minH <= maxH) ? (maxH - minH) : 100;
                    int score = flatCount * 10 - reliefPenalty * 2;
                    if (score > bestScore)
                    {
                        bestScore = score;
                        bestLzX = x;
                        bestLzY = y;
                    }
                }
            }

            lzX = bestLzX;
            lzY = bestLzY;
            usaBeachheadLzX = lzX;
            usaBeachheadLzY = lzY;

            // Spawn 3 visible starter OilResource geysers on natural flat ground near the player's edge LZ
            FEATURE_STATS* oilStats = nullptr;
            for (size_t fi = 0; fi < asFeatureStats.size(); ++fi)
            {
                if (asFeatureStats[fi].subType == FEAT_OIL_RESOURCE) { oilStats = &asFeatureStats[fi]; break; }
            }
            if (oilStats != nullptr)
            {
                int placedOils = 0;
                for (int r = 6; r <= 22 && placedOils < 3; r += 2)
                {
                    for (int dy = -r; dy <= r && placedOils < 3; dy += 3)
                    {
                        for (int dx = -r; dx <= r && placedOils < 3; dx += 3)
                        {
                            if (std::abs(dx) < r - 1 && std::abs(dy) < r - 1) continue;
                            int ox = lzX + dx, oy = lzY + dy;
                            if (!isFlatCompoundSite(ox, oy, 1)) continue;
                            int wx = world_coord(ox) + TILE_UNITS / 2;
                            int wy = world_coord(oy) + TILE_UNITS / 2;
                            if (!TileHasFeature(mapTile(ox, oy)) && !TileHasStructure(mapTile(ox, oy)))
                            {
                                FEATURE* oil = buildFeature(oilStats, wx, wy, false);
                                if (oil != nullptr)
                                {
                                    oil->pos.z = map_Height(wx, wy);
                                    ++placedOils;
                                }
                            }
                        }
                    }
                }
            }            for (STRUCTURE* psS : apsStructLists.at(0)) { if (psS && !psS->died) { psS->pos.x = world_coord(lzX) + TILE_UNITS / 2; psS->pos.y = world_coord(lzY) + TILE_UNITS / 2; psS->pos.z = map_Height(psS->pos.x, psS->pos.y); } }
            for (DROID* psD : apsDroidLists.at(0)) { if (psD && !psD->died) { psD->pos.x = world_coord(lzX) + TILE_UNITS / 2; psD->pos.y = world_coord(lzY) + TILE_UNITS / 2; psD->pos.z = map_Height(psD->pos.x, psD->pos.y); } }

            Position lzPos(world_coord(lzX) + TILE_UNITS / 2, world_coord(lzY) + TILE_UNITS / 2, 0);
            std::vector<std::pair<int, int>> validBases;
            for (const auto& vb : valleyBases)
            {
                int bx = vb.first, by = vb.second;
                bool ok = isFlatCompoundSite(bx, by, 3) && fpathCheck(lzPos, Position(world_coord(bx) + TILE_UNITS / 2, world_coord(by) + TILE_UNITS / 2, 0), PROPULSION_TYPE_WHEELED);
                if (!ok)
                {
                    for (int r = 1; r <= 20 && !ok; ++r)
                    {
                        for (int dy = -r; dy <= r && !ok; ++dy)
                        {
                            for (int dx = -r; dx <= r && !ok; ++dx)
                            {
                                int tx = bx + dx, ty = by + dy;
                                if (isFlatCompoundSite(tx, ty, 3) && fpathCheck(lzPos, Position(world_coord(tx) + TILE_UNITS / 2, world_coord(ty) + TILE_UNITS / 2, 0), PROPULSION_TYPE_WHEELED))
                                {
                                    bx = tx; by = ty; ok = true;
                                }
                            }
                        }
                    }
                }
                if (ok && std::hypot(bx - lzX, by - lzY) >= 42.0)
                {
                    validBases.push_back({ bx, by });
                }
            }
            if (!validBases.empty())
            {
                valleyBases = std::move(validBases);
                origP1X = valleyBases.front().first;
                origP1Y = valleyBases.front().second;
            }
        }
        else
        {
            FactionGenType mapGenFaction = isScav ? FactionGenType::SCAVGEN : FactionGenType::TECHGEN;
            if (usaApplyTerritoryMapToLiveWorld(target.code, lzX, lzY, valleyBases, mapGenFaction))
            {
                usaBeachheadLzX = lzX; usaBeachheadLzY = lzY; sstrcpy(game.map, target.wzMap.c_str());
                for (STRUCTURE* psS : apsStructLists.at(0)) { if (psS && !psS->died) { psS->pos.x = world_coord(lzX) + TILE_UNITS / 2; psS->pos.y = world_coord(lzY) + TILE_UNITS / 2; psS->pos.z = map_Height(psS->pos.x, psS->pos.y); } }
                for (DROID* psD : apsDroidLists.at(0)) { if (psD && !psD->died) { psD->pos.x = world_coord(lzX) + TILE_UNITS / 2; psD->pos.y = world_coord(lzY) + TILE_UNITS / 2; psD->pos.z = map_Height(psD->pos.x, psD->pos.y); } }
            }
        }
        if (isScav)
        {
            STRUCTURE* sentinel = spawnNativeStruct("A0BaBaBunker", 4, 4, 1);
            for (STRUCTURE* s : oldS) { if (s && !s->died) removeStruct(s, true); }
            for (DROID* d : oldD) { if (d && !d->died) vanishDroid(d); }
            ScavGen::generateAll(lzX, lzY, valleyBases);
            if (sentinel && !sentinel->died) removeStruct(sentinel, true);

            // Remove any scavenger structure spawned on cliffs or water (do not use premature fpathCheck before navmesh init)
            std::vector<STRUCTURE*> badScavS;
            for (STRUCTURE* s : apsStructLists.at(1))
            {
                if (!s || s->died) continue;
                int sx = map_coord(s->pos.x), sy = map_coord(s->pos.y);
                MAPTILE* mt = (sx >= 2 && sy >= 2 && sx < mapWidth - 2 && sy < mapHeight - 2) ? mapTile(sx, sy) : nullptr;
                if (!mt || terrainType(mt) == TER_CLIFFFACE || terrainType(mt) == TER_WATER)
                {
                    badScavS.push_back(s);
                }
            }
            for (STRUCTURE* s : badScavS) removeStruct(s, true);
            if (apsStructLists.at(1).empty() && apsDroidLists.at(1).empty())
            {
                int fx = origP1X, fy = origP1Y;
                if (!isFlatCompoundSite(fx, fy, 2))
                {
                    for (int r = 2; r < std::max(mapWidth, mapHeight) / 2; r += 2)
                    {
                        bool found = false;
                        for (int dy = -r; dy <= r && !found; dy += 2)
                        {
                            for (int dx = -r; dx <= r && !found; dx += 2)
                            {
                                int tx = mapWidth / 2 + dx, ty = mapHeight / 2 + dy;
                                if (std::hypot(tx - lzX, ty - lzY) >= 24.0 && isFlatCompoundSite(tx, ty, 2))
                                {
                                    fx = tx; fy = ty; found = true;
                                }
                            }
                        }
                        if (found) break;
                    }
                }
                spawnNativeStruct("ScavMatterPrinter", fx, fy, 1);
                spawnNativeStruct("A0BaBaBunker", std::min(mapWidth - 6, fx + 3), fy, 1);
            }

            std::vector<FEATURE*> badFeats;
            for (FEATURE* f : apsFeatureList.at(0))
            {
                if (!f || f->died || !f->psStats || f->psStats->subType != FEAT_OIL_RESOURCE) continue;
                int fx = map_coord(f->pos.x), fy = map_coord(f->pos.y);
                MAPTILE* mt = (fx >= 2 && fy >= 2 && fx < mapWidth - 2 && fy < mapHeight - 2) ? mapTile(fx, fy) : nullptr;
                if (!mt || terrainType(mt) == TER_CLIFFFACE)
                {
                    badFeats.push_back(f);
                }
            }
            for (FEATURE* f : badFeats) removeFeature(f);
        }
        else
        {
            spawnNativeStruct("A0PowerGenerator", origP1X - 4, origP1Y - 2, 1);
            spawnNativeStruct("A0PowerGenerator", origP1X - 4, origP1Y + 2, 1);
            spawnNativeStruct("A0LightFactory", origP1X + 3, origP1Y - 2, 1);
            spawnNativeStruct("A0LightFactory", origP1X + 3, origP1Y + 2, 1);
            spawnNativeStruct("A0ResearchFacility", origP1X, origP1Y - 4, 1);
        }
    }
    else
    {
        setPlayerColour(0, camp.playerColorIndex);
        for (int p = 1; p < MAX_PLAYERS; ++p)
        {
            std::vector<STRUCTURE*> remS(apsStructLists.at(p).begin(), apsStructLists.at(p).end());
            for (STRUCTURE* s : remS) { if (s && !s->died) removeStruct(s, true); }
            std::vector<DROID*> remD(apsDroidLists.at(p).begin(), apsDroidLists.at(p).end());
            for (DROID* d : remD) { if (d && !d->died) vanishDroid(d); }
        }
    }

    if (camp.activeSessionIsBaseMode || target.code == "MB")
    {
        std::vector<FEATURE*> remF;
        for (FEATURE* f : apsFeatureList.at(0))
        {
            int fx = f ? map_coord(f->pos.x) : 0, fy = f ? map_coord(f->pos.y) : 0; bool badOil = (f && f->psStats && f->psStats->subType == FEAT_OIL_RESOURCE && (fx < 4 || fy < 4 || fx >= mapWidth - 4 || fy >= mapHeight - 4 || terrainType(mapTile(fx, fy)) == TER_WATER)); if (f && !f->died && f->psStats && (f->psStats->subType == FEAT_GEN_ARTE || f->psStats->subType == FEAT_OIL_DRUM || badOil))
            {
                remF.push_back(f);
            }
        }
        for (FEATURE* f : remF) removeFeature(f);
    }

    // 1. Wipe any map-default structures & components for Player 0 so ONLY exact vanilla campaign start + requested additions exist
    if (apStructTypeLists[0] != nullptr && numStructureStats > 0)
    {
        std::memset(apStructTypeLists[0], UNAVAILABLE, numStructureStats);
    }
    auto clearCompList = [](COMPONENT_TYPE t, size_t n) {
        if (apCompLists[0][t] != nullptr && n > 0)
            std::memset(apCompLists[0][t], UNAVAILABLE, n);
    };
    clearCompList(COMP_BODY, asBodyStats.size());
    clearCompList(COMP_PROPULSION, asPropulsionStats.size());
    clearCompList(COMP_WEAPON, asWeaponStats.size());
    clearCompList(COMP_SENSOR, asSensorStats.size());
    clearCompList(COMP_ECM, asECMStats.size());
    clearCompList(COMP_CONSTRUCT, asConstructStats.size());
    clearCompList(COMP_REPAIRUNIT, asRepairStats.size());
    clearCompList(COMP_BRAIN, asBrainStats.size());

    // 2. Grant Vanilla Campaign Alpha 1 starting tech (HMG instead of base MG, keeping Twin MG separate) + Light Cannon, Mini-Rocket Pod & requested defenses
    static const char* starterTech[] = {
        "R-Wpn-MG3Mk1",
        "R-Vehicle-Body01",
        "R-Sys-Spade1Mk1",
        "R-Vehicle-Prop-Wheels",
        "R-Wpn-Cannon1Mk1",
        "R-Wpn-Rocket05-MiniPod",
        "R-Defense-HardcreteWall",
        "R-Defense-Pillbox01",
        "R-Defense-WallTower01",
        "R-Defense-WallTower02"
    };
    for (const char* rid : starterTech)
    {
        grantNativeResearch(rid, 0);
    }
    if (apCompLists[0][COMP_WEAPON] != nullptr)
    {
        int baseMgIdx = getCompFromID(COMP_WEAPON, WzString::fromUtf8("MG1Mk1"));
        if (baseMgIdx >= 0) apCompLists[0][COMP_WEAPON][baseMgIdx] = UNAVAILABLE;
        int twinMgIdx = getCompFromID(COMP_WEAPON, WzString::fromUtf8("MG2Mk1"));
        if (twinMgIdx >= 0) apCompLists[0][COMP_WEAPON][twinMgIdx] = AVAILABLE;
    }

    // 3. Re-enforce exact structure availability & build limits (removing any extra structures unlocked by research prerequisites)
    if (apStructTypeLists[0] != nullptr && numStructureStats > 0)
    {
        std::memset(apStructTypeLists[0], UNAVAILABLE, numStructureStats);
    }
    static const char* starterStructs[] = {
        "A0CommandCentre",
        "A0PowerGenerator",
        "A0ResourceExtractor",
        "A0LightFactory",
        "A0ResearchFacility",
        "GuardTower1",
        "A0HardcreteMk1Wall",
        "A0HardcreteMk1CWall",
        "PillBox1",
        "WallTower01",
        "WallTower02"
    };
    for (const char* sid : starterStructs)
    {
        for (UDWORD i = 0; i < numStructureStats; ++i)
        {
            if (asStructureStats[i].id.toUtf8() == sid)
            {
                apStructTypeLists[0][i] = AVAILABLE;
                asStructureStats[i].upgrade[0].limit = std::max<uint8_t>(10, asStructureStats[i].upgrade[0].limit);
                break;
            }
        }
    }
    for (const auto& t : camp.techs) { if (t.unlocked) grantNativeResearch(t.wzResearchId, 0); }

    if (camp.activeSessionIsBaseMode && target.code != "MB")
    {
        std::vector<STRUCTURE*> p0S(apsStructLists.at(0).begin(), apsStructLists.at(0).end());
        for (STRUCTURE* s : p0S) { if (s && !s->died) removeStruct(s, true); }
        std::vector<DROID*> p0D(apsDroidLists.at(0).begin(), apsDroidLists.at(0).end());
        for (DROID* d : p0D) { if (d && !d->died) vanishDroid(d); }
    }
    if (!target.savedEntities.empty())
    {
        bool hasSavedP0 = false, hasSavedP1 = false;
        for (const auto& ent : target.savedEntities) { if (ent.owner == 0) hasSavedP0 = true; else if (ent.owner == 1) hasSavedP1 = true; }
        if (hasSavedP0)
        {
            std::vector<STRUCTURE*> p0S(apsStructLists.at(0).begin(), apsStructLists.at(0).end());
            for (STRUCTURE* s : p0S) { if (s && !s->died) removeStruct(s, true); }
            std::vector<DROID*> p0D(apsDroidLists.at(0).begin(), apsDroidLists.at(0).end());
            for (DROID* d : p0D) { if (d && !d->died) vanishDroid(d); }
        }
        if (hasSavedP1 && !camp.activeSessionIsBaseMode)
        {
            std::vector<STRUCTURE*> p1S(apsStructLists.at(1).begin(), apsStructLists.at(1).end());
            for (STRUCTURE* s : p1S) { if (s && !s->died) removeStruct(s, true); }
            std::vector<DROID*> p1D(apsDroidLists.at(1).begin(), apsDroidLists.at(1).end());
            for (DROID* d : p1D) { if (d && !d->died) vanishDroid(d); }
        }
        for (const auto& ent : target.savedEntities)
        {
            int ow = (camp.activeSessionIsBaseMode) ? 0 : ent.owner;
            if (ow != 0 && ow != 1) continue;
            int tx = std::max(6, std::min(mapWidth - 7, ent.x));
            int ty = std::max(6, std::min(mapHeight - 7, ent.y));
            if (ent.kind == "STRUCT") spawnNativeStruct(ent.id, tx, ty, ow);
            else if (ent.kind == "DROID") spawnNativeDroid(ent.name, ent.body, ent.prop, ent.weapon, tx, ty, ow);
        }
    }
    else if (camp.activeSessionIsBaseMode && target.code != "MB")
    {
        std::vector<STRUCTURE*> p0S(apsStructLists.at(0).begin(), apsStructLists.at(0).end());
        for (STRUCTURE* s : p0S) { if (s && !s->died) removeStruct(s, true); }
        std::vector<DROID*> p0D(apsDroidLists.at(0).begin(), apsDroidLists.at(0).end());
        for (DROID* d : p0D) { if (d && !d->died) vanishDroid(d); }
        spawnNativeDroid("Combat Engineer", "Body1REC", "wheeled01", "Spade1Mk1", lzX, lzY + 2, 0);
        spawnNativeDroid("Combat Engineer", "Body1REC", "wheeled01", "Spade1Mk1", lzX + 2, lzY + 2, 0);
    }
    bool isMbFirstDrop = (target.code == "MB" && target.savedEntities.empty()); if ((!camp.activeSessionIsBaseMode && !camp.activeSessionIsDefense) || isMbFirstDrop)
    {
        std::vector<STRUCTURE*> p0S(apsStructLists.at(0).begin(), apsStructLists.at(0).end());
        for (STRUCTURE* s : p0S) { if (s && !s->died) removeStruct(s, true); }
        std::vector<DROID*> p0D(apsDroidLists.at(0).begin(), apsDroidLists.at(0).end());
        for (DROID* d : p0D) { if (d && !d->died) vanishDroid(d); }
        std::string trBody = "TransportBody";
        for (size_t bi = 0; bi < asBodyStats.size(); ++bi) { if (asBodyStats[bi].id.toUtf8().find("Transport") != std::string::npos) { trBody = asBodyStats[bi].id.toUtf8(); break; } }
        int edgeX = usaBeachheadLzX, edgeY = 6;
        double bestEdgeDist = 999999.0;
        for (int bx = 6; bx < mapWidth - 6; ++bx)
        {
            for (int side = 0; side < 2; ++side) { int by = (side == 0) ? 6 : (mapHeight - 7); if (!fpathBlockingTile(bx, by, PROPULSION_TYPE_WHEELED)) { double d = std::hypot(bx - usaBeachheadLzX, by - usaBeachheadLzY); if (d >= 10.0 && d <= 24.0 && d < bestEdgeDist) { bestEdgeDist = d; edgeX = bx; edgeY = by; } } }
        }
        for (int by = 6; by < mapHeight - 6; ++by)
        {
            for (int side = 0; side < 2; ++side) { int bx = (side == 0) ? 6 : (mapWidth - 7); if (!fpathBlockingTile(bx, by, PROPULSION_TYPE_WHEELED)) { double d = std::hypot(bx - usaBeachheadLzX, by - usaBeachheadLzY); if (d >= 10.0 && d <= 24.0 && d < bestEdgeDist) { bestEdgeDist = d; edgeX = bx; edgeY = by; } } }
        }
        DROID* ship = spawnNativeDroid("Invasion Dropship", trBody, "V-Tol", "", edgeX, edgeY, 0);
        if (ship != nullptr)
        {
            ship->pos.z = map_Height(ship->pos.x, ship->pos.y) + 450;
            ship->sMove.Status = MOVEINACTIVE;
        }
    }
}

void usaExportSessionResults(bool playerWon)
{
    UsaCampaignState& camp = getUsaCampaignState();
    if (bUsaTacOpsMode)
    {
        for (int p = 0; p < MAX_PLAYERS; ++p) {
            std::vector<STRUCTURE*> rmS(apsStructLists.at(p).begin(), apsStructLists.at(p).end());
            for (STRUCTURE* s : rmS) if (s && !s->died) removeStruct(s, true);
            std::vector<DROID*> rmD(apsDroidLists.at(p).begin(), apsDroidLists.at(p).end());
            for (DROID* d : rmD) if (d && !d->died) vanishDroid(d);
        }
        int lzX = mapWidth / 2, lzY = std::max(14, mapHeight - 18);
        std::vector<std::pair<int, int>> enemyBases;
        FactionGenType genType = FactionGenType::SCAVGEN;
        std::string tCode = (camp.activeTargetIndex >= 0 && camp.activeTargetIndex < static_cast<int>(camp.states.size())) ? camp.states[camp.activeTargetIndex].code : "CA";
        usaApplyTerritoryMapToLiveWorld(tCode, lzX, lzY, enemyBases, genType);
        for (int r = 0; r < 12; ++r) {
            if (!fpathBlockingTile(lzX, lzY + r, PROPULSION_TYPE_WHEELED) && !TileHasStructure(mapTile(lzX, lzY + r))) { lzY += r; break; }
            if (!fpathBlockingTile(lzX, lzY - r, PROPULSION_TYPE_WHEELED) && !TileHasStructure(mapTile(lzX, lzY - r))) { lzY -= r; break; }
        }
        usaBeachheadLzX = lzX; usaBeachheadLzY = lzY;
        setPlayerColour(0, camp.playerColorIndex);
        setPlayerColour(1, 7);
        setPower(0, 2500);
        setPower(1, 25000);

        // Spawn Player Command Avatar with equipped ARPG weapons
        auto tmpl = std::make_unique<DROID_TEMPLATE>();
        tmpl->name = WzString::fromUtf8("Command Avatar");
        tmpl->id = WzString::fromUtf8("TacOpsAvatar_" + std::to_string(gameTime));
        for (int k = 0; k < DROID_MAXCOMP; ++k) tmpl->asParts[k] = 0;
        int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(camp.general.bodyId.empty() ? "Body14SUP" : camp.general.bodyId));
        int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(camp.general.propId.empty() ? "wheeled01" : camp.general.propId));
        tmpl->asParts[COMP_BODY] = std::max(0, bIdx);
        tmpl->asParts[COMP_PROPULSION] = std::max(0, pIdx);
        SuperHeavyBlueprint avBp;
        bool hasGarageBp = usaLoadCommandAvatarBlueprint(avBp);
        if (hasGarageBp && !avBp.bodyId.empty()) {
            int gb = getCompFromID(COMP_BODY, WzString::fromUtf8(avBp.bodyId));
        if (gb < 0) {
            for (int bi = 0; bi < static_cast<int>(asBodyStats.size()); ++bi) {
                if (asBodyStats[bi].id == WzString::fromUtf8(avBp.bodyId)) { gb = bi; break; }
            }
        }
        if (gb < 0 && avBp.bodyId.rfind("BodyUltra6", 0) == 0) {
            int u6 = getCompFromID(COMP_BODY, WzString::fromUtf8("BodyUltra6"));
            if (u6 >= 0) {
                const char* uPie = (avBp.bodyId == "BodyUltra6Trk") ? "drhbod_ultra6_trk.pie" : ((avBp.bodyId == "BodyUltra6Htr") ? "drhbod_ultra6_htr.pie" : ((avBp.bodyId == "BodyUltra6Hov") ? "drhbod_ultra6_hov.pie" : "drhbod_ultra6.pie"));
                extern iIMDBaseShape* modelGet(const WzString& filename);
                BODY_STATS cp = asBodyStats[u6];
                cp.id = WzString::fromUtf8(avBp.bodyId);
                cp.ref = STAT_BODY + asBodyStats.size();
                if (iIMDBaseShape* dSh = modelGet(WzString::fromUtf8(uPie))) cp.pIMD = dSh;
                asBodyStats.push_back(std::move(cp));
                gb = static_cast<int>(asBodyStats.size()) - 1;
            }
        }
            if (gb >= 0) tmpl->asParts[COMP_BODY] = gb;
        }
        if (hasGarageBp && !avBp.propId.empty()) {
            int gp = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(avBp.propId));
            if (gp >= 0) tmpl->asParts[COMP_PROPULSION] = gp;
        }
        int wc = 0;
        int capSlots = usaGetAvatarTurretCapacity();
        int numSlots = std::min<int>(MAX_WEAPONS, std::max(capSlots, hasGarageBp ? avBp.numTurrets : 6));
        for (int sl = 0; sl < numSlots; ++sl) {
            std::string wId = (hasGarageBp && sl < 12) ? avBp.turrets[sl].weaponId : "";
            if (sl == 0 && !camp.general.equippedMainGunId.empty()) {
                wId = camp.general.equippedMainGunId;
            }
            if (const AvatarWeaponItem* eq = usaGetEquippedAvatarSlotItem(sl)) {
                if (!eq->weaponId.empty()) wId = eq->weaponId;
            }
            if (!wId.empty()) {
                int wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(wId));
                if (wi >= 0 && wc < MAX_WEAPONS) { *(tmpl->asWeaps + wc) = wi; wc++; }
            }
        }
        if (wc == 0) {
            const char* defW[2] = { camp.general.weapon1Id.empty() ? "MG3Mk1" : camp.general.weapon1Id.c_str(), camp.general.weapon2Id.empty() ? "MG3Mk1" : camp.general.weapon2Id.c_str() };
            for (int d = 0; d < 2; ++d) { int wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(defW[d])); if (wi >= 0 && wc < MAX_WEAPONS) { *(tmpl->asWeaps + wc) = wi; wc++; } }
        }
        tmpl->numWeaps = std::max(1, wc);
        tmpl->droidType = DROID_WEAPON;
        if (DROID_TEMPLATE* pt = addTemplate(0, std::move(tmpl))) {
            if (DROID* sh = reallyBuildDroid(pt, Position(world_coord(lzX) + TILE_UNITS / 2, world_coord(lzY) + TILE_UNITS / 2, 0), 0, false)) {
                addDroid(sh, apsDroidLists); sh->selected = true;
            }
        }

        // Spawn Small Scavenger Base at generated enemy anchor (Factory + Power + Bunkers + Perimeter Walls)
        int bx = enemyBases.empty() ? std::max(16, std::min(mapWidth - 16, mapWidth - lzX)) : enemyBases.front().first;
        int by = enemyBases.empty() ? std::max(16, std::min(mapHeight - 16, mapHeight - lzY)) : enemyBases.front().second;
        spawnNativeStruct("ScavMatterPrinter", bx, by, 1);
        spawnNativeStruct("A0BaBaPowerGenerator", bx - 4, by - 2, 1);
        spawnNativeStruct("A0BaBaBunker", bx - 5, by + 4, 1);
        spawnNativeStruct("A0BaBaBunker", bx + 5, by + 4, 1);
        spawnNativeStruct("GuardTower1", bx, by + 5, 1);
        for (int wx = bx - 6; wx <= bx + 6; ++wx) {
            if (std::abs(wx - bx) > 1) spawnNativeStruct("A0HardcreteMk1Wall", wx, by + 7, 1);
            spawnNativeStruct("A0HardcreteMk1Wall", wx, by - 5, 1);
        }
        spawnNativeDroid("Scav Trike", "B4body-sml-trike01", "BaBaProp", "BaBaMG", bx - 3, by + 6, 1);
        spawnNativeDroid("Scav Buggy", "B3body-sml-buggy01", "BaBaProp", "BaBaMG", bx + 3, by + 6, 1);
        spawnNativeDroid("Scav Jeep", "B2crJeep", "BaBaProp", "BaBaRocket", bx, by + 6, 1);
        return;
    }
    if (camp.activeTargetIndex < 0 || camp.activeTargetIndex >= static_cast<int>(camp.states.size())) return;
    Territory& target = camp.states[camp.activeTargetIndex];
    camp.power = getPower(0);
    if (camp.activeSessionIsBaseMode || playerWon)
    {
        target.savedEntities.clear();
        std::vector<int> keepOwners = { 0 };
        if (!camp.activeSessionIsBaseMode && playerWon) keepOwners.push_back(1);
        for (int ow : keepOwners)
        {
            for (STRUCTURE* psS : apsStructLists.at(ow))
            {
                if (!psS || psS->died || psS->status != SS_BUILT) continue;
                SavedEntity e;
                e.kind = "STRUCT";
                e.id = psS->pStructureType->id.toUtf8();
                e.name = psS->pStructureType->name.toUtf8();
                e.x = map_coord(psS->pos.x);
                e.y = map_coord(psS->pos.y);
                target.savedEntities.push_back(e);
            }
        }
        for (DROID* psD : apsDroidLists.at(0))
        {
            if (!psD || psD->died || psD->droidType == DROID_COMMAND || psD->droidType == DROID_TRANSPORTER || psD->droidType == DROID_SUPERTRANSPORTER) continue;
            SavedEntity e;
            e.kind = "DROID";
            e.name = psD->aName;
            e.body = (psD->asBits[COMP_BODY] < asBodyStats.size()) ? asBodyStats[psD->asBits[COMP_BODY]].id.toUtf8() : "Body1REC";
            e.prop = (psD->asBits[COMP_PROPULSION] < asPropulsionStats.size()) ? asPropulsionStats[psD->asBits[COMP_PROPULSION]].id.toUtf8() : "wheeled01";
            e.weapon = (psD->numWeaps > 0 && psD->asWeaps[0].nStat < asWeaponStats.size()) ? asWeaponStats[psD->asWeaps[0].nStat].id.toUtf8() : (psD->droidType == DROID_CONSTRUCT ? "Spade1Mk1" : "MG1Mk1");
            e.x = map_coord(psD->pos.x);
            e.y = map_coord(psD->pos.y);
            target.savedEntities.push_back(e);
        }
        if (!camp.activeSessionIsBaseMode && playerWon) { target.owner = UsaFaction::THE_PROJECT; camp.power += 500; }
    }
    else if (!playerWon)
    {
        if (camp.activeSessionIsDefense)
        {
            target.owner = UsaFaction::SCAV_SYNDICATE;
            target.savedEntities.clear();
        }
        else if (!camp.activeSessionIsBaseMode)
        {
            camp.invasionLoadout.clear();
            target.savedEntities.clear();
            for (STRUCTURE* psS : apsStructLists.at(1))
            {
                if (!psS || psS->died || psS->status != SS_BUILT) continue;
                SavedEntity e; e.owner = 1; e.kind = "STRUCT";
                e.id = psS->pStructureType->id.toUtf8();
                e.name = psS->pStructureType->name.toUtf8();
                e.x = map_coord(psS->pos.x); e.y = map_coord(psS->pos.y);
                target.savedEntities.push_back(e);
            }
            for (DROID* psD : apsDroidLists.at(1))
            {
                if (!psD || psD->died || psD->droidType == DROID_TRANSPORTER || psD->droidType == DROID_SUPERTRANSPORTER) continue;
                SavedEntity e; e.owner = 1; e.kind = "DROID"; e.name = psD->aName;
                e.body = (psD->asBits[COMP_BODY] < asBodyStats.size()) ? asBodyStats[psD->asBits[COMP_BODY]].id.toUtf8() : "Body1REC";
                e.prop = (psD->asBits[COMP_PROPULSION] < asPropulsionStats.size()) ? asPropulsionStats[psD->asBits[COMP_PROPULSION]].id.toUtf8() : "wheeled01";
                e.weapon = (psD->numWeaps > 0 && psD->asWeaps[0].nStat < asWeaponStats.size()) ? asWeaponStats[psD->asWeaps[0].nStat].id.toUtf8() : "MG1Mk1";
                e.x = map_coord(psD->pos.x); e.y = map_coord(psD->pos.y);
                target.savedEntities.push_back(e);
            }
        }
    }
    camp.activeSessionIsBaseMode = false;
    camp.activeSessionIsDefense = false;
    camp.saveToPhysfs();
}

