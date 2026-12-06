#include "wzmapgen_ffi.h"
#include <chrono>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "usa_unit_editor.h"
#include "usa_campaign_state.h"
#include "lib/framework/frame.h"
#include "lib/framework/input.h"
#include "lib/ivis_opengl/pieblitfunc.h"
#include "lib/ivis_opengl/piepalette.h"
#include "lib/ivis_opengl/piematrix.h"
#include "lib/ivis_opengl/piedef.h"
#include "lib/ivis_opengl/textdraw.h"
#include "lib/widget/widget.h"
#include "component.h"
#include "droid.h"
#include "hci.h"
#include "intdisplay.h"
#include "stats.h"
extern iIMDBaseShape* modelGet(const WzString& filename);
bool bUsaSimulatorWasCommandLoot = false; bool bUsaSimulatorWasMainForce = false; static bool commandAvatarLootMode = false; static int lootEquippedMountUid[12] = {0,0,0,0,0,0,0,0,0,0,0,0}; static int pendingLootUid = 0; static int lootArmoryCategory = -1; static int cachedLootTurretCap = 6;
static float getMainGunChassisScale(int bodyIdx, const std::string& weaponId) {
    if (weaponId.rfind("MainGun-", 0) != 0) return 1.0f;
    float baseMul = (weaponId == "MainGun-Cannon" || weaponId == "MainGun-Railgun") ? 1.30f : 1.55f;
    if (bodyIdx < 0 || bodyIdx >= static_cast<int>(asBodyStats.size()) || !asBodyStats[bodyIdx].pIMD || !asBodyStats[bodyIdx].pIMD->displayModel()) return baseMul;
    const auto* m = asBodyStats[bodyIdx].pIMD->displayModel();
    float w = std::max<float>(64.0f, float(m->max.x - m->min.x));
    return baseMul * std::max<float>(1.0f, w / 180.0f);
}
static void snapLeviathanTurretsToDeck(SuperHeavyBlueprint& u, bool forceDefaultCoords = false) {
    if (u.bodyId.rfind("BodyUltra6", 0) != 0) return;
    u.bodyScaleX = 1.0f; u.bodyScaleY = 1.0f; u.bodyScaleZ = 1.0f;
    u.bodyOffsetY = 0.0f; u.bodyOffsetZ = 0.0f;
    const float defX[6] = { -22.f, 22.f, 0.f, 0.f, -58.f, 58.f };
    const float defY[6] = { 30.f, 30.f, 44.f, 58.f, 34.f, 34.f };
    const float defZ[6] = { -52.f, -52.f, -2.f, 64.f, 62.f, 62.f };
    for (int t = 0; t < 6; ++t) {
        if (forceDefaultCoords || (std::fabs(u.turrets[t].snapX) < 0.5f && std::fabs(u.turrets[t].snapY) < 0.5f && std::fabs(u.turrets[t].snapZ) < 0.5f)) {
            u.turrets[t].snapX = defX[t];
            u.turrets[t].snapY = defY[t];
            u.turrets[t].snapZ = defZ[t];
        } else if (u.turrets[t].snapY <= 0.5f) {
            float ax = std::fabs(u.turrets[t].snapX);
            float z = u.turrets[t].snapZ;
            u.turrets[t].snapY = (ax > 44.0f) ? 34.0f : ((z < -32.0f) ? 30.0f : ((z < 12.0f) ? 44.0f : 58.0f));
        }
    }
}
static void ensureLeviathanBodyIMD(int bIdx, const std::string& bodyId) {
    if (bIdx < 0 || bIdx >= static_cast<int>(asBodyStats.size())) return;
    if (bodyId.rfind("BodyUltra6", 0) != 0) return;
    const char* uPie = (bodyId == "BodyUltra6Trk") ? "drhbod_ultra6_trk.pie" : ((bodyId == "BodyUltra6Htr") ? "drhbod_ultra6_htr.pie" : ((bodyId == "BodyUltra6Hov") ? "drhbod_ultra6_hov.pie" : "drhbod_ultra6.pie"));
    if (iIMDBaseShape* directSh = modelGet(WzString::fromUtf8(uPie))) {
        asBodyStats[bIdx].pIMD = directSh;
    }
}
static int findBodyIndexDirect(const std::string& idStr) {
    if (idStr.empty()) return -1;
    WzString wid = WzString::fromUtf8(idStr);
    int idx = getCompFromID(COMP_BODY, wid);
    if (idx >= 0) return idx;
    for (int i = 0; i < static_cast<int>(asBodyStats.size()); ++i) {
        if (asBodyStats[i].id == wid) return i;
    }
    return -1;
}
#include "template.h"
#include "wrappers.h"
#include "frontend.h"
#include "multiplay.h"
#include "titleui/multiplayer.h"
#include <physfs.h>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/transform.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
extern bool bUsaPrebattle, bUsaStripVanillaLobby, bUsaSessionActive; extern std::string challengeName;
extern void usaSetSkirmishTestName(const std::string& name); extern bool usaEnsureOverworldDesignAssets();
bool bUsaSimulatorMode = false; bool bUsaSimulatorWasCommandAvatar = false; bool bUsaSimulatorFromOverworld = false; std::string usaSimulatorClassName = "";
namespace
{
    bool editorOpen = false, blueprintsLoadedOnce = false, autoSpin = false, renamingClass = false, isDraggingView = false;
    std::vector<SuperHeavyBlueprint> blueprints; SuperHeavyBlueprint activeDesign;
    std::string statusBanner = "BLANK DESIGN CANVAS - SELECT CHASSIS & PROPULSION TO BEGIN";
    std::vector<SuperHeavyBlueprint> undoStack, redoStack;
    void pushUndoState() { undoStack.push_back(activeDesign); if (undoStack.size() > 40) undoStack.erase(undoStack.begin()); redoStack.clear(); }
    void doUndo() { if (undoStack.empty()) { statusBanner = "NOTHING TO UNDO"; return; } redoStack.push_back(activeDesign); activeDesign = undoStack.back(); undoStack.pop_back(); statusBanner = "UNDID LAST ACTION"; }
    void doRedo() { if (redoStack.empty()) { statusBanner = "NOTHING TO REDO"; return; } undoStack.push_back(activeDesign); activeDesign = redoStack.back(); redoStack.pop_back(); statusBanner = "REDID ACTION"; }
    int activeTurretSlot = 0, pickerMode = 0, lastDragX = 0, lastDragY = 0, deleteConfirmIdx = -1, selectedWeaponCategory = 0; std::string pendingPlacementWeaponId = "", pendingPlacementLabel = "", pendingHullId = "", pendingPropId = ""; int pendingPlacementKind = 0; bool bodyBuilderMode = false; float pendingHullYaw = 0.0f;
    float previewYaw = 35.0f, previewPitch = -22.0f, previewZoom = 1.0f;
    struct ButtonBox { int id, x, y, w, h; }; std::vector<ButtonBox> clickBoxes;
    const char* kBodies[] = { "BodyUltra6", "BodyUltra6Trk", "BodyUltra6Htr", "BodyUltra6Hov", "Body14SUPMk2", "Body14SUP", "BodyOrcaV1", "Body12SUP",  "Body11ABT", "Body9REC", "Body10MBT", "Body6SUPP", "Body7ABT", "Body5REC", "Body4ABT", "Body1REC" };
    const char* kBodyNames[] = { "Leviathan Wheeled", "Leviathan Tracked", "Leviathan Half-Trk", "Leviathan Hover", "Dragon Mk II", "Dragon Super", "Orca Mk I", "Wyvern Super", "Python Heavy", "Tiger Super", "Vengeance Super", "Panther Med", "Retribution", "Cobra Med", "Bug Heavy", "Viper Light" };
    const char* kProps[] = { "tracked01", "HalfTrack", "wheeled01", "hover01", "V-Tol" };
    const char* kPropNames[] = { "Heavy Tracks", "Half-Tracks", "Heavy Wheels", "Hover Skirt", "Heavy VTOL" };
    const char* kWeapons[] = { "Cannon375mmMk1", "Cannon2A-TMk1", "Rocket-HvyA-T", "Missile-A-T", "RailGun3Mk1", "Laser2PULSEMk1", "Howitzer105Mk1", "Rocket-Pod", "MG3Mk1" };
    const char* kWeapNames[] = { "Heavy Cannon", "Medium Cannon", "Tank Killer", "Scourge AT", "Gauss Cannon", "Pulse Laser", "Howitzer", "Mini-Rocket", "Heavy MG" };
    const char* kPresetNames[] = { "Roof Center", "Forward Deck", "Rear Deck", "Left Sponson", "Right Sponson", "High Command" };
    struct TurretModuleDef { int cat; int compType; const char* id; const char* label; };
    const char* kCatNames[] = { "MACHINEGUNS", "CANNONS", "ROCKETS & MISSILES", "MORTARS & ARTILLERY", "RAILGUNS & LASERS", "FLAMERS & PLASMA", "ANTI-AIR & EMP", "UTILITY / SENSORS / REPAIR" };
    const char* kCatPreviewIds[] = { "MG3Mk1", "Cannon375mmMk1", "Rocket-HvyA-T", "Howitzer105Mk1", "RailGun3Mk1", "Flame2", "QuadRotAAGun", "SensorTurret1Mk1" };
        struct MainGunDef { const char* id; const char* label; const char* statsLine; };
    const MainGunDef kMainGuns[] = {
        { "MainGun-Cannon",  "TITAN SIEGE CANNON",     "DMG 340 | RNG 14 | SPLASH 320" },
        { "MainGun-Lancer",  "HEAVY LANCE BATTERY",    "DMG 290 | RNG 14 | AT BLAST"   },
        { "MainGun-Pod",     "SALVO ROCKET BATTERY",   "DMG 68x | RNG 13 | SALVO"      },
        { "MainGun-Flamer",  "HELLFIRE INFERNO",       "DMG 115 + BURN | RNG 8"        },
        { "MainGun-Plasma",  "NOVA PLASMA CANNON",     "DMG 1150 | RNG 15 | SPLASH 480"},
        { "MainGun-Railgun", "HYPER-GAUSS RAILGUN",    "DMG 780 | RNG 20 | RAIL SLUG"  }
    };
    const TurretModuleDef kTurretModules[] = {
        { 0, COMP_WEAPON, "MG1Mk1", "Machinegun" }, { 0, COMP_WEAPON, "MG2Mk1", "Twin MG" }, { 0, COMP_WEAPON, "MG3Mk1", "Heavy MG" }, { 0, COMP_WEAPON, "MG4ROTARYMk1", "Assault Gun" }, { 0, COMP_WEAPON, "MG5TWINROTARY", "Twin Assault Gun" },
        { 1, COMP_WEAPON, "Cannon1Mk1", "Light Cannon" }, { 1, COMP_WEAPON, "Cannon2A-TMk1", "Medium Cannon" }, { 1, COMP_WEAPON, "Cannon375mmMk1", "Heavy Cannon" }, { 1, COMP_WEAPON, "Cannon4AUTOMk1", "Hyper Velocity" }, { 1, COMP_WEAPON, "Cannon5VulcanMk1", "Assault Cannon" }, { 1, COMP_WEAPON, "Cannon6TwinAslt", "Twin Assault Cannon" },
        { 2, COMP_WEAPON, "Rocket-Pod", "Mini-Rocket Pod" }, { 2, COMP_WEAPON, "Rocket-LtA-T", "Lancer AT" }, { 2, COMP_WEAPON, "Rocket-HvyA-T", "Tank Killer" }, { 2, COMP_WEAPON, "Rocket-BB", "Bunker Buster" }, { 2, COMP_WEAPON, "Rocket-MRL", "Mini-Rocket Array" }, { 2, COMP_WEAPON, "Missile-A-T", "Scourge Missile" }, { 2, COMP_WEAPON, "Missile-MdArt", "Seraph Missile" }, { 2, COMP_WEAPON, "Missile-HvyArt", "Archangel Missile" },
        { 3, COMP_WEAPON, "Mortar1Mk1", "Mortar" }, { 3, COMP_WEAPON, "Mortar2Mk1", "Bombard" }, { 3, COMP_WEAPON, "Mortar3ROTARYMk1", "Pepperpot" }, { 3, COMP_WEAPON, "Howitzer105Mk1", "Howitzer" }, { 3, COMP_WEAPON, "Howitzer150Mk1", "Ground Shaker" }, { 3, COMP_WEAPON, "Howitzer03-Rot", "Hellstorm" },
        { 4, COMP_WEAPON, "RailGun1Mk1", "Needle Gun" }, { 4, COMP_WEAPON, "RailGun2-VTOL", "Rail Gun" }, { 4, COMP_WEAPON, "RailGun3Mk1", "Gauss Cannon" }, { 4, COMP_WEAPON, "Laser3BEAMMk1", "Flashlight Laser" }, { 4, COMP_WEAPON, "Laser2PULSEMk1", "Pulse Laser" }, { 4, COMP_WEAPON, "HeavyLaser", "Heavy Laser" },
        { 5, COMP_WEAPON, "Flame1Mk1", "Flamer" }, { 5, COMP_WEAPON, "Flame2", "Inferno Flamer" }, { 5, COMP_WEAPON, "PlasmiteFlamer", "Plasmite Flamer" }, { 5, COMP_WEAPON, "Laser4-PlasmaCannon", "Plasma Cannon" },
        { 6, COMP_WEAPON, "QuadMg1AAGun", "Hurricane AA" }, { 6, COMP_WEAPON, "QuadRotAAGun", "Whirlwind AA" }, { 6, COMP_WEAPON, "AAGun2Mk1", "Flak Cannon" }, { 6, COMP_WEAPON, "Missile-HvySAM", "Vindicator SAM" }, { 6, COMP_WEAPON, "EMP-Cannon", "EMP Cannon" },
        { 7, COMP_SENSOR, "SensorTurret1Mk1", "Sensor Turret" }, { 7, COMP_SENSOR, "Sensor-WideSpec", "Wide Spectrum Sensor" }, { 7, COMP_SENSOR, "RadarDetector", "Radar Detector" }, { 7, COMP_REPAIRUNIT, "LightRepair1", "Repair Turret" }, { 7, COMP_REPAIRUNIT, "HeavyRepair", "Heavy Repair" }, { 7, COMP_CONSTRUCT, "Spade1Mk1", "Construct Crane" }, { 7, COMP_ECM, "ECM1TurretMk1", "ECM Jammer" }, { 7, COMP_BRAIN, "CommandBrain01", "Command Turret" }
    };
        int getMaxTurretsForVariant(int variant) { return (std::max(0, std::min(3, variant)) + 1) * 3; }
    bool isHeavyTierCompatible(const std::string&) { return true; }
    void applyHullVariantLayout(SuperHeavyBlueprint& u, int variant) {
        u.hullVariant = std::max(0, std::min(3, variant));
        int maxT = commandAvatarLootMode ? cachedLootTurretCap : ((u.bodyId.rfind("BodyUltra6", 0) == 0 || u.bodyId == "Body14SUP" || u.bodyId == "Body14SUPMk2") ? 6 : 3);
        u.numExtraHulls = 0; u.numExtraProps = 0;
        float topY = 10.0f, halfW = 11.0f, halfL = 16.0f;
        int bIdx = findBodyIndexDirect(u.bodyId); ensureLeviathanBodyIMD(bIdx, u.bodyId);
        if (bIdx >= 0 && asBodyStats[bIdx].pIMD && asBodyStats[bIdx].pIMD->displayModel()) {
            const auto* m = asBodyStats[bIdx].pIMD->displayModel();
            topY = std::max<float>(6.0f, float(m->max.y));
            halfW = std::max<float>(8.0f, float(m->max.x - m->min.x) * 0.5f);
            halfL = std::max<float>(12.0f, float(m->max.z - m->min.z) * 0.5f);
        }
        float wRatio = std::max<float>(0.85f, halfW / 11.0f), lRatio = std::max<float>(0.85f, halfL / 16.0f);
        bool isWyvern = (u.bodyId == "Body13SUP");
        u.bodyOffsetY = 0.0f; u.bodyOffsetZ = 0.0f; u.propOffsetY = 0.0f; u.propOffsetZ = 0.0f;
        if (u.hullVariant == 0) {
            u.bodyScaleX = 1.25f; u.bodyScaleY = 1.0f; u.bodyScaleZ = 1.15f;
            u.propScaleX = 1.05f; u.propScaleY = 1.0f; u.propScaleZ = 1.15f;
            u.numTurrets = std::min(u.numTurrets, maxT);
            u.turrets[0].snapX = 0.0f; u.turrets[0].snapY = topY; u.turrets[0].snapZ = -7.5f * lRatio;
            u.turrets[1].snapX = -8.5f * wRatio; u.turrets[1].snapY = topY; u.turrets[1].snapZ = 5.5f * lRatio;
            u.turrets[2].snapX = 8.5f * wRatio; u.turrets[2].snapY = topY; u.turrets[2].snapZ = 5.5f * lRatio;
        } else if (u.hullVariant == 1) {
            u.bodyScaleX = 1.75f; u.bodyScaleY = 1.04f; u.bodyScaleZ = 1.25f;
            u.propScaleX = 1.05f; u.propScaleY = 1.02f; u.propScaleZ = 1.25f;
            u.numTurrets = std::min(u.numTurrets, maxT);
            float zRows[] = { -9.0f * lRatio, 0.0f, 9.0f * lRatio };
            for (int r = 0; r < 3; ++r) {
                u.turrets[r * 2].snapX = -12.0f * wRatio; u.turrets[r * 2].snapY = topY * 1.04f; u.turrets[r * 2].snapZ = zRows[r];
                u.turrets[r * 2 + 1].snapX = 12.0f * wRatio; u.turrets[r * 2 + 1].snapY = topY * 1.04f; u.turrets[r * 2 + 1].snapZ = zRows[r];
            }
        } else if (u.hullVariant == 2) {
            u.bodyScaleX = 2.35f; u.bodyScaleY = 1.05f; u.bodyScaleZ = 1.35f; u.bodyOffsetZ = 3.5f * lRatio;
            u.propScaleX = 1.06f; u.propScaleY = 1.03f; u.propScaleZ = 1.35f; u.propOffsetZ = 2.0f * lRatio;
            if (!u.bodyId.empty()) { u.numExtraHulls = 1; u.extraHulls[0] = { u.bodyId, 0.92f, 1.02f, 0.72f, 0.0f, 0.0f, -8.5f * lRatio, 0.0f }; }
            u.numTurrets = std::min(u.numTurrets, maxT);
            u.turrets[0].snapX = 0.0f; u.turrets[0].snapY = topY * 1.02f; u.turrets[0].snapZ = -13.5f * lRatio;
            float zRows[] = { -7.0f * lRatio, -1.0f * lRatio, 5.0f * lRatio, 11.0f * lRatio };
            for (int r = 0; r < 4; ++r) {
                u.turrets[1 + r * 2].snapX = -17.0f * wRatio; u.turrets[1 + r * 2].snapY = topY * 1.05f; u.turrets[1 + r * 2].snapZ = zRows[r];
                u.turrets[2 + r * 2].snapX = 17.0f * wRatio; u.turrets[2 + r * 2].snapY = topY * 1.05f; u.turrets[2 + r * 2].snapZ = zRows[r];
            }
        } else {
            u.bodyScaleX = isWyvern ? 2.65f : 2.45f; u.bodyScaleY = 1.05f; u.bodyScaleZ = 1.65f;
            u.propScaleX = 1.08f; u.propScaleY = 1.04f; u.propScaleZ = 1.65f;
            if (!u.bodyId.empty()) { u.numExtraHulls = 1; u.extraHulls[0] = { u.bodyId, isWyvern ? 2.35f : 1.98f, 1.22f, 0.74f, 0.0f, topY * 0.44f, 10.5f * lRatio, 0.0f }; }
            u.numTurrets = std::min(u.numTurrets, maxT);
            float fX = (isWyvern ? 19.5f : 17.5f) * wRatio, rX = (isWyvern ? 16.5f : 14.0f) * wRatio;
            float lowZ[] = { -18.0f * lRatio, -9.0f * lRatio, 0.0f }, hiZ[] = { 5.0f * lRatio, 12.0f * lRatio, 19.0f * lRatio };
            for (int r = 0; r < 3; ++r) {
                u.turrets[r * 2].snapX = -fX; u.turrets[r * 2].snapY = topY * 1.05f; u.turrets[r * 2].snapZ = lowZ[r];
                u.turrets[r * 2 + 1].snapX = fX; u.turrets[r * 2 + 1].snapY = topY * 1.05f; u.turrets[r * 2 + 1].snapZ = lowZ[r];
                u.turrets[6 + r * 2].snapX = -rX; u.turrets[6 + r * 2].snapY = topY * 1.66f; u.turrets[6 + r * 2].snapZ = hiZ[r];
                u.turrets[7 + r * 2].snapX = rX; u.turrets[7 + r * 2].snapY = topY * 1.66f; u.turrets[7 + r * 2].snapZ = hiZ[r];
            }
        }
        if (u.bodyId == "Body14SUPMk2") {
            u.propScaleX *= 1.65f;
            u.propScaleY *= 1.50f;
            u.propScaleZ *= 1.50f;
        }
        for (int t = 0; t < u.numTurrets; ++t) { u.turrets[t].scale = 1.0f; u.turrets[t].pitch = 0.0f; u.turrets[t].roll = 0.0f; }
        activeTurretSlot = 0;
    }
    void resetBlankDesign() {
        activeDesign = SuperHeavyBlueprint(); activeDesign.name = "New Unit Class"; activeDesign.bodyId = ""; activeDesign.propId = "";
        activeDesign.scaleUnlocked = false;
        activeDesign.bodyScaleX = 1.0f; activeDesign.bodyScaleY = 1.0f; activeDesign.bodyScaleZ = 1.0f; activeDesign.bodyOffsetY = 0.0f;
        activeDesign.matchChassisScale = true; activeDesign.propScaleX = 1.0f; activeDesign.propScaleY = 1.0f; activeDesign.propScaleZ = 1.0f;
        activeDesign.numTurrets = 0; for (int t = 0; t < 12; ++t) activeDesign.turrets[t] = { "MG3Mk1", 1.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, t, 0 }; activeTurretSlot = 0;
        activeDesign.numExtraHulls = 0; activeDesign.numExtraProps = 0; bodyBuilderMode = false; pendingPlacementWeaponId.clear(); pendingHullId.clear(); pendingPropId.clear(); pendingPlacementKind = 0;
    }
}
const std::vector<SuperHeavyBlueprint>& usaGetSuperHeavyBlueprints() { if (!blueprintsLoadedOnce) usaLoadSuperHeavyBlueprints(); return blueprints; }
static SuperHeavyBlueprint gCachedCommandAvatarBp;
static bool gCachedCommandAvatarLoaded = false;
void usaInvalidateCommandAvatarCache() { gCachedCommandAvatarLoaded = false; }
const SuperHeavyBlueprint* usaFindSuperHeavyByName(const std::string& name) {
    if (name == "Command Avatar") {
        if (!gCachedCommandAvatarLoaded) {
            gCachedCommandAvatarBp = SuperHeavyBlueprint();
            gCachedCommandAvatarLoaded = usaLoadCommandAvatarBlueprint(gCachedCommandAvatarBp);
        }
        if (gCachedCommandAvatarLoaded) return &gCachedCommandAvatarBp;
    }
    if (!blueprintsLoadedOnce) usaLoadSuperHeavyBlueprints();
    if (!activeDesign.bodyId.empty() && !activeDesign.propId.empty() && activeDesign.name == name) return &activeDesign;
    for (const auto& bp : blueprints) if (bp.name == name) return &bp;
    return nullptr;
}
void usaSaveSuperHeavyBlueprints() {
    extern bool commandAvatarEditorMode;
    PHYSFS_mkdir("campaign");
    const char* physPath = commandAvatarEditorMode ? "campaign/usa_campaign_units.json" : "usa_sandbox_units.json";
    std::ostringstream out;
    out << "{\n  \"units\": [\n";
    for (size_t i = 0; i < blueprints.size(); ++i) {
        const auto& u = blueprints[i];
        out << "    {\"name\":\"" << u.name << "\",\"bodyId\":\"" << u.bodyId << "\",\"propId\":\"" << u.propId << "\","
            << "\"bodyScale\":[" << u.bodyScaleX << "," << u.bodyScaleY << "," << u.bodyScaleZ << "],\"bodyOff\":[" << u.bodyOffsetY << "," << u.bodyOffsetZ << "],"
            << "\"propScale\":[" << u.propScaleX << "," << u.propScaleY << "," << u.propScaleZ << "],\"propOff\":[" << u.propOffsetY << "," << u.propOffsetZ << "],"
            << "\"hullVariant\":" << u.hullVariant << ",\"scaleUnlocked\":" << (u.scaleUnlocked ? 1 : 0) << ",\"numTurrets\":" << u.numTurrets << ",\"turrets\":[";
        for (int t = 0; t < 12; ++t) out << "{\"w\":\"" << u.turrets[t].weaponId << "\",\"s\":" << u.turrets[t].scale << ",\"x\":" << u.turrets[t].snapX << ",\"y\":" << u.turrets[t].snapY << ",\"z\":" << u.turrets[t].snapZ << ",\"p\":" << u.turrets[t].presetIndex << ",\"pt\":" << u.turrets[t].pitch << ",\"rl\":" << u.turrets[t].roll << ",\"ni\":" << u.turrets[t].nodeIndex << "}" << (t < 11 ? "," : "");
        out << "],\"numExtraHulls\":" << u.numExtraHulls << ",\"extraHulls\":[";
        for (int h = 0; h < 4; ++h) out << "{\"id\":\"" << u.extraHulls[h].bodyId << "\",\"s\":[" << u.extraHulls[h].scaleX << "," << u.extraHulls[h].scaleY << "," << u.extraHulls[h].scaleZ << "],\"o\":[" << u.extraHulls[h].offX << "," << u.extraHulls[h].offY << "," << u.extraHulls[h].offZ << "],\"y\":" << u.extraHulls[h].yaw << "}" << (h < 3 ? "," : "");
        out << "],\"numExtraProps\":" << u.numExtraProps << ",\"extraProps\":[";
        for (int p = 0; p < 4; ++p) out << "{\"id\":\"" << u.extraProps[p].propId << "\",\"s\":[" << u.extraProps[p].scaleX << "," << u.extraProps[p].scaleY << "," << u.extraProps[p].scaleZ << "],\"o\":[" << u.extraProps[p].offX << "," << u.extraProps[p].offY << "," << u.extraProps[p].offZ << "]}" << (p < 3 ? "," : "");
        out << "]}" << (i + 1 < blueprints.size() ? "," : "") << "\n";
    }
    out << "  ]\n}\n";
    std::string payload = out.str();
    if (PHYSFS_File* pf = PHYSFS_openWrite(physPath)) { PHYSFS_writeBytes(pf, payload.data(), payload.size()); PHYSFS_close(pf); }
    std::ofstream localOut(commandAvatarEditorMode ? "usa_campaign_units.json" : "usa_sandbox_units.json", std::ios::binary);
    if (localOut.is_open()) localOut.write(payload.data(), payload.size());
}
void usaLoadSuperHeavyBlueprints() {
    extern bool commandAvatarEditorMode; blueprintsLoadedOnce = true; blueprints.clear();
    const char* physPath = commandAvatarEditorMode ? "campaign/usa_campaign_units.json" : "usa_sandbox_units.json";
    std::string raw;
    if (PHYSFS_exists(physPath)) {
        if (PHYSFS_File* pf = PHYSFS_openRead(physPath)) {
            PHYSFS_sint64 len = PHYSFS_fileLength(pf);
            if (len > 0) { raw.resize(static_cast<size_t>(len)); PHYSFS_readBytes(pf, &raw[0], len); }
            PHYSFS_close(pf);
        }
    }
    if (raw.empty()) {
        std::ifstream in(commandAvatarEditorMode ? "usa_campaign_units.json" : "usa_sandbox_units.json", std::ios::binary);
        if (!in.is_open()) return;
        std::stringstream ss; ss << in.rdbuf(); raw = ss.str();
    }
    std::vector<SuperHeavyBlueprint> loaded; size_t pos = 0;
    while ((pos = raw.find("\"name\":", pos)) != std::string::npos) {
        SuperHeavyBlueprint u;
        auto readStr = [&](const std::string& key, size_t from) -> std::string { size_t k = raw.find(key, from); if (k == std::string::npos) return ""; size_t q1 = raw.find('"', k + key.size()), q2 = (q1 != std::string::npos) ? raw.find('"', q1 + 1) : std::string::npos; return (q1 != std::string::npos && q2 != std::string::npos) ? raw.substr(q1 + 1, q2 - q1 - 1) : ""; };
        u.name = readStr("\"name\":", pos); u.bodyId = readStr("\"bodyId\":", pos); u.propId = readStr("\"propId\":", pos);
        size_t bs = raw.find("\"bodyScale\":", pos); if (bs != std::string::npos) std::sscanf(raw.c_str() + bs + 12, "[%f,%f,%f]", &u.bodyScaleX, &u.bodyScaleY, &u.bodyScaleZ);
        size_t bo = raw.find("\"bodyOff\":", pos); if (bo != std::string::npos) std::sscanf(raw.c_str() + bo + 10, "[%f,%f]", &u.bodyOffsetY, &u.bodyOffsetZ);
        size_t ps = raw.find("\"propScale\":", pos); if (ps != std::string::npos) std::sscanf(raw.c_str() + ps + 12, "[%f,%f,%f]", &u.propScaleX, &u.propScaleY, &u.propScaleZ);
        size_t po = raw.find("\"propOff\":", pos); if (po != std::string::npos) std::sscanf(raw.c_str() + po + 10, "[%f,%f]", &u.propOffsetY, &u.propOffsetZ);
        size_t hv = raw.find("\"hullVariant\":", pos); if (hv != std::string::npos) std::sscanf(raw.c_str() + hv + 14, "%d", &u.hullVariant); int suFlag = 0; size_t su = raw.find("\"scaleUnlocked\":", pos); if (su != std::string::npos) std::sscanf(raw.c_str() + su + 16, "%d", &suFlag); u.scaleUnlocked = (suFlag != 0);
        size_t nt = raw.find("\"numTurrets\":", pos); if (nt != std::string::npos) std::sscanf(raw.c_str() + nt + 13, "%d", &u.numTurrets);
        size_t tp = raw.find("\"turrets\":", pos);
        for (int t = 0; t < 12 && tp != std::string::npos; ++t) { size_t obx = raw.find('{', tp); if (obx == std::string::npos) break; u.turrets[t].weaponId = readStr("\"w\":", obx); size_t sp = raw.find("\"s\":", obx); if (sp != std::string::npos) std::sscanf(raw.c_str() + sp + 4, "%f,\"x\":%f,\"y\":%f,\"z\":%f,\"p\":%d,\"pt\":%f,\"rl\":%f,\"ni\":%d", &u.turrets[t].scale, &u.turrets[t].snapX, &u.turrets[t].snapY, &u.turrets[t].snapZ, &u.turrets[t].presetIndex, &u.turrets[t].pitch, &u.turrets[t].roll, &u.turrets[t].nodeIndex); tp = obx + 1; }
        size_t nh = raw.find("\"numExtraHulls\":", pos); if (nh != std::string::npos) std::sscanf(raw.c_str() + nh + 16, "%d", &u.numExtraHulls);
        size_t ehp = raw.find("\"extraHulls\":", pos);
        for (int h = 0; h < 4 && ehp != std::string::npos; ++h) { size_t obx = raw.find('{', ehp); if (obx == std::string::npos) break; u.extraHulls[h].bodyId = readStr("\"id\":", obx); size_t sp = raw.find("\"s\":", obx); if (sp != std::string::npos) std::sscanf(raw.c_str() + sp + 4, "[%f,%f,%f],\"o\":[%f,%f,%f],\"y\":%f", &u.extraHulls[h].scaleX, &u.extraHulls[h].scaleY, &u.extraHulls[h].scaleZ, &u.extraHulls[h].offX, &u.extraHulls[h].offY, &u.extraHulls[h].offZ, &u.extraHulls[h].yaw); ehp = obx + 1; }
        size_t np = raw.find("\"numExtraProps\":", pos); if (np != std::string::npos) std::sscanf(raw.c_str() + np + 16, "%d", &u.numExtraProps);
        size_t epp = raw.find("\"extraProps\":", pos);
        for (int p = 0; p < 4 && epp != std::string::npos; ++p) { size_t obx = raw.find('{', epp); if (obx == std::string::npos) break; u.extraProps[p].propId = readStr("\"id\":", obx); size_t sp = raw.find("\"s\":", obx); if (sp != std::string::npos) std::sscanf(raw.c_str() + sp + 4, "[%f,%f,%f],\"o\":[%f,%f,%f]", &u.extraProps[p].scaleX, &u.extraProps[p].scaleY, &u.extraProps[p].scaleZ, &u.extraProps[p].offX, &u.extraProps[p].offY, &u.extraProps[p].offZ); epp = obx + 1; }
        if (!u.name.empty() && !u.bodyId.empty() && !u.propId.empty()) loaded.push_back(u); pos += 8;
    }
    blueprints = std::move(loaded);
}
bool usaLoadCommandAvatarBlueprint(SuperHeavyBlueprint& outAv);
void usaRegisterSuperHeavyTemplatesForPlayer(int player) {
    if (!blueprintsLoadedOnce) usaLoadSuperHeavyBlueprints();
    auto regOne = [&](const SuperHeavyBlueprint& u) {
        if (u.bodyId.empty() || u.propId.empty() || u.bodyId == "Body14SUP" || u.name == "Command Avatar") return;
        int bIdx = findBodyIndexDirect(u.bodyId), pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(u.propId)); if (bIdx < 0 || pIdx < 0) return;
        auto tmpl = std::make_unique<DROID_TEMPLATE>(); tmpl->name = WzString::fromUtf8(u.name); tmpl->id = WzString::fromUtf8(u.name);
        for (int k = 0; k < DROID_MAXCOMP; ++k) tmpl->asParts[k] = 0; tmpl->asParts[COMP_BODY] = bIdx; tmpl->asParts[COMP_PROPULSION] = pIdx;
        int wc = 0; for (int t = 0; t < std::min(12, u.numTurrets); ++t) { int wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(u.turrets[t].weaponId)); if (wi >= 0) { *(tmpl->asWeaps + wc) = wi; wc++; } }
        tmpl->numWeaps = wc; tmpl->droidType = DROID_WEAPON; addTemplate(player, std::move(tmpl));
    };
     if (!activeDesign.bodyId.empty() && !activeDesign.propId.empty()) regOne(activeDesign);
    for (const auto& u : blueprints) regOne(u);
}
namespace
{
    void applyTurretPreset(SuperHeavyBlueprint& u, int slot) {
        auto& tr = u.turrets[slot]; float hx = 14.0f * u.bodyScaleX, hy = 10.0f * u.bodyScaleY, hz = 16.0f * u.bodyScaleZ;
        switch (tr.presetIndex % 6) {
        case 0: tr.snapX = 0.0f; tr.snapY = hy; tr.snapZ = 0.0f; break; case 1: tr.snapX = 0.0f; tr.snapY = hy * 0.8f; tr.snapZ = hz; break;
        case 2: tr.snapX = 0.0f; tr.snapY = hy * 1.1f; tr.snapZ = -hz; break; case 3: tr.snapX = -hx; tr.snapY = hy * 0.5f; tr.snapZ = 0.0f; break;
        case 4: tr.snapX = hx; tr.snapY = hy * 0.5f; tr.snapZ = 0.0f; break; case 5: tr.snapX = 0.0f; tr.snapY = hy * 1.5f; tr.snapZ = -4.0f; break;
        }
    }
    void drawBtn(int id, int x, int y, int w, int h, const std::string& label, PIELIGHT fill, PIELIGHT border) {
        clickBoxes.push_back({ id, x, y, w, h }); pie_UniTransBoxFill(x, y, x + w, y + h, fill); iV_Box(x, y, x + w, y + h, border);
        iV_SetTextColour(WZCOL_WHITE); int tw = iV_GetTextWidth(label.c_str(), font_regular); iV_DrawText(label.c_str(), x + std::max(6, (w - tw) / 2), y + (h / 2) + 4, font_regular);
    }
    struct HullNodeSpec { const char* label; float nx, ny, nz; };
    const HullNodeSpec kHullNodes[] = { { "ROOF CENTER", 0.0f, 1.0f, -0.05f }, { "FORWARD DECK", 0.0f, 0.95f, 0.48f }, { "REAR DECK", 0.0f, 1.0f, -0.54f }, { "PORT MID", -0.44f, 1.0f, -0.05f }, { "STBD MID", 0.44f, 1.0f, -0.05f }, { "PORT FWD", -0.42f, 0.95f, 0.42f }, { "STBD FWD", 0.42f, 0.95f, 0.42f }, { "PORT AFT", -0.44f, 1.0f, -0.52f }, { "STBD AFT", 0.44f, 1.0f, -0.52f } };
    struct HullSnapResult { float x = 0.f, y = 10.f, z = 0.f, pitch = 0.f, roll = 0.f; };
    struct HullSurfaceHit { bool hit = false; float x = 0.f, y = 10.f, z = 0.f, pitch = 0.f, roll = 0.f; };
    HullSurfaceHit lastHoverHit; glm::vec3 lastGhostSnap(0.f, 0.f, 0.f);
    HullSurfaceHit raycastBodyAtXZ(const SuperHeavyBlueprint& u, float tx, float tz)
    {
        HullSurfaceHit res;
        int bIdx = findBodyIndexDirect(u.bodyId); ensureLeviathanBodyIMD(bIdx, u.bodyId);
        const iIMDShape* imd = (bIdx >= 0 && asBodyStats[bIdx].pIMD) ? asBodyStats[bIdx].pIMD->displayModel() : nullptr;
        if (!imd || imd->points.empty() || imd->polys.empty()) return res;
        float bestY = -1e9f; glm::vec3 bestN(0.f, 1.f, 0.f);
        for (const auto& poly : imd->polys) {
            uint32_t i0 = poly.pindex[0], i1 = poly.pindex[1], i2 = poly.pindex[2];
            if (i0 >= imd->points.size() || i1 >= imd->points.size() || i2 >= imd->points.size()) continue;
            glm::vec3 v0(imd->points[i0].x * u.bodyScaleX, imd->points[i0].y * u.bodyScaleY, imd->points[i0].z * u.bodyScaleZ);
            glm::vec3 v1(imd->points[i1].x * u.bodyScaleX, imd->points[i1].y * u.bodyScaleY, imd->points[i1].z * u.bodyScaleZ);
            glm::vec3 v2(imd->points[i2].x * u.bodyScaleX, imd->points[i2].y * u.bodyScaleY, imd->points[i2].z * u.bodyScaleZ);
            glm::vec3 n = glm::cross(v1 - v0, v2 - v0);
            float len = glm::length(n);
            if (len < 1e-4f) continue;
            n /= len;
            if (pendingPlacementKind != 1 && n.y < 0.45f) continue; if (pendingPlacementKind == 1 && n.y < -0.35f) continue;
            float denom = (v1.z - v2.z) * (v0.x - v2.x) + (v2.x - v1.x) * (v0.z - v2.z);
            if (std::fabs(denom) < 1e-4f) continue;
            float a = ((v1.z - v2.z) * (tx - v2.x) + (v2.x - v1.x) * (tz - v2.z)) / denom;
            float b = ((v2.z - v0.z) * (tx - v2.x) + (v0.x - v2.x) * (tz - v2.z)) / denom;
            float c = 1.0f - a - b;
            if (a >= -0.02f && b >= -0.02f && c >= -0.02f) {
                float hy = a * v0.y + b * v1.y + c * v2.y;
                if (hy > bestY) { bestY = hy; bestN = n; res.hit = true; }
            }
        }
        if (res.hit) {
            res.x = tx - bestN.x * 0.25f;
            res.y = bestY - bestN.y * 0.25f;
            res.z = tz - bestN.z * 0.25f;
            res.pitch = std::max(-0.55f, std::min(0.55f, -std::atan2(bestN.z, bestN.y)));
            res.roll = std::max(-0.55f, std::min(0.55f, -std::atan2(bestN.x, bestN.y)));
        }
        return res;
    }
        void testMeshTrianglesAtScreen(const iIMDShape* imd, const glm::vec3& off, const glm::vec3& scl, const glm::mat4& uiProj, const glm::mat4& rootMat, float halfScrW, float halfScrH, int mx, int my, float& bestDepth, HullSurfaceHit& res)
    {
        if (!imd || imd->points.empty() || imd->polys.empty()) return;
        for (const auto& poly : imd->polys) {
            uint32_t i0 = poly.pindex[0], i1 = poly.pindex[1], i2 = poly.pindex[2];
            if (i0 >= imd->points.size() || i1 >= imd->points.size() || i2 >= imd->points.size()) continue;
            glm::vec3 v0(imd->points[i0].x * scl.x + off.x, imd->points[i0].y * scl.y + off.y, imd->points[i0].z * scl.z + off.z);
            glm::vec3 v1(imd->points[i1].x * scl.x + off.x, imd->points[i1].y * scl.y + off.y, imd->points[i1].z * scl.z + off.z);
            glm::vec3 v2(imd->points[i2].x * scl.x + off.x, imd->points[i2].y * scl.y + off.y, imd->points[i2].z * scl.z + off.z);
            glm::vec3 n = glm::cross(v1 - v0, v2 - v0);
            float len = glm::length(n); if (len < 1e-4f) continue; n /= len;
            if (n.y < 0.25f) continue;
            auto projPt = [&](const glm::vec3& p) -> glm::vec3 {
                glm::vec4 clip = uiProj * rootMat * glm::vec4(p.x, p.y, p.z, 1.0f);
                float invW = (std::fabs(clip.w) > 1e-4f) ? (1.0f / std::fabs(clip.w)) : 0.0f;
                return glm::vec3((clip.x * invW + 1.0f) * halfScrW, (1.0f - clip.y * invW) * halfScrH, std::fabs(clip.w));
            };
            glm::vec3 s0 = projPt(v0), s1 = projPt(v1), s2 = projPt(v2);
            float denom = (s1.y - s2.y) * (s0.x - s2.x) + (s2.x - s1.x) * (s0.y - s2.y);
            if (std::fabs(denom) < 1e-3f) continue;
            float fmx = static_cast<float>(mx), fmy = static_cast<float>(my);
            float a = ((s1.y - s2.y) * (fmx - s2.x) + (s2.x - s1.x) * (fmy - s2.y)) / denom;
            float b = ((s2.y - s0.y) * (fmx - s2.x) + (s0.x - s2.x) * (fmy - s2.y)) / denom;
            float c = 1.0f - a - b;
            if (a >= -0.02f && b >= -0.02f && c >= -0.02f) {
                float depth = a * s0.z + b * s1.z + c * s2.z;
                if (depth < bestDepth) {
                    bestDepth = depth;
                    glm::vec3 hp = a * v0 + b * v1 + c * v2;
                    res.hit = true;
                    res.x = hp.x - n.x * 0.20f;
                    res.y = (hp.y - off.y) - n.y * 0.20f;
                    res.z = (hp.z - off.z) - n.z * 0.20f;
                    res.pitch = std::max(-0.55f, std::min(0.55f, -std::atan2(n.z, n.y)));
                    res.roll = std::max(-0.55f, std::min(0.55f, -std::atan2(n.x, n.y)));
                }
            }
        }
    }
    HullSurfaceHit raycastBodyAtScreen(const SuperHeavyBlueprint& u, const glm::mat4& rootMat, int cx, int baseCy, int mx, int my)
    {
        HullSurfaceHit res;
        {
            int u6Base = findBodyIndexDirect("BodyUltra6");
            if (u6Base >= 0) {
                struct U6V { const char* id; const char* name; const char* pie; unsigned hp; int kin; int heat; };
                const U6V vs[] = {
                    { "BodyUltra6Trk", "*Leviathan 6T (Tracked)*",    "drhbod_ultra6_trk.pie", 2950, 62, 55 },
                    { "BodyUltra6Htr", "*Leviathan 6T (Half-Track)*", "drhbod_ultra6_htr.pie", 2750, 58, 50 },
                    { "BodyUltra6Hov", "*Leviathan 6T (Hover)*",      "drhbod_ultra6_hov.pie", 2450, 50, 46 }
                };
                for (const auto& v : vs) {
                    int ex = findBodyIndexDirect(v.id);
                    iIMDBaseShape* im = modelGet(WzString::fromUtf8(v.pie));
                    if (!im) im = modelGet(WzString::fromUtf8(v.pie));
                    if (ex < 0) {
                        BODY_STATS cp = asBodyStats[u6Base];
                        cp.id = WzString::fromUtf8(v.id); cp.name = WzString::fromUtf8(v.name);
                        cp.ref = STAT_BODY + asBodyStats.size(); cp.pIMD = im;
                        cp.base.hitpoints = v.hp; cp.base.armour = v.kin; cp.base.thermal = v.heat;
                        for (int j = 0; j < MAX_PLAYERS; ++j) cp.upgrade[j] = cp.base;
                        asBodyStats.push_back(std::move(cp));
                    } else if (!asBodyStats[ex].pIMD) {
                        asBodyStats[ex].pIMD = im;
                    }
                }
            }
        }
        
        int bIdx = findBodyIndexDirect(u.bodyId); ensureLeviathanBodyIMD(bIdx, u.bodyId);
        const iIMDShape* imd = (bIdx >= 0 && asBodyStats[bIdx].pIMD) ? asBodyStats[bIdx].pIMD->displayModel() : nullptr;
        if (!imd || imd->points.empty() || imd->polys.empty()) return res;
        pie_SetGeometricOffset(cx, baseCy);
        glm::mat4 uiProj = pie_UIPerspectiveGet();
        pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
        float halfScrW = static_cast<float>(pie_GetVideoBufferWidth()) * 0.5f;
        float halfScrH = static_cast<float>(pie_GetVideoBufferHeight()) * 0.5f;
        float bestDepth = 1e9f; testMeshTrianglesAtScreen(imd, glm::vec3(0.f, u.bodyOffsetY, u.bodyOffsetZ), glm::vec3(u.bodyScaleX, u.bodyScaleY, u.bodyScaleZ), uiProj, rootMat, halfScrW, halfScrH, mx, my, bestDepth, res); for (int h = 0; h < std::min(4, u.numExtraHulls); ++h) { const auto& eh = u.extraHulls[h]; int eIdx = findBodyIndexDirect(eh.bodyId); if (eIdx >= 0 && asBodyStats[eIdx].pIMD) { HullSurfaceHit sub; testMeshTrianglesAtScreen(asBodyStats[eIdx].pIMD->displayModel(), glm::vec3(eh.offX, u.bodyOffsetY + eh.offY, u.bodyOffsetZ + eh.offZ), glm::vec3(eh.scaleX, eh.scaleY, eh.scaleZ), uiProj, rootMat, halfScrW, halfScrH, mx, my, bestDepth, sub); if (sub.hit) { res = sub; res.y += eh.offY; res.z += eh.offZ; } } } return res; if (false) {
        for (const auto& poly : imd->polys) {
            uint32_t i0 = poly.pindex[0], i1 = poly.pindex[1], i2 = poly.pindex[2];
            if (i0 >= imd->points.size() || i1 >= imd->points.size() || i2 >= imd->points.size()) continue;
            glm::vec3 v0(imd->points[i0].x * u.bodyScaleX, imd->points[i0].y * u.bodyScaleY, imd->points[i0].z * u.bodyScaleZ);
            glm::vec3 v1(imd->points[i1].x * u.bodyScaleX, imd->points[i1].y * u.bodyScaleY, imd->points[i1].z * u.bodyScaleZ);
            glm::vec3 v2(imd->points[i2].x * u.bodyScaleX, imd->points[i2].y * u.bodyScaleY, imd->points[i2].z * u.bodyScaleZ);
            glm::vec3 n = glm::cross(v1 - v0, v2 - v0);
            float len = glm::length(n);
            if (len < 1e-4f) continue;
            n /= len;
            if (pendingPlacementKind != 1 && n.y < 0.45f) continue; if (pendingPlacementKind == 1 && n.y < -0.35f) continue;
            auto projPt = [&](const glm::vec3& p) -> glm::vec3 {
                glm::vec4 clip = uiProj * rootMat * glm::vec4(p.x, p.y + u.bodyOffsetY, p.z + u.bodyOffsetZ, 1.0f);
                float invW = (std::fabs(clip.w) > 1e-4f) ? (1.0f / std::fabs(clip.w)) : 0.0f;
                return glm::vec3((clip.x * invW + 1.0f) * halfScrW, (1.0f - clip.y * invW) * halfScrH, std::fabs(clip.w));
            };
            glm::vec3 s0 = projPt(v0), s1 = projPt(v1), s2 = projPt(v2);
            float denom = (s1.y - s2.y) * (s0.x - s2.x) + (s2.x - s1.x) * (s0.y - s2.y);
            if (std::fabs(denom) < 1e-3f) continue;
            float fmx = static_cast<float>(mx), fmy = static_cast<float>(my);
            float a = ((s1.y - s2.y) * (fmx - s2.x) + (s2.x - s1.x) * (fmy - s2.y)) / denom;
            float b = ((s2.y - s0.y) * (fmx - s2.x) + (s0.x - s2.x) * (fmy - s2.y)) / denom;
            float c = 1.0f - a - b;
            if (a >= -0.02f && b >= -0.02f && c >= -0.02f) {
                float depth = a * s0.z + b * s1.z + c * s2.z;
                if (depth < bestDepth) {
                    bestDepth = depth;
                    glm::vec3 hp = a * v0 + b * v1 + c * v2;
                    res.hit = true;
                    res.x = hp.x - n.x * 0.25f;
                    res.y = hp.y - n.y * 0.25f;
                    res.z = hp.z - n.z * 0.25f;
                    res.pitch = std::max(-0.55f, std::min(0.55f, -std::atan2(n.z, n.y)));
                    res.roll = std::max(-0.55f, std::min(0.55f, -std::atan2(n.x, n.y)));
                }
            }
        }
        } return res;
    }
    void resyncAttachedTurretsToHull(SuperHeavyBlueprint&)
    {
        // Keep placed turrets locked at their exact placed (snapX, snapY, snapZ) coordinates!
    }
    auto getSmartPropSideMask = [](const SuperHeavyBlueprint& bp, float px, float pz, int propIdx) -> int {
        if (propIdx >= 0 && asPropulsionStats[propIdx].propulsionType == PROPULSION_TYPE_HOVER) return 3;
        bool hasLeftNeighbor = false, hasRightNeighbor = false;
        auto checkNeighbor = [&](float ox, float oz) {
            if (std::fabs(oz - pz) < 26.0f * bp.bodyScaleZ) {
                if (ox < px - 6.0f && px - ox < 52.0f * bp.bodyScaleX) hasLeftNeighbor = true;
                if (ox > px + 6.0f && ox - px < 52.0f * bp.bodyScaleX) hasRightNeighbor = true;
            }
        };
        if (std::hypot(px, pz) > 2.0f) checkNeighbor(0.0f, 0.0f);
        for (int h = 0; h < std::min(4, bp.numExtraHulls); ++h) {
            if (std::hypot(bp.extraHulls[h].offX - px, bp.extraHulls[h].offZ - pz) > 2.0f)
                checkNeighbor(bp.extraHulls[h].offX, bp.extraHulls[h].offZ);
        }
        int mask = 3;
        if (hasLeftNeighbor) mask &= ~2;
        if (hasRightNeighbor) mask &= ~1;
        return (mask == 0) ? 3 : mask;
    };
    void draw3DPreview(const SuperHeavyBlueprint& u, int cx, int cy, int boxW, int boxH) {
        if (pickerMode == 0 && mouseDown(MOUSE_RMB)) {
            int mx = mouseX(), my = mouseY();
            if (!isDraggingView && mx >= cx - boxW / 2 && mx <= cx + boxW / 2 && my >= cy - boxH / 2 && my <= cy + boxH / 2) { isDraggingView = true; lastDragX = mx; lastDragY = my; }
            if (isDraggingView) { autoSpin = false; previewYaw = std::fmod(previewYaw + (mx - lastDragX) * 0.65f + 360.0f, 360.0f); previewPitch = std::max(-75.0f, std::min(-8.0f, previewPitch + (my - lastDragY) * 0.55f)); lastDragX = mx; lastDragY = my; }
        } else { isDraggingView = false; }
        pie_UniTransBoxFill(cx - boxW / 2, cy - boxH / 2, cx + boxW / 2, cy + boxH / 2, pal_RGBA(8, 14, 24, 248));
        for (int gx = cx - boxW / 2 + 36; gx < cx + boxW / 2; gx += 36) iV_Line(gx, cy - boxH / 2 + 28, gx, cy + boxH / 2 - 44, pal_RGBA(22, 46, 74, 110));
        for (int gy = cy - boxH / 2 + 36; gy < cy + boxH / 2 - 44; gy += 36) iV_Line(cx - boxW / 2 + 12, gy, cx + boxW / 2 - 12, gy, pal_RGBA(22, 46, 74, 110));
        iV_Box(cx - boxW / 2, cy - boxH / 2, cx + boxW / 2, cy + boxH / 2, pal_RGBA(70, 175, 255, 255));
        if (autoSpin) previewYaw = std::fmod(previewYaw + 0.55f, 360.0f);
        for (int g = -4; g <= 4; ++g) iV_Line(cx + g * 28, cy + boxH / 2 - 42, cx + g * 36, cy + boxH / 2 - 12, pal_RGBA(35, 95, 140, 160));
        if (u.bodyId.empty() && u.propId.empty()) { iV_SetTextColour(pal_RGBA(150, 205, 255, 240)); iV_DrawText("EMPTY WORKSPACE - CLICK [SELECT CHASSIS] & [SELECT PROPULSION] ON LEFT", cx - 220, cy, font_regular); return; }
        int baseCy = cy + 24;
        {
            int u6Base = findBodyIndexDirect("BodyUltra6");
            if (u6Base >= 0) {
                struct U6V { const char* id; const char* name; const char* pie; unsigned hp; int kin; int heat; };
                const U6V vs[] = {
                    { "BodyUltra6Trk", "*Leviathan 6T (Tracked)*",    "drhbod_ultra6_trk.pie", 2950, 62, 55 },
                    { "BodyUltra6Htr", "*Leviathan 6T (Half-Track)*", "drhbod_ultra6_htr.pie", 2750, 58, 50 },
                    { "BodyUltra6Hov", "*Leviathan 6T (Hover)*",      "drhbod_ultra6_hov.pie", 2450, 50, 46 }
                };
                for (const auto& v : vs) {
                    int ex = findBodyIndexDirect(v.id);
                    iIMDBaseShape* im = modelGet(WzString::fromUtf8(v.pie));
                    if (!im) im = modelGet(WzString::fromUtf8(v.pie));
                    if (ex < 0) {
                        BODY_STATS cp = asBodyStats[u6Base];
                        cp.id = WzString::fromUtf8(v.id); cp.name = WzString::fromUtf8(v.name);
                        cp.ref = STAT_BODY + asBodyStats.size(); cp.pIMD = im;
                        cp.base.hitpoints = v.hp; cp.base.armour = v.kin; cp.base.thermal = v.heat;
                        for (int j = 0; j < MAX_PLAYERS; ++j) cp.upgrade[j] = cp.base;
                        asBodyStats.push_back(std::move(cp));
                    } else if (!asBodyStats[ex].pIMD) {
                        asBodyStats[ex].pIMD = im;
                    }
                }
            }
        }
        
        int bIdx = findBodyIndexDirect(u.bodyId); ensureLeviathanBodyIMD(bIdx, u.bodyId);
        int pIdx = u.propId.empty() ? -1 : getCompFromID(COMP_PROPULSION, WzString::fromUtf8(u.propId));
        pie_Begin3DScene(); pie_SetGeometricOffset(cx, baseCy);
        float sc = (DROID_BUT_SCALE * previewZoom * 1.65f) / 100.0f;
        glm::mat4 rootMat = glm::translate(glm::vec3(0.f, 0.f, 680.f)) * glm::rotate(previewPitch * 3.14159265f / 180.f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(previewYaw * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3(sc));
        auto drawPart3D = [&](const iIMDBaseShape* baseSh, const glm::mat4& mat) { if (!baseSh) return; for (const iIMDShape* imd = baseSh->displayModel(); imd != nullptr; imd = imd->next.get()) pie_Draw3DButton(imd, imd->getTeamColourForModel(getPlayerColour(0)), mat, glm::mat4(1.f)); };
        auto drawSymmetricProp = [&](int propIdx, const std::string& pidStr, float flankDist, float zOff) {
                if (propIdx < 0) return;
                float sx = (u.bodyId == "BodyUltra6") ? 1.85f : u.propScaleX;
                float sy = (u.bodyId == "BodyUltra6") ? 1.45f : u.propScaleY;
                float sz = (u.bodyId == "BodyUltra6") ? 3.10f : u.propScaleZ;
                if (pidStr == "hover01" || flankDist <= 0.0f) {
                    glm::mat4 hMat = rootMat * glm::translate(glm::vec3(0.f, (pidStr == "hover01") ? -4.0f : u.propOffsetY, zOff)) * glm::scale(glm::vec3(sx, sy, sz));
                    if (bIdx >= 0 && !asBodyStats[bIdx].ppIMDList.empty()) {
                        drawPart3D(asBodyStats[bIdx].ppIMDList[propIdx * NUM_PROP_SIDES + LEFT_PROP], hMat);
                        drawPart3D(asBodyStats[bIdx].ppIMDList[propIdx * NUM_PROP_SIDES + RIGHT_PROP], hMat);
                    } else { drawPart3D(asPropulsionStats[propIdx].pIMD, hMat); }
                    return;
                }
                if (bIdx >= 0 && !asBodyStats[bIdx].ppIMDList.empty()) {
                    const iIMDBaseShape* shL = asBodyStats[bIdx].ppIMDList[propIdx * NUM_PROP_SIDES + LEFT_PROP];
                    const iIMDBaseShape* shR = asBodyStats[bIdx].ppIMDList[propIdx * NUM_PROP_SIDES + RIGHT_PROP];
                    float pSx = (u.bodyId == "BodyUltra6") ? 3.15f : sx;
                    auto makeCenteredPropMat = [&](const iIMDBaseShape* sh, float xShift) -> glm::mat4 {
                        float minZ = 1e9f, maxZ = -1e9f;
                        if (sh) {
                            for (const iIMDShape* imd = sh->displayModel(); imd != nullptr; imd = imd->next.get()) {
                                for (const auto& pt : imd->points) { minZ = std::min(minZ, pt.z); maxZ = std::max(maxZ, pt.z); }
                            }
                        }
                        float midZ = (minZ <= maxZ) ? ((minZ + maxZ) * 0.5f * sz) : 0.0f;
                        return rootMat * glm::translate(glm::vec3(xShift, -6.0f, zOff - midZ)) * glm::scale(glm::vec3(pSx, sy, sz));
                    };
                    if (shL == shR) {
                        drawPart3D(shL, makeCenteredPropMat(shL, 0.0f));
                    } else {
                        drawPart3D(shL, makeCenteredPropMat(shL, -28.0f));
                        drawPart3D(shR, makeCenteredPropMat(shR,  28.0f));
                    }
                } else {
                    drawPart3D(asPropulsionStats[propIdx].pIMD, rootMat * glm::translate(glm::vec3(0.f, -6.0f, zOff)) * glm::scale(glm::vec3(sx, sy, sz)));
                }
            };
            
        if (pIdx >= 0 && u.bodyId.rfind("BodyUltra6", 0) != 0) {
            glm::mat4 pMat = rootMat * glm::translate(glm::vec3(0.f, u.propOffsetY, u.propOffsetZ)) * glm::scale(glm::vec3(u.propScaleX, u.propScaleY, u.propScaleZ));
            if (u.bodyId.rfind("BodyUltra6", 0) == 0 || u.propOffsetY > 1.0f) {
                drawSymmetricProp(pIdx, u.propId, (u.propId == "hover01") ? 0.0f : ((u.propOffsetY > 1.0f) ? u.propOffsetY : 82.0f), (u.bodyId == "BodyUltra6") ? -4.0f : u.propOffsetZ);
            } else if (bIdx >= 0 && !asBodyStats[bIdx].ppIMDList.empty()) {
                int pMask = getSmartPropSideMask(u, 0.0f, 0.0f, pIdx);
                if (pMask & 1) drawPart3D(asBodyStats[bIdx].ppIMDList[pIdx * NUM_PROP_SIDES + LEFT_PROP], pMat);
                if (pMask & 2) drawPart3D(asBodyStats[bIdx].ppIMDList[pIdx * NUM_PROP_SIDES + RIGHT_PROP], pMat);
            } else { drawPart3D(asPropulsionStats[pIdx].pIMD, pMat); }
        }
        if (bIdx >= 0) {
            drawPart3D(asBodyStats[bIdx].pIMD, rootMat * glm::translate(glm::vec3(0.f, u.bodyOffsetY, u.bodyOffsetZ)) * glm::scale(glm::vec3(u.bodyScaleX, u.bodyScaleY, u.bodyScaleZ)));
            for (int h = 0; h < std::min(4, u.numExtraHulls); ++h) {
                float jx = u.extraHulls[h].offX * 0.5f, jy = u.bodyOffsetY + u.extraHulls[h].offY * 0.5f, jz = u.bodyOffsetZ + u.extraHulls[h].offZ * 0.5f;
                float bw = std::max<float>(0.65f, std::fabs(u.extraHulls[h].offX) / 22.0f);
                float bl = std::max<float>(0.65f, std::fabs(u.extraHulls[h].offZ) / 26.0f);
                glm::mat4 jointMat = rootMat * glm::translate(glm::vec3(jx, jy - 0.35f, jz)) * glm::scale(glm::vec3(bw * u.bodyScaleX, 0.62f * u.bodyScaleY, bl * u.bodyScaleZ));
                drawPart3D(asBodyStats[bIdx].pIMD, jointMat);
            }
        }
        for (int h = 0; h < std::min(4, u.numExtraHulls); ++h) {
            int hbIdx = findBodyIndexDirect(u.extraHulls[h].bodyId);
            if (hbIdx >= 0) {
                glm::mat4 hMat = rootMat * glm::translate(glm::vec3(u.extraHulls[h].offX, u.bodyOffsetY + u.extraHulls[h].offY, u.bodyOffsetZ + u.extraHulls[h].offZ)) * glm::rotate(u.extraHulls[h].yaw * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3(u.extraHulls[h].scaleX, u.extraHulls[h].scaleY, u.extraHulls[h].scaleZ));
                drawPart3D(asBodyStats[hbIdx].pIMD, hMat);
            }
        }
        for (int ep = 0; ep < std::min(4, u.numExtraProps); ++ep) {
            int epIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(u.extraProps[ep].propId));
            if (epIdx >= 0) {
                glm::mat4 epMat = rootMat * glm::translate(glm::vec3(u.extraProps[ep].offX, u.propOffsetY + u.extraProps[ep].offY + 0.16f * (ep + 1), u.propOffsetZ + u.extraProps[ep].offZ)) * glm::scale(glm::vec3(u.extraProps[ep].scaleX, u.extraProps[ep].scaleY, u.extraProps[ep].scaleZ));
                if (bIdx >= 0 && !asBodyStats[bIdx].ppIMDList.empty()) { drawPart3D(asBodyStats[bIdx].ppIMDList[epIdx * NUM_PROP_SIDES + LEFT_PROP], epMat); drawPart3D(asBodyStats[bIdx].ppIMDList[epIdx * NUM_PROP_SIDES + RIGHT_PROP], epMat); }
                else { drawPart3D(asPropulsionStats[epIdx].pIMD, epMat); }
            }
        }
        for (int t = 0; t < std::min(12, u.numTurrets); ++t) { WzString wid = WzString::fromUtf8(u.turrets[t].weaponId); glm::mat4 tMat = rootMat * glm::translate(glm::vec3(u.turrets[t].snapX, u.bodyOffsetY + u.turrets[t].snapY, u.bodyOffsetZ + u.turrets[t].snapZ)) * glm::rotate(u.turrets[t].pitch, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(u.turrets[t].roll, glm::vec3(0.f, 0.f, 1.f)) * glm::scale(glm::vec3(u.turrets[t].scale * getMainGunChassisScale(bIdx, u.turrets[t].weaponId))); int wIdx = getCompFromID(COMP_WEAPON, wid); if (wIdx >= 0) { drawPart3D(asWeaponStats[wIdx].pMountGraphic, tMat); drawPart3D(asWeaponStats[wIdx].pIMD, tMat); } else if ((wIdx = getCompFromID(COMP_SENSOR, wid)) >= 0) { drawPart3D(asSensorStats[wIdx].pMountGraphic, tMat); drawPart3D(asSensorStats[wIdx].pIMD, tMat); } else if ((wIdx = getCompFromID(COMP_REPAIRUNIT, wid)) >= 0) { drawPart3D(asRepairStats[wIdx].pMountGraphic, tMat); drawPart3D(asRepairStats[wIdx].pIMD, tMat); } else if ((wIdx = getCompFromID(COMP_CONSTRUCT, wid)) >= 0) { drawPart3D(asConstructStats[wIdx].pMountGraphic, tMat); drawPart3D(asConstructStats[wIdx].pIMD, tMat); } else if ((wIdx = getCompFromID(COMP_ECM, wid)) >= 0) { drawPart3D(asECMStats[wIdx].pMountGraphic, tMat); drawPart3D(asECMStats[wIdx].pIMD, tMat); } else if ((wIdx = getCompFromID(COMP_BRAIN, wid)) >= 0 && asBrainStats[wIdx].psWeaponStat) { drawPart3D(asBrainStats[wIdx].psWeaponStat->pMountGraphic, tMat); drawPart3D(asBrainStats[wIdx].psWeaponStat->pIMD, tMat); } }
        pie_BeginInterface(); pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
        lastHoverHit = HullSurfaceHit();
                if (pickerMode == 0 && (!pendingHullId.empty() || !pendingPropId.empty())) {
            int curMx = mouseX(), curMy = mouseY();
            if (curMx >= cx - boxW / 2 && curMx <= cx + boxW / 2 && curMy >= cy - boxH / 2 && curMy <= cy + boxH / 2) {
                lastHoverHit = raycastBodyAtScreen(u, rootMat, cx, baseCy, curMx, curMy);
                if (lastHoverHit.hit) clickBoxes.push_back({ !pendingHullId.empty() ? 551 : 552, cx - boxW / 2, cy - boxH / 2, boxW, boxH });
            }
            pie_Begin3DScene();
            if (!pendingHullId.empty()) {
                int hi = findBodyIndexDirect(pendingHullId);
                if (hi >= 0) {
                    if (lastHoverHit.hit) {
                        pie_SetGeometricOffset(cx, baseCy);
                        glm::mat4 gMat = rootMat * glm::translate(glm::vec3(lastHoverHit.x, u.bodyOffsetY + lastHoverHit.y, u.bodyOffsetZ + lastHoverHit.z)) * glm::scale(glm::vec3(u.bodyScaleX, u.bodyScaleY, u.bodyScaleZ));
                        drawPart3D(asBodyStats[hi].pIMD, gMat);
                    } else {
                        pie_SetGeometricOffset(curMx, curMy);
                        glm::mat4 cMat = glm::translate(glm::vec3(0.f, 0.f, 680.f)) * glm::rotate(-0.45f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(previewYaw * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3((DROID_BUT_SCALE * 1.45f) / 100.0f));
                        drawPart3D(asBodyStats[hi].pIMD, cMat);
                    }
                }
            } else if (!pendingPropId.empty()) {
                int pi = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(pendingPropId));
                if (pi >= 0) {
                    if (lastHoverHit.hit) {
                        pie_SetGeometricOffset(cx, baseCy);
                        glm::mat4 gMat = rootMat * glm::translate(glm::vec3(lastHoverHit.x, u.propOffsetY, u.propOffsetZ + lastHoverHit.z)) * glm::scale(glm::vec3(u.propScaleX, u.propScaleY, u.propScaleZ));
                        if (bIdx >= 0 && !asBodyStats[bIdx].ppIMDList.empty()) { drawPart3D(asBodyStats[bIdx].ppIMDList[pi * NUM_PROP_SIDES + LEFT_PROP], gMat); drawPart3D(asBodyStats[bIdx].ppIMDList[pi * NUM_PROP_SIDES + RIGHT_PROP], gMat); } else drawPart3D(asPropulsionStats[pi].pIMD, gMat);
                    } else {
                        pie_SetGeometricOffset(curMx, curMy);
                        glm::mat4 cMat = glm::translate(glm::vec3(0.f, 0.f, 680.f)) * glm::rotate(-0.45f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(previewYaw * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3((DROID_BUT_SCALE * 1.45f) / 100.0f));
                        drawPart3D(asPropulsionStats[pi].pIMD, cMat);
                    }
                }
            }
            pie_BeginInterface(); pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
        }
        if (pickerMode == 0) {
            int curMx = mouseX(), curMy = mouseY();
            if (curMx >= cx - boxW / 2 && curMx <= cx + boxW / 2 && curMy >= cy - boxH / 2 && curMy <= cy + boxH / 2) {
                lastHoverHit = raycastBodyAtScreen(u, rootMat, cx, baseCy, curMx, curMy);
                if (pendingPlacementKind == 2 || (!lastHoverHit.hit && pendingPlacementKind == 1)) {
                    float yawRad = previewYaw * 3.14159265f / 180.0f;
                    float dx = static_cast<float>(curMx - cx) / (2.4f * previewZoom);
                    float dz = static_cast<float>(baseCy - curMy) / (2.4f * previewZoom);
                    float rx = dx * std::cos(yawRad) - dz * std::sin(yawRad);
                    float rz = dx * std::sin(yawRad) + dz * std::cos(yawRad);
                    float limX = (u.bodyId == "BodyUltra6") ? 140.0f : (18.0f * u.bodyScaleX), limZ = (u.bodyId == "BodyUltra6") ? 140.0f : (22.0f * u.bodyScaleZ);
                    if (std::fabs(rx) <= limX * 1.6f && std::fabs(rz) <= limZ * 1.6f) {
                        lastHoverHit.hit = true;
                        lastHoverHit.x = std::max(-limX, std::min(limX, rx));
                        lastHoverHit.y = 0.0f;
                        lastHoverHit.z = std::max(-limZ, std::min(limZ, rz));
                    }
                }
                if (lastHoverHit.hit) clickBoxes.push_back({ 550, cx - boxW / 2, cy - boxH / 2, boxW, boxH });
            }
            WzString pwid = WzString::fromUtf8(pendingPlacementWeaponId);
            auto drawHeldTurret = [&](const glm::mat4& gMat, int gCx, int gCy) {
                pie_Begin3DScene(); pie_SetGeometricOffset(gCx, gCy);
                if (pendingPlacementKind == 1) {
                    int hb = getCompFromID(COMP_BODY, pwid);
                    if (hb >= 0) drawPart3D(asBodyStats[hb].pIMD, glm::rotate(gMat, pendingHullYaw * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)));
                } else if (pendingPlacementKind == 2) {
                    int ep = getCompFromID(COMP_PROPULSION, pwid);
                    if (ep >= 0) {
                        float minFlank = (u.bodyId == "BodyUltra6") ? 64.0f : 14.0f;
                        float maxFlank = (u.bodyId == "BodyUltra6") ? 104.0f : 38.0f;
                        float flankDist = (pendingPlacementWeaponId == "hover01") ? 0.0f : std::max(minFlank, std::min(maxFlank, std::fabs(lastHoverHit.x)));
                        drawSymmetricProp(ep, pendingPlacementWeaponId, flankDist, (u.bodyId == "BodyUltra6") ? -4.0f : lastHoverHit.z);
                    }
                } else {
                    int wi = getCompFromID(COMP_WEAPON, pwid);
                    if (wi >= 0) { drawPart3D(asWeaponStats[wi].pMountGraphic, gMat); drawPart3D(asWeaponStats[wi].pIMD, gMat); }
                    else if ((wi = getCompFromID(COMP_SENSOR, pwid)) >= 0) { drawPart3D(asSensorStats[wi].pMountGraphic, gMat); drawPart3D(asSensorStats[wi].pIMD, gMat); }
                    else if ((wi = getCompFromID(COMP_REPAIRUNIT, pwid)) >= 0) { drawPart3D(asRepairStats[wi].pMountGraphic, gMat); drawPart3D(asRepairStats[wi].pIMD, gMat); }
                    else if ((wi = getCompFromID(COMP_CONSTRUCT, pwid)) >= 0) { drawPart3D(asConstructStats[wi].pMountGraphic, gMat); drawPart3D(asConstructStats[wi].pIMD, gMat); }
                    else if ((wi = getCompFromID(COMP_ECM, pwid)) >= 0) { drawPart3D(asECMStats[wi].pMountGraphic, gMat); drawPart3D(asECMStats[wi].pIMD, gMat); }
                    else if ((wi = getCompFromID(COMP_BRAIN, pwid)) >= 0 && asBrainStats[wi].psWeaponStat) { drawPart3D(asBrainStats[wi].psWeaponStat->pMountGraphic, gMat); drawPart3D(asBrainStats[wi].psWeaponStat->pIMD, gMat); }
                }
                pie_BeginInterface(); pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
            };
            if (lastHoverHit.hit) {
                float gx = lastHoverHit.x, gy = lastHoverHit.y, gz = lastHoverHit.z;
                auto computeSubHullOffset = [&](float rawX, float rawY, float rawZ) -> glm::vec3 {
                    struct HullBox { float cx, cy, cz, hw, hl, th; };
                    std::vector<HullBox> existing;
                    float pHalfW = 12.0f * u.bodyScaleX, pHalfL = 18.0f * u.bodyScaleZ, pTopY = 12.0f * u.bodyScaleY;
                    if (bIdx >= 0 && asBodyStats[bIdx].pIMD && asBodyStats[bIdx].pIMD->displayModel()) {
                        const auto* m = asBodyStats[bIdx].pIMD->displayModel();
                        pHalfW = std::max<float>(8.0f, float(m->max.x - m->min.x) * 0.5f) * u.bodyScaleX;
                        pHalfL = std::max<float>(10.0f, float(m->max.z - m->min.z) * 0.5f) * u.bodyScaleZ;
                        pTopY = std::max<float>(6.0f, float(m->max.y - m->min.y)) * u.bodyScaleY;
                    }
                    if (pIdx >= 0 && u.bodyId.rfind("BodyUltra6", 0) != 0) {
                        auto expandProp = [&](const iIMDBaseShape* sh) {
                            if (!sh || !sh->displayModel()) return;
                            const auto* pm = sh->displayModel();
                            pHalfW = std::max<float>(pHalfW, std::max<float>(std::fabs(float(pm->max.x)), std::fabs(float(pm->min.x))) * u.propScaleX);
                        };
                        if (bIdx >= 0 && !asBodyStats[bIdx].ppIMDList.empty()) {
                            expandProp(asBodyStats[bIdx].ppIMDList[pIdx * NUM_PROP_SIDES + LEFT_PROP]);
                            expandProp(asBodyStats[bIdx].ppIMDList[pIdx * NUM_PROP_SIDES + RIGHT_PROP]);
                        } else { expandProp(asPropulsionStats[pIdx].pIMD); }
                    }
                    existing.push_back({ 0.0f, 0.0f, 0.0f, pHalfW, pHalfL, pTopY });
                    for (int h = 0; h < std::min(4, u.numExtraHulls); ++h) {
                        const auto& eh = u.extraHulls[h];
                        float ehw = 12.0f * eh.scaleX, ehl = 18.0f * eh.scaleZ, eth = 12.0f * eh.scaleY;
                        int eb = findBodyIndexDirect(eh.bodyId);
                        if (eb >= 0 && asBodyStats[eb].pIMD && asBodyStats[eb].pIMD->displayModel()) {
                            const auto* em = asBodyStats[eb].pIMD->displayModel();
                            float w0 = std::max<float>(8.0f, float(em->max.x - em->min.x) * 0.5f) * eh.scaleX;
                            float l0 = std::max<float>(10.0f, float(em->max.z - em->min.z) * 0.5f) * eh.scaleZ;
                            float erad = eh.yaw * 3.14159265f / 180.0f;
                            ehw = std::fabs(w0 * std::cos(erad)) + std::fabs(l0 * std::sin(erad));
                            ehl = std::fabs(w0 * std::sin(erad)) + std::fabs(l0 * std::cos(erad));
                            eth = std::max<float>(6.0f, float(em->max.y - em->min.y)) * eh.scaleY;
                        }
                        existing.push_back({ eh.offX, eh.offY, eh.offZ, ehw, ehl, eth });
                    }
                    float sHalfW = pHalfW, sHalfL = pHalfL;
                    int hb = findBodyIndexDirect(pendingPlacementWeaponId);
                    if (hb >= 0 && asBodyStats[hb].pIMD && asBodyStats[hb].pIMD->displayModel()) {
                        const auto* sm = asBodyStats[hb].pIMD->displayModel();
                        float w0 = std::max<float>(8.0f, float(sm->max.x - sm->min.x) * 0.5f) * u.bodyScaleX;
                        float l0 = std::max<float>(10.0f, float(sm->max.z - sm->min.z) * 0.5f) * u.bodyScaleZ;
                        float rad = pendingHullYaw * 3.14159265f / 180.0f;
                        sHalfW = std::fabs(w0 * std::cos(rad)) + std::fabs(l0 * std::sin(rad));
                        sHalfL = std::fabs(w0 * std::sin(rad)) + std::fabs(l0 * std::cos(rad));
                    }
                    int anchorIdx = 0; float bestDist = 1e9f;
                    for (int idx = 0; idx < static_cast<int>(existing.size()); ++idx) {
                        float d = std::hypot(rawX - existing[idx].cx, rawZ - existing[idx].cz);
                        if (d < bestDist) { bestDist = d; anchorIdx = idx; }
                    }
                    const auto& anc = existing[anchorIdx];
                    float lx = rawX - anc.cx, lz = rawZ - anc.cz;
                    float dl = std::hypot(lx, lz);
                    if (rawY > anc.cy + 6.0f && dl < anc.hw * 0.55f) return glm::vec3(anc.cx + lx * 0.4f, anc.cy + anc.th * 1.01f, anc.cz + lz * 0.4f);
                    float sepX = (anc.hw + sHalfW) * 1.03f, sepZ = (anc.hl + sHalfL) * 1.03f;
                    glm::vec3 cand(anc.cx, anc.cy + 0.08f * (u.numExtraHulls + 1), anc.cz);
                    bool sideSnap = std::fabs(lx / std::max<float>(1.0f, anc.hw)) >= std::fabs(lz / std::max<float>(1.0f, anc.hl));
                    if (sideSnap) {
                        cand.x = anc.cx + (lx >= 0.0f ? 1.0f : -1.0f) * sepX;
                        cand.z = anc.cz + std::max<float>(-anc.hl * 0.45f, std::min<float>(anc.hl * 0.45f, lz));
                    } else {
                        float bridgeX = anc.cx + std::max<float>(-anc.hw * 0.45f, std::min<float>(anc.hw * 0.45f, lx));
                        for (const auto& nb : existing) {
                            if (&nb != &anc && std::fabs(nb.cz - anc.cz) < 10.0f && std::fabs(nb.cx - anc.cx) > 8.0f) {
                                float midX = (anc.cx + nb.cx) * 0.5f;
                                if (std::fabs(rawX - midX) < (anc.hw + nb.hw) * 0.45f) { bridgeX = midX; break; }
                            }
                        }
                        cand.x = bridgeX;
                        cand.z = anc.cz + (lz >= 0.0f ? 1.0f : -1.0f) * sepZ;
                    }
                    for (int pass = 0; pass < 4; ++pass) {
                        for (const auto& box : existing) {
                            float reqX = (box.hw + sHalfW) * 0.69f, reqZ = (box.hl + sHalfL) * 0.73f;
                            if (std::fabs(cand.y - box.cy) < 6.0f && std::fabs(cand.x - box.cx) < reqX && std::fabs(cand.z - box.cz) < reqZ) {
                                if (sideSnap) cand.x = box.cx + (cand.x >= box.cx ? 1.0f : -1.0f) * reqX;
                                else cand.z = box.cz + (cand.z >= box.cz ? 1.0f : -1.0f) * reqZ;
                            }
                        }
                    }
                    return cand;
                };
                if (pendingPlacementKind == 1) {
                    glm::vec3 adj = computeSubHullOffset(gx, gy, gz);
                    gx = adj.x; gy = adj.y; gz = adj.z;
                } else if (pendingPlacementKind == 2) {
                    gy = u.propOffsetY - u.bodyOffsetY;
                    float bestD = std::hypot(gx, gz); float snapX = 0.0f, snapZ = 0.0f;
                    for (int h = 0; h < std::min(4, u.numExtraHulls); ++h) {
                        float d = std::hypot(gx - u.extraHulls[h].offX, gz - u.extraHulls[h].offZ);
                        if (d < bestD) { bestD = d; snapX = u.extraHulls[h].offX; snapZ = u.extraHulls[h].offZ; }
                    }
                    if (bestD < 26.0f * std::max<float>(u.bodyScaleX, u.bodyScaleZ)) { gx = snapX; gz = snapZ; }
                }
                glm::mat4 flushGhost = (pendingPlacementKind == 0)
                    ? (rootMat * glm::translate(glm::vec3(gx, u.bodyOffsetY + gy, u.bodyOffsetZ + gz)) * glm::rotate(lastHoverHit.pitch, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(lastHoverHit.roll, glm::vec3(0.f, 0.f, 1.f)) * glm::scale(glm::vec3(u.turrets[activeTurretSlot].scale)))
                    : (rootMat * glm::translate(glm::vec3(gx, u.bodyOffsetY + gy, u.bodyOffsetZ + gz)) * glm::scale(glm::vec3(u.bodyScaleX, u.bodyScaleY, u.bodyScaleZ)));
                lastGhostSnap = glm::vec3(gx, gy, gz); drawHeldTurret(flushGhost, cx, baseCy);
                pie_SetGeometricOffset(cx, baseCy);
                glm::mat4 uiProj = pie_UIPerspectiveGet();
                pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
                glm::vec4 clip = uiProj * rootMat * glm::vec4(gx, -(u.bodyOffsetY + gy), u.bodyOffsetZ + gz, 1.0f);
                float invW = (std::fabs(clip.w) > 1e-4f) ? (1.0f / clip.w) : 0.0f;
                int hxScr = static_cast<int>((clip.x * invW + 1.0f) * (pie_GetVideoBufferWidth() * 0.5f));
                int hyScr = static_cast<int>((1.0f - clip.y * invW) * (pie_GetVideoBufferHeight() * 0.5f));
                PIELIGHT retCol = pal_RGBA(95, 255, 195, 255);
                iV_Box(hxScr - 14, hyScr - 14, hxScr + 14, hyScr + 14, retCol);
                iV_Line(hxScr - 20, hyScr, hxScr + 20, hyScr, retCol);
                iV_Line(hxScr, hyScr - 20, hxScr, hyScr + 20, retCol);
                iV_SetTextColour(retCol);
                iV_DrawText(pendingPlacementKind == 1 ? "[LEFT-CLICK TO FUSE HULL]" : (pendingPlacementKind == 2 ? "[LEFT-CLICK TO MOUNT DRIVE]" : "[LEFT-CLICK TO MOUNT]"), hxScr + 18, hyScr + 4, font_regular);
            } else {
                glm::mat4 cursorGhost = glm::translate(glm::vec3(0.f, 0.f, 680.f)) * glm::rotate(-0.45f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(previewYaw * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3((DROID_BUT_SCALE * 1.65f) / 100.0f));
                drawHeldTurret(cursorGhost, curMx, curMy);
            }
        iV_SetTextColour(pal_RGBA(175, 220, 255, 240)); iV_DrawText("HOLD RIGHT-CLICK & DRAG TO ORBIT | PICK WEAPON & CLICK HULL SURFACE TO PLACE (RMB TO CANCEL)", cx - boxW / 2 + 12, cy - boxH / 2 + 18, font_regular);
    }
}
}
bool commandAvatarEditorMode = false; 
void usaSaveCommandAvatarBlueprint(const SuperHeavyBlueprint& av) { gCachedCommandAvatarBp = av; gCachedCommandAvatarLoaded = true;
    PHYSFS_mkdir("campaign");
    std::string json = "{\n  \"name\": \"" + av.name + "\",\n  \"bodyId\": \"" + av.bodyId + "\",\n  \"propId\": \"" + av.propId + "\",\n  \"hullVariant\": " + std::to_string(av.hullVariant) + ",\n  \"numTurrets\": " + std::to_string(av.numTurrets) + ",\n  \"turrets\": [\n";
    for (int t = 0; t < std::min(12, av.numTurrets); ++t) {
        json += "    { \"weaponId\": \"" + av.turrets[t].weaponId + "\", \"snapX\": " + std::to_string(av.turrets[t].snapX) + ", \"snapY\": " + std::to_string(av.turrets[t].snapY) + ", \"snapZ\": " + std::to_string(av.turrets[t].snapZ) + ", \"scale\": " + std::to_string(av.turrets[t].scale) + " }" + (t + 1 < std::min(12, av.numTurrets) ? ",\n" : "\n");
    }
    json += "  ]\n}\n";
    if (PHYSFS_File* f = PHYSFS_openWrite("campaign/command_avatar.json")) { PHYSFS_writeBytes(f, json.data(), json.size()); PHYSFS_close(f); }
    auto& gen = getUsaCampaignState().general; // keep loot slots intact
    gen.bodyId = av.bodyId;
    gen.propId = av.propId;
    gen.weapon1Id = (av.numTurrets >= 1) ? av.turrets[0].weaponId : "";
    gen.weapon2Id = (av.numTurrets >= 2) ? av.turrets[1].weaponId : "";
    getUsaCampaignState().saveToPhysfs();
}
std::string usaCycleCommandAvatar(int delta, int* outIdx, int* outTotal) {
    bool prevMode = commandAvatarEditorMode;
    commandAvatarEditorMode = true;
    usaLoadSuperHeavyBlueprints();
    commandAvatarEditorMode = prevMode;
    int total = std::min<int>(10, static_cast<int>(blueprints.size()));
    if (total <= 0) {
        SuperHeavyBlueprint cur;
        usaLoadCommandAvatarBlueprint(cur);
        if (outIdx) *outIdx = 0;
        if (outTotal) *outTotal = 1;
        return cur.name.empty() ? "Command Avatar" : cur.name;
    }
    SuperHeavyBlueprint cur;
    usaLoadCommandAvatarBlueprint(cur);
    int curIdx = 0;
    for (int i = 0; i < total; ++i) if (blueprints[i].name == cur.name) { curIdx = i; break; }
    if (delta != 0) {
        curIdx = (curIdx + delta + total) % total;
        SuperHeavyBlueprint chosen = blueprints[curIdx];
        if (chosen.bodyId.rfind("BodyUltra6", 0) != 0) chosen.bodyId = "BodyUltra6";
        if (chosen.propId.empty()) chosen.propId = "tracked01";
        usaSaveCommandAvatarBlueprint(chosen);
        getUsaCampaignState().general.bodyId = chosen.bodyId;
        getUsaCampaignState().general.propId = chosen.propId;
        getUsaCampaignState().saveToPhysfs();
    }
    if (outIdx) *outIdx = curIdx;
    if (outTotal) *outTotal = total;
    return blueprints[curIdx].name;
}
bool usaLoadCommandAvatarBlueprint(SuperHeavyBlueprint& outAv) {
    if (!PHYSFS_exists("campaign/command_avatar.json")) return false;
    PHYSFS_File* f = PHYSFS_openRead("campaign/command_avatar.json");
    if (!f) return false;
    PHYSFS_sint64 len = PHYSFS_fileLength(f);
    if (len <= 0) { PHYSFS_close(f); return false; }
    std::string buf(static_cast<size_t>(len), '\0');
    PHYSFS_readBytes(f, &buf[0], len);
    PHYSFS_close(f);
    auto getStr = [&](const std::string& key, size_t startPos = 0) -> std::string {
        size_t p = buf.find("\"" + key + "\"", startPos);
        if (p == std::string::npos) return "";
        size_t q1 = buf.find('"', buf.find(':', p) + 1);
        size_t q2 = (q1 != std::string::npos) ? buf.find('"', q1 + 1) : std::string::npos;
        return (q1 != std::string::npos && q2 != std::string::npos) ? buf.substr(q1 + 1, q2 - q1 - 1) : "";
    };
    auto getNum = [&](const std::string& key, size_t startPos = 0, float defVal = 0.0f) -> float {
        size_t p = buf.find("\"" + key + "\"", startPos);
        if (p == std::string::npos) return defVal;
        size_t c = buf.find(':', p);
        return (c != std::string::npos) ? std::strtof(buf.c_str() + c + 1, nullptr) : defVal;
    };
    std::string loadedName = getStr("name"); outAv.name = loadedName.empty() ? "Command Avatar" : loadedName;
    std::string loadedBid = getStr("bodyId");
    outAv.bodyId = (loadedBid.rfind("BodyUltra6", 0) == 0 || loadedBid == "Body10MBT" || loadedBid == "Body11ABT" || loadedBid == "Body14SUP" || loadedBid == "Body14SUPMk2") ? loadedBid : "BodyUltra6";
    std::string pid = getStr("propId");
    if (!pid.empty()) outAv.propId = pid;
    int hv = static_cast<int>(getNum("hullVariant", 0, 1.0f));
    applyHullVariantLayout(outAv, hv); if (outAv.bodyId.rfind("BodyUltra6", 0) == 0) { outAv.bodyScaleX = 1.0f; outAv.bodyScaleY = 1.0f; outAv.bodyScaleZ = 1.0f; outAv.bodyOffsetY = 0.0f; outAv.bodyOffsetZ = 0.0f; }
    int nt = std::min(12, std::max(1, static_cast<int>(getNum("numTurrets", 0, 2.0f))));
    outAv.numTurrets = nt;
    size_t scanPos = buf.find("\"turrets\"");
    for (int t = 0; t < nt && scanPos != std::string::npos; ++t) {
        size_t wp = buf.find("\"weaponId\"", scanPos);
        if (wp == std::string::npos) break;
        outAv.turrets[t].weaponId = getStr("weaponId", wp);
        outAv.turrets[t].snapX = getNum("snapX", wp, outAv.turrets[t].snapX);
        outAv.turrets[t].snapY = getNum("snapY", wp, outAv.turrets[t].snapY);
        outAv.turrets[t].snapZ = getNum("snapZ", wp, outAv.turrets[t].snapZ);
        outAv.turrets[t].scale = getNum("scale", wp, 1.0f);
        scanPos = wp + 10;
    }
    snapLeviathanTurretsToDeck(outAv, false);
    return true;
}
extern bool bUsaPrebattle;
bool isCampaignStarterProp(const std::string& id) { return !bUsaPrebattle || id == "wheeled01"; }
bool isCampaignStarterWeapon(const std::string& id) { return !bUsaPrebattle || id == "MG3Mk1" || id == "Cannon1Mk1" || id == "Rocket-Pod" || id == "MainGun-Cannon" || id == "MainGun-Lancer" || id == "MainGun-Pod" || id == "MainGun-Flamer"; }
bool isCampaignStarterCategory(int cat) { return !bUsaPrebattle || cat == 0 || cat == 1 || cat == 2; }
bool isCampaignStarterVariant(int variant) { return !bUsaPrebattle || variant == 0; }

void usaOpenCommandUnitEditor() {
    commandAvatarLootMode = false; bUsaSimulatorWasCommandLoot = false;
    commandAvatarEditorMode = true;
    pickerMode = 0;
    pendingPlacementWeaponId.clear();
    usaEnsureOverworldDesignAssets();
    usaLoadSuperHeavyBlueprints();
    undoStack.clear();
    redoStack.clear();
    resetBlankDesign();
    activeDesign.name = "Command Avatar";
    activeDesign.bodyId = "Body14SUP";
    activeDesign.propId = "wheeled01";
    applyHullVariantLayout(activeDesign, 0);
    if (usaLoadCommandAvatarBlueprint(activeDesign)) {
        if (activeDesign.bodyId.rfind("BodyUltra6", 0) != 0) activeDesign.bodyId = "BodyUltra6";
        if (activeDesign.propId.empty()) activeDesign.propId = "tracked01";
        ensureLeviathanBodyIMD(findBodyIndexDirect(activeDesign.bodyId), activeDesign.bodyId); snapLeviathanTurretsToDeck(activeDesign);
    } else if (!blueprints.empty()) {
        activeDesign = blueprints.back();
        if (activeDesign.bodyId.rfind("BodyUltra6", 0) != 0) activeDesign.bodyId = "BodyUltra6";
        ensureLeviathanBodyIMD(findBodyIndexDirect(activeDesign.bodyId), activeDesign.bodyId); snapLeviathanTurretsToDeck(activeDesign);
    }
    if (activeDesign.name.empty()) activeDesign.name = "Command Avatar";
    if (activeDesign.bodyId.rfind("BodyUltra6", 0) != 0) activeDesign.bodyId = "BodyUltra6";
    renamingClass = false;
    editorOpen = true;
    statusBanner = bUsaPrebattle ? "CAMPAIGN AVATAR GARAGE (TIER 1: STARTER WEAPONS UNLOCKED)" : "EDITOR SUITE AVATAR GARAGE (ALL WEAPONS & MODULES UNLOCKED)";
}
void usaOpenUnitEditor() {
    commandAvatarEditorMode = false; commandAvatarLootMode = false; bUsaSimulatorWasCommandLoot = false; bUsaSimulatorWasMainForce = true;
    pickerMode = 0;
    pendingPlacementWeaponId.clear();
    usaEnsureOverworldDesignAssets();
    usaLoadSuperHeavyBlueprints();
    undoStack.clear();
    redoStack.clear();
    resetBlankDesign();
    renamingClass = false;
    editorOpen = true;
    statusBanner = "SANDBOX EDITOR SUITE - ALL CHASSIS, DRIVES & WEAPONS UNLOCKED";
}
void usaOpenCommandLootEditor() {
    usaOpenCommandUnitEditor();
    commandAvatarLootMode = true; bUsaSimulatorWasCommandLoot = true;
    pickerMode = 0;
    pendingPlacementWeaponId.clear();
    pendingLootUid = 0;
    lootArmoryCategory = -1; cachedLootTurretCap = usaGetAvatarTurretCapacity();
    const auto& g = getUsaCampaignState().general;
    for (int sl = 0; sl < 12; ++sl) lootEquippedMountUid[sl] = g.equippedSlotUid[sl];
    statusBanner = "3D AVATAR LOOT GARAGE - EQUIP LOOT WEAPONS & SNAP TURRETS ON HULL";
}
void usaCloseUnitEditor() { renamingClass = false; pickerMode = 0; pendingPlacementWeaponId.clear(); editorOpen = false; }
bool usaIsUnitEditorOpen() { return editorOpen; }
void usaUpdateAndDrawUnitEditor()
{
    int chkB = activeDesign.bodyId.empty() ? -1 : findBodyIndexDirect(activeDesign.bodyId);
    int chkP = activeDesign.propId.empty() ? -1 : getCompFromID(COMP_PROPULSION, WzString::fromUtf8(activeDesign.propId));
    if (asBodyStats.empty() || !asBodyStats[0].pIMD || asPropulsionStats.empty() || !asPropulsionStats[0].pIMD || asWeaponStats.empty() || !asWeaponStats[0].pIMD
        || (!activeDesign.bodyId.empty() && (chkB < 0 || !asBodyStats[chkB].pIMD))
        || (!activeDesign.propId.empty() && (chkP < 0 || !asPropulsionStats[chkP].pIMD))) {
        usaEnsureOverworldDesignAssets();
    }
    if (!editorOpen) return;
    clickBoxes.clear(); int sw = pie_GetVideoBufferWidth(), sh = pie_GetVideoBufferHeight();
    pie_UniTransBoxFill(0, 0, sw, 116, pal_RGBA(6, 10, 18, 250)); pie_UniTransBoxFill(0, sh - 28, sw, sh, pal_RGBA(6, 10, 18, 250));
    pie_UniTransBoxFill(0, 116, 338, sh - 28, pal_RGBA(6, 10, 18, 250)); pie_UniTransBoxFill(sw - 338, 116, sw, sh - 28, pal_RGBA(6, 10, 18, 250));
    iV_Box(12, 12, sw - 12, sh - 12, pal_RGBA(65, 165, 255, 255)); SuperHeavyBlueprint& u = activeDesign;
    if (!renamingClass && (keyDown(KEY_LCTRL) || keyDown(KEY_RCTRL))) { if (keyPressed(KEY_Z)) doUndo(); else if (keyPressed(KEY_Y)) doRedo(); }
    if (renamingClass)
    {
        bool shiftHeld = keyDown(KEY_LSHIFT) || keyDown(KEY_RSHIFT);
#ifdef _WIN32
        if ((GetAsyncKeyState(VK_SHIFT) & 0x8000) || (GetKeyState(VK_CAPITAL) & 0x0001)) shiftHeld = true;
#endif
        for (int k = 32; k <= 126; ++k)
        {
            if (keyPressed(static_cast<KEY_CODE>(k)) && u.name.size() < 24)
            {
                char ch = static_cast<char>(k);
                if (ch >= 'a' && ch <= 'z') ch = shiftHeld ? static_cast<char>(ch - 32) : ch;
                else if (ch >= 'A' && ch <= 'Z') ch = shiftHeld ? ch : static_cast<char>(ch + 32);
                else if (shiftHeld && ch == '-') ch = '_';
                u.name.push_back(ch);
            }
        }
        static auto bsHoldStart = std::chrono::steady_clock::now();
        static auto bsLastRepeat = std::chrono::steady_clock::now();
        static bool bsWasHeld = false;
        bool bsHeld = keyDown(KEY_BACKSPACE);
#ifdef _WIN32
        if (GetAsyncKeyState(VK_BACK) & 0x8000) bsHeld = true;
#endif
        auto now = std::chrono::steady_clock::now();
        if (keyPressed(KEY_BACKSPACE))
        {
            if (!u.name.empty()) u.name.pop_back();
            bsHoldStart = now; bsLastRepeat = now; bsWasHeld = true;
        }
        else if (bsHeld)
        {
            if (!bsWasHeld) { if (!u.name.empty()) u.name.pop_back(); bsHoldStart = now; bsLastRepeat = now; bsWasHeld = true; }
            else if (std::chrono::duration_cast<std::chrono::milliseconds>(now - bsHoldStart).count() > 350 && std::chrono::duration_cast<std::chrono::milliseconds>(now - bsLastRepeat).count() > 45 && !u.name.empty())
            {
                u.name.pop_back();
                bsLastRepeat = now;
            }
        }
        else { bsWasHeld = false; }
        if (keyPressed(KEY_RETURN)) { renamingClass = false; statusBanner = "RENAMED DESIGN TO: " + u.name; }
    }
    iV_SetTextColour(pal_RGBA(110, 210, 255, 255)); iV_DrawText(commandAvatarLootMode ? "3D AVATAR LOOT GARAGE - EQUIP LOOT WEAPONS & PLACE TURRETS" : (commandAvatarEditorMode ? "AVATAR GARAGE - COMMAND AVATAR CHASSIS & LOADOUT" : "MAIN FORCE DESIGN - GROUND-UP DESIGNER & SIMULATOR"), 28, 42, font_large);
    iV_SetTextColour(pal_RGBA(200, 225, 245, 255)); iV_DrawText(statusBanner.c_str(), 28, 64, font_regular);
    drawBtn(102, 28, 76, 236, 28, renamingClass ? ("TYPE: " + u.name + "_") : ("NAME: " + u.name + " [EDIT]"), pal_RGBA(30, 62, 98, 250), pal_RGBA(120, 210, 255, 255));
    drawBtn(112, 270, 76, 124, 28, "+ NEW DESIGN", pal_RGBA(22, 86, 68, 250), pal_RGBA(95, 245, 185, 255));
    drawBtn(109, 400, 76, 152, 28, "SAVED DESIGNS (" + std::to_string(blueprints.size()) + ")", pal_RGBA(26, 56, 92, 245), pal_RGBA(105, 195, 255, 255));
    drawBtn(108, 558, 76, 108, 28, "CLEAR DESIGN", pal_RGBA(95, 52, 22, 245), pal_RGBA(255, 165, 80, 255));
    drawBtn(110, 672, 76, 60, 28, "UNDO", undoStack.empty() ? pal_RGBA(28, 34, 44, 220) : pal_RGBA(32, 68, 108, 245), pal_RGBA(110, 195, 255, 255));
    drawBtn(111, 738, 76, 60, 28, "REDO", redoStack.empty() ? pal_RGBA(28, 34, 44, 220) : pal_RGBA(32, 68, 108, 245), pal_RGBA(110, 195, 255, 255));
        if (commandAvatarLootMode) {
        drawBtn(105, sw - 472, 76, 180, 28, "SAVE TURRET LAYOUT", pal_RGBA(24, 82, 52, 245), pal_RGBA(90, 240, 155, 255));
    } else {
        drawBtn(105, sw - 420, 76, 128, 28, "SAVE DESIGN", pal_RGBA(24, 82, 52, 245), pal_RGBA(90, 240, 155, 255));
    }
    drawBtn(107, sw - 284, 76, 160, 28, "LAUNCH SIMULATOR", pal_RGBA(120, 68, 16, 250), pal_RGBA(255, 195, 70, 255));
    drawBtn(106, sw - 116, 76, 88, 28, "EXIT", pal_RGBA(110, 28, 28, 245), pal_RGBA(255, 100, 100, 255));

    int lx = 28, lw = 310;
    pie_UniTransBoxFill(lx, 116, lx + lw, sh - 28, pal_RGBA(12, 20, 34, 240)); iV_Box(lx, 116, lx + lw, sh - 28, pal_RGBA(60, 140, 210, 220));
    if (commandAvatarLootMode) {
        int depCount = std::min<int>(10, std::max<int>(1, static_cast<int>(blueprints.size())));
        iV_SetTextColour(pal_RGBA(130, 235, 255, 255));
        iV_DrawText(("DEPLOYED AVATARS (" + std::to_string(depCount) + " / 10 MAX)").c_str(), lx + 12, 136, font_regular);
        iV_SetTextColour(pal_RGBA(165, 225, 255, 235));
        iV_DrawText(("CAPACITY: " + std::to_string(cachedLootTurretCap) + " HARDPOINTS").c_str(), lx + 12, 156, font_regular);
        for (int di = 0; di < depCount; ++di) {
            const SuperHeavyBlueprint& bp = blueprints.empty() ? u : blueprints[di];
            bool isCur = (bp.name == u.name);
            int by = 172 + di * 44;
            std::string lbl = "#" + std::to_string(di + 1) + " " + bp.name + " [" + std::to_string(bp.numTurrets) + "T]";
            drawBtn(970 + di, lx + 12, by, lw - 24, 38, lbl,
                    isCur ? pal_RGBA(24, 72, 112, 250) : pal_RGBA(16, 28, 46, 245),
                    isCur ? pal_RGBA(110, 245, 175, 255) : pal_RGBA(70, 145, 210, 230));
        }
    } else {
        iV_SetTextColour(pal_RGBA(130, 235, 255, 255));
        iV_DrawText(commandAvatarEditorMode ? "1. COMMAND CHASSIS (SELECT IN GALLERY)" : "1. BASE CHASSIS (SANDBOX ALL UNLOCKED)", lx + 12, 134, font_regular);
        std::string bodyFriendly = u.bodyId;
        for (int bi = 0; bi < static_cast<int>(sizeof(kBodies) / sizeof(kBodies[0])); ++bi) { if (u.bodyId == kBodies[bi]) { bodyFriendly = std::string(kBodyNames[bi]) + " (" + u.bodyId + ")"; break; } }
        drawBtn(201, lx + 12, 142, lw - 24, 26, u.bodyId.empty() ? "SELECT BASE CHASSIS..." : ("CHASSIS: " + bodyFriendly), pal_RGBA(26, 52, 82, 240), pal_RGBA(90, 180, 255, 255));
        iV_SetTextColour(pal_RGBA(130, 235, 255, 255));
        if (!commandAvatarEditorMode) {
            iV_DrawText("2. PROPULSION SYSTEM", lx + 12, 186, font_regular);
            drawBtn(220, lx + 12, 194, lw - 24, 26, u.propId.empty() ? "SELECT PROPULSION..." : ("DRIVE: " + u.propId), pal_RGBA(26, 52, 82, 240), pal_RGBA(90, 180, 255, 255));
            iV_SetTextColour(pal_RGBA(165, 225, 255, 240));
            iV_DrawText("TURRET CAPACITY: 3 HARDPOINTS", lx + 12, 238, font_regular);
        } else {
            iV_SetTextColour(pal_RGBA(165, 225, 255, 240));
            iV_DrawText("INTEGRATED HEAVY DRIVE SYSTEM", lx + 12, 192, font_regular);
            iV_DrawText("TURRET CAPACITY: 6 HARDPOINTS", lx + 12, 214, font_regular);
        }
    }
    int estHp = u.bodyId.empty() ? 0 : static_cast<int>(450.0f * u.bodyScaleX * u.bodyScaleY * u.bodyScaleZ) + u.numExtraHulls * 350 + u.numExtraProps * 120;
    iV_SetTextColour(pal_RGBA(120, 245, 165, 255)); iV_DrawText(("CLASS HP: " + std::to_string(estHp) + "   TURRETS: " + std::to_string(u.numTurrets)).c_str(), lx + 12, sh - 44, font_regular);

    int rx = sw - 338, viewW = std::max(280, rx - (lx + lw) - 24), viewH = sh - 188, viewCx = lx + lw + 12 + viewW / 2, viewCy = 116 + viewH / 2;
    draw3DPreview(u, viewCx, viewCy, viewW, viewH);
    int camY = sh - 60;
    drawBtn(301, viewCx - 210, camY, 80, 26, "ROT LEFT", pal_RGBA(25, 45, 70, 240), pal_RGBA(90, 175, 250, 255));
    drawBtn(302, viewCx - 122, camY, 86, 26, autoSpin ? "SPIN: ON" : "SPIN: OFF", pal_RGBA(25, 65, 85, 240), pal_RGBA(90, 210, 255, 255));
    drawBtn(303, viewCx - 28, camY, 80, 26, "ROT RIGHT", pal_RGBA(25, 45, 70, 240), pal_RGBA(90, 175, 250, 255));
    drawBtn(304, viewCx + 60, camY, 70, 26, "ZOOM -", pal_RGBA(25, 45, 70, 240), pal_RGBA(90, 175, 250, 255));
    drawBtn(305, viewCx + 138, camY, 70, 26, "ZOOM +", pal_RGBA(25, 45, 70, 240), pal_RGBA(90, 175, 250, 255));

    pie_UniTransBoxFill(rx, 116, rx + lw, sh - 28, pal_RGBA(12, 20, 34, 240)); iV_Box(rx, 116, rx + lw, sh - 28, pal_RGBA(60, 140, 210, 220));
    iV_SetTextColour(WZCOL_WHITE); iV_DrawText("3. WEAPON SYSTEMS", rx + 12, 138, font_regular);
    int maxAllowed = commandAvatarLootMode ? cachedLootTurretCap : ((u.bodyId.rfind("BodyUltra6", 0) == 0 || u.bodyId == "Body14SUP" || u.bodyId == "Body14SUPMk2") ? 6 : 3);
    iV_SetTextColour(pal_RGBA(145, 225, 255, 245));
    iV_DrawText(("ACTIVE HARDPOINTS: " + std::to_string(u.numTurrets) + " / " + std::to_string(maxAllowed)).c_str(), rx + 12, 160, font_regular);
    auto& tr = u.turrets[activeTurretSlot];
    std::string mgLabel = "NONE (SELECT)";
    for (int t = 0; t < u.numTurrets; ++t) {
        if (u.turrets[t].weaponId.rfind("MainGun-", 0) == 0) {
            mgLabel = u.turrets[t].weaponId;
            for (const auto& mg : kMainGuns) { if (u.turrets[t].weaponId == mg.id) { mgLabel = mg.label; break; } }
            break;
        }
    }
    if (commandAvatarEditorMode || commandAvatarLootMode) {
        drawBtn(426, rx + 12, 178, lw - 24, 30, (commandAvatarLootMode ? "MAIN GUN LOOT: " : "MAIN GUN: ") + mgLabel, pal_RGBA(78, 42, 18, 248), pal_RGBA(255, 190, 85, 255));
        drawBtn(420, rx + 12, 216, lw - 24, 30, commandAvatarLootMode ? "SECONDARY LOOT TURRETS" : "SECONDARY TURRETS", pal_RGBA(26, 52, 82, 240), pal_RGBA(90, 180, 255, 255));
        drawBtn(421, rx + 12, 254, lw - 24, 26, std::string("PRESET: ") + kPresetNames[tr.presetIndex % 6], pal_RGBA(24, 76, 92, 245), pal_RGBA(100, 225, 255, 255));
        drawBtn(403, rx + 12, 288, lw - 24, 26, "CLEAR ALL TURRETS", pal_RGBA(105, 34, 34, 245), pal_RGBA(255, 115, 115, 255));
        iV_SetTextColour(pal_RGBA(155, 215, 250, 235));
        iV_DrawText("LMB HULL: SNAP TURRET", rx + 12, 336, font_regular);
        iV_DrawText("RMB HULL: REMOVE TURRET", rx + 12, 358, font_regular);
    } else {
        drawBtn(420, rx + 12, 178, lw - 24, 30, "TURRETS", pal_RGBA(26, 52, 82, 240), pal_RGBA(90, 180, 255, 255));
        drawBtn(403, rx + 12, 216, lw - 24, 26, "CLEAR ALL TURRETS", pal_RGBA(105, 34, 34, 245), pal_RGBA(255, 115, 115, 255));
        iV_SetTextColour(pal_RGBA(155, 215, 250, 235));
        iV_DrawText("LMB HULL: SNAP TURRET", rx + 12, 264, font_regular);
        iV_DrawText("RMB HULL: REMOVE TURRET", rx + 12, 286, font_regular);
    }
            if (pickerMode == 8) { clickBoxes.clear(); }
    if (pickerMode == 8)
    {
        int gx = 160, gy = 140, gw = sw - 320, gh = sh - 220;
        pie_UniTransBoxFill(gx, gy, gx + gw, gy + gh, pal_RGBA(8, 16, 28, 252)); iV_Box(gx, gy, gx + gw, gy + gh, pal_RGBA(110, 215, 255, 255));
        iV_SetTextColour(pal_RGBA(130, 225, 255, 255)); iV_DrawText((commandAvatarEditorMode || commandAvatarLootMode) ? "SECONDARY TURRETS - SELECT HARDPOINT MOUNT (M1 - M6)" : "TURRETS - SELECT HARDPOINT MOUNT (M1 - M3)", gx + 18, gy + 26, font_large);
        drawBtn(699, gx + gw - 110, gy + 8, 96, 26, "CLOSE [X]", pal_RGBA(115, 28, 28, 250), pal_RGBA(255, 110, 110, 255));
        int cols = 3, cw = (gw - 36 - (cols - 1) * 14) / cols, ch = 155;
        for (int t = 0; t < maxAllowed; ++t) {
            int col = t % cols, row = t / cols, cxCard = gx + 18 + col * (cw + 14), cyCard = gy + 54 + row * (ch + 16);
            int bid = (t < 10) ? (410 + t) : (414 + t);
            bool hasTurret = (t < u.numTurrets);
            clickBoxes.push_back({ bid, cxCard, cyCard, cw, ch });
            pie_UniTransBoxFill(cxCard, cyCard, cxCard + cw, cyCard + ch, hasTurret ? pal_RGBA(18, 48, 76, 245) : pal_RGBA(14, 24, 40, 245));
            iV_Box(cxCard, cyCard, cxCard + cw, cyCard + ch, hasTurret ? pal_RGBA(110, 235, 255, 255) : pal_RGBA(65, 135, 200, 225));
            iV_SetTextColour(pal_RGBA(130, 235, 255, 255)); iV_DrawText(("HARDPOINT M" + std::to_string(t + 1)).c_str(), cxCard + 16, cyCard + 34, font_large);
            iV_SetTextColour(hasTurret ? WZCOL_WHITE : pal_RGBA(150, 175, 200, 210));
            iV_DrawText(hasTurret ? ("EQUIPPED: " + u.turrets[t].weaponId).c_str() : "EMPTY HARDPOINT", cxCard + 16, cyCard + 68, font_regular);
            iV_SetTextColour(pal_RGBA(120, 245, 175, 235)); iV_DrawText("CLICK TO OPEN TURRET MENU >", cxCard + 16, cyCard + ch - 18, font_regular);
        }
    }
    if (pickerMode == 7) { clickBoxes.clear(); }
    if (pickerMode == 7 && commandAvatarLootMode)
    {
        int gx = 100, gy = 116, gw = sw - 200, gh = sh - 150;
        pie_UniTransBoxFill(gx, gy, gx + gw, gy + gh, pal_RGBA(8, 16, 28, 252)); iV_Box(gx, gy, gx + gw, gy + gh, pal_RGBA(255, 190, 85, 255));
        iV_SetTextColour(pal_RGBA(255, 210, 120, 255)); iV_DrawText("RECOVERED MAIN GUN LOOT (SELECT TO EQUIP & PLACE ON 3D HULL)", gx + 18, gy + 26, font_large);
        drawBtn(699, gx + gw - 110, gy + 8, 96, 26, "CLOSE [X]", pal_RGBA(115, 28, 28, 250), pal_RGBA(255, 110, 110, 255));
        static float sMgLootRot = 0.0f; sMgLootRot = std::fmod(sMgLootRot + 0.035f, 360.0f);
        const auto& inv = getUsaCampaignState().general.weaponInventory;
        std::vector<int> mgLootIdx;
        for (int i = 0; i < static_cast<int>(inv.size()); ++i) if (inv[i].category == 6 || inv[i].weaponId.rfind("MainGun-", 0) == 0) mgLootIdx.push_back(i);
        if (mgLootIdx.empty()) {
            iV_SetTextColour(pal_RGBA(210, 225, 245, 240));
            iV_DrawText("NO MAIN GUN LOOT RECOVERED YET — MAIN GUNS ARE RARE DROPS FROM TAC-OPS MISSIONS.", gx + 24, gy + 84, font_regular);
        }
        int cols = 4, cw = (gw - 24 - (cols - 1) * 12) / cols, ch = 175;
        for (int k = 0; k < static_cast<int>(mgLootIdx.size()) && k < 8; ++k) {
            const auto& it = inv[mgLootIdx[k]];
            int col = k % cols, row = k / cols, cxCard = gx + 12 + col * (cw + 12), cyCard = gy + 46 + row * (ch + 14);
            drawBtn(2000 + mgLootIdx[k], cxCard + cw - 28, cyCard + 4, 24, 22, "X", pal_RGBA(120, 26, 26, 250), pal_RGBA(255, 105, 105, 255));
            clickBoxes.push_back({ 950 + mgLootIdx[k], cxCard, cyCard, cw, ch });
            PIELIGHT rc = (it.rarity == AvatarWeaponRarity::LEGENDARY) ? pal_RGBA(255, 195, 55, 255) : ((it.rarity == AvatarWeaponRarity::EPIC) ? pal_RGBA(195, 105, 255, 255) : ((it.rarity == AvatarWeaponRarity::RARE) ? pal_RGBA(80, 175, 255, 255) : pal_RGBA(85, 235, 125, 255)));
            pie_UniTransBoxFill(cxCard, cyCard, cxCard + cw, cyCard + ch, pal_RGBA(18, 26, 42, 245));
            iV_Box(cxCard, cyCard, cxCard + cw, cyCard + ch, rc);
            int idx = getCompFromID(COMP_WEAPON, WzString::fromUtf8(it.weaponId));
            if (idx >= 0) {
                const iIMDBaseShape* mSh = asWeaponStats[idx].pMountGraphic; const iIMDBaseShape* tSh = asWeaponStats[idx].pIMD;
                const iIMDShape* rootImd = tSh ? tSh->displayModel() : (mSh ? mSh->displayModel() : nullptr);
                if (rootImd) {
                    float fit = std::min(1.35f, std::max(0.55f, 68.0f / std::max(8.0f, float(rootImd->radius))));
                    pie_Begin3DScene(); pie_SetGeometricOffset(cxCard + cw / 2, cyCard + ch / 2 - 10);
                    glm::mat4 m = glm::translate(glm::vec3(0.f, 0.f, 720.f)) * glm::rotate(-0.40f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(sMgLootRot * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3((DROID_BUT_SCALE * fit) / 100.f));
                    auto drawChain = [&](const iIMDBaseShape* b) { if (!b) return; for (const iIMDShape* imd = b->displayModel(); imd != nullptr; imd = imd->next.get()) pie_Draw3DButton(imd, imd->getTeamColourForModel(getPlayerColour(0)), m, glm::mat4(1.f)); };
                    drawChain(mSh); drawChain(tSh);
                    pie_BeginInterface(); pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
                }
            }
            iV_SetTextColour(rc); iV_DrawText((std::string("[") + usaGetRarityName(it.rarity) + "] " + it.displayName).c_str(), cxCard + 8, cyCard + ch - 26, font_regular);
            std::string st = (it.bonusDamagePct > 0 ? ("+" + std::to_string(it.bonusDamagePct) + "% DMG ") : "") + (it.bonusRofPct > 0 ? ("+" + std::to_string(it.bonusRofPct) + "% ROF ") : "") + (it.bonusArmorPenPct > 0 ? ("+" + std::to_string(it.bonusArmorPenPct) + "% PEN") : "");
            iV_SetTextColour(WZCOL_WHITE); iV_DrawText(st.empty() ? "RARE MAIN GUN" : st.c_str(), cxCard + 8, cyCard + ch - 8, font_regular);
        }
    }
    else if (pickerMode == 7)
    {
        int gx = 100, gy = 116, gw = sw - 200, gh = sh - 150;
        pie_UniTransBoxFill(gx, gy, gx + gw, gy + gh, pal_RGBA(8, 16, 28, 252)); iV_Box(gx, gy, gx + gw, gy + gh, pal_RGBA(255, 190, 85, 255));
        iV_SetTextColour(pal_RGBA(255, 210, 120, 255)); iV_DrawText("SELECT SUPER-HEAVY MAIN GUN (BEEFED UP PRIMARY ARMAMENT)", gx + 18, gy + 26, font_large);
        drawBtn(699, gx + gw - 110, gy + 8, 96, 26, "CLOSE [X]", pal_RGBA(115, 28, 28, 250), pal_RGBA(255, 110, 110, 255));
        static float sMgRot = 0.0f; sMgRot = std::fmod(sMgRot + 0.035f, 360.0f);
        int cols = 4, cw = (gw - 24 - (cols - 1) * 12) / cols, ch = 175;
        for (int g = 0; g < 6; ++g)
        {
            const auto& mg = kMainGuns[g]; bool mgOk = !commandAvatarEditorMode || isCampaignStarterWeapon(mg.id);
            int col = g % cols, row = g / cols, cxCard = gx + 12 + col * (cw + 12), cyCard = gy + 46 + row * (ch + 14);
            clickBoxes.push_back({ 890 + g, cxCard, cyCard, cw, ch });
            pie_UniTransBoxFill(cxCard, cyCard, cxCard + cw, cyCard + ch, !mgOk ? pal_RGBA(22, 24, 30, 235) : pal_RGBA(18, 26, 42, 245));
            iV_Box(cxCard, cyCard, cxCard + cw, cyCard + ch, !mgOk ? pal_RGBA(70, 76, 88, 180) : pal_RGBA(255, 190, 85, 235));
            int idx = getCompFromID(COMP_WEAPON, WzString::fromUtf8(mg.id));
            if (idx >= 0) {
                const iIMDBaseShape* mSh = asWeaponStats[idx].pMountGraphic; const iIMDBaseShape* tSh = asWeaponStats[idx].pIMD;
                const iIMDShape* rootImd = tSh ? tSh->displayModel() : (mSh ? mSh->displayModel() : nullptr);
                if (rootImd) {
                    float fit = std::min(1.35f, std::max(0.55f, 68.0f / std::max(8.0f, float(rootImd->radius))));
                    pie_Begin3DScene(); pie_SetGeometricOffset(cxCard + cw / 2, cyCard + ch / 2 - 8);
                    glm::mat4 m = glm::translate(glm::vec3(0.f, 0.f, 720.f)) * glm::rotate(-0.40f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(sMgRot * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3((DROID_BUT_SCALE * fit) / 100.f));
                    auto drawChain = [&](const iIMDBaseShape* b) { if (!b) return; for (const iIMDShape* imd = b->displayModel(); imd != nullptr; imd = imd->next.get()) pie_Draw3DButton(imd, imd->getTeamColourForModel(getPlayerColour(0)), m, glm::mat4(1.f)); };
                    drawChain(mSh); drawChain(tSh);
                    pie_BeginInterface(); pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
                }
            }
            if (!mgOk) pie_UniTransBoxFill(cxCard + 2, cyCard + 2, cxCard + cw - 2, cyCard + ch - 2, pal_RGBA(10, 12, 16, 175));
            iV_SetTextColour(mgOk ? pal_RGBA(255, 220, 130, 255) : pal_RGBA(120, 128, 140, 210)); iV_DrawText(mg.label, cxCard + 10, cyCard + ch - 24, font_regular);
            iV_SetTextColour(mgOk ? pal_RGBA(165, 230, 195, 235) : pal_RGBA(185, 110, 110, 220)); iV_DrawText(mgOk ? mg.statsLine : "[LOCKED - RESEARCH]", cxCard + 10, cyCard + ch - 8, font_regular);
        }
    }
    if (pickerMode == 4 || pickerMode == 5) { clickBoxes.clear(); }
    if ((pickerMode == 4 || pickerMode == 5) && commandAvatarLootMode)
    {
        int gx = 100, gy = 116, gw = sw - 200, gh = sh - 150;
        pie_UniTransBoxFill(gx, gy, gx + gw, gy + gh, pal_RGBA(8, 16, 28, 252)); iV_Box(gx, gy, gx + gw, gy + gh, pal_RGBA(110, 215, 255, 255));
        iV_SetTextColour(pal_RGBA(130, 225, 255, 255));
        iV_DrawText(("SECONDARY LOOT ARMORY (HARDPOINT M" + std::to_string(activeTurretSlot + 1) + ") — CLICK LOOT TO PLACE IN 3D").c_str(), gx + 18, gy + 26, font_large);
        drawBtn(699, gx + gw - 110, gy + 8, 96, 26, "CLOSE [X]", pal_RGBA(115, 28, 28, 250), pal_RGBA(255, 110, 110, 255));
        const char* kLootCats[7] = { "ALL", "MG", "CANNON", "ROCKET", "MISSILE", "ENERGY", "FLAM/MRT" };
        for (int c = 0; c < 7; ++c) {
            bool act = (lootArmoryCategory == c - 1);
            drawBtn(930 + c, gx + 14 + c * 116, gy + 38, 110, 24, kLootCats[c], act ? pal_RGBA(32, 88, 145, 255) : pal_RGBA(18, 28, 44, 245), act ? pal_RGBA(130, 230, 255, 255) : pal_RGBA(70, 120, 175, 230));
        }
        static float sLootRot = 0.0f; sLootRot = std::fmod(sLootRot + 0.035f, 360.0f);
        const auto& inv = getUsaCampaignState().general.weaponInventory;
        std::vector<int> secIdx;
        for (int i = 0; i < static_cast<int>(inv.size()); ++i) {
            if (inv[i].category == 6 || inv[i].weaponId.rfind("MainGun-", 0) == 0) continue;
            if (lootArmoryCategory < 0 || inv[i].category == lootArmoryCategory) secIdx.push_back(i);
        }
        int cols = 4, cw = (gw - 24 - (cols - 1) * 12) / cols, ch = 165;
        for (int k = 0; k < static_cast<int>(secIdx.size()) && k < 8; ++k) {
            const auto& it = inv[secIdx[k]];
            int col = k % cols, row = k / cols, cxCard = gx + 12 + col * (cw + 12), cyCard = gy + 70 + row * (ch + 12);
            drawBtn(2000 + secIdx[k], cxCard + cw - 28, cyCard + 4, 24, 22, "X", pal_RGBA(120, 26, 26, 250), pal_RGBA(255, 105, 105, 255));
            clickBoxes.push_back({ 950 + secIdx[k], cxCard, cyCard, cw, ch });
            PIELIGHT rc = (it.rarity == AvatarWeaponRarity::LEGENDARY) ? pal_RGBA(255, 195, 55, 255) : ((it.rarity == AvatarWeaponRarity::EPIC) ? pal_RGBA(195, 105, 255, 255) : ((it.rarity == AvatarWeaponRarity::RARE) ? pal_RGBA(80, 175, 255, 255) : ((it.rarity == AvatarWeaponRarity::UNCOMMON) ? pal_RGBA(85, 235, 125, 255) : pal_RGBA(165, 195, 230, 255))));
            pie_UniTransBoxFill(cxCard, cyCard, cxCard + cw, cyCard + ch, pal_RGBA(14, 26, 44, 245));
            iV_Box(cxCard, cyCard, cxCard + cw, cyCard + ch, rc);
            int idx = getCompFromID(COMP_WEAPON, WzString::fromUtf8(it.weaponId));
            if (idx >= 0) {
                const iIMDBaseShape* mSh = asWeaponStats[idx].pMountGraphic; const iIMDBaseShape* tSh = asWeaponStats[idx].pIMD;
                const iIMDShape* rootImd = tSh ? tSh->displayModel() : (mSh ? mSh->displayModel() : nullptr);
                if (rootImd) {
                    float fit = std::min(1.65f, std::max(0.75f, 68.0f / std::max(8.0f, float(rootImd->radius))));
                    pie_Begin3DScene(); pie_SetGeometricOffset(cxCard + cw / 2, cyCard + ch / 2 - 10);
                    glm::mat4 m = glm::translate(glm::vec3(0.f, 0.f, 680.f)) * glm::rotate(-0.40f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(sLootRot * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3((DROID_BUT_SCALE * fit) / 100.f));
                    auto drawChain = [&](const iIMDBaseShape* b) { if (!b) return; for (const iIMDShape* imd = b->displayModel(); imd != nullptr; imd = imd->next.get()) pie_Draw3DButton(imd, imd->getTeamColourForModel(getPlayerColour(0)), m, glm::mat4(1.f)); };
                    drawChain(mSh); drawChain(tSh);
                    pie_BeginInterface(); pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
                }
            }
            iV_SetTextColour(rc); iV_DrawText((std::string("[") + usaGetRarityName(it.rarity) + "] " + it.displayName).c_str(), cxCard + 8, cyCard + ch - 26, font_regular);
            std::string st = (it.bonusDamagePct > 0 ? ("+" + std::to_string(it.bonusDamagePct) + "% DMG ") : "") + (it.bonusRofPct > 0 ? ("+" + std::to_string(it.bonusRofPct) + "% ROF ") : "") + (it.bonusArmorPenPct > 0 ? ("+" + std::to_string(it.bonusArmorPenPct) + "% PEN") : "");
            iV_SetTextColour(WZCOL_WHITE); iV_DrawText(st.empty() ? "BASE LOOT SPEC" : st.c_str(), cxCard + 8, cyCard + ch - 8, font_regular);
        }
    }
    else if (pickerMode == 4 || pickerMode == 5)
    {
        int gx = 100, gy = 116, gw = sw - 200, gh = sh - 150;
        pie_UniTransBoxFill(gx, gy, gx + gw, gy + gh, pal_RGBA(8, 16, 28, 252)); iV_Box(gx, gy, gx + gw, gy + gh, pal_RGBA(110, 215, 255, 255));
        iV_SetTextColour(pal_RGBA(130, 225, 255, 255));
        iV_DrawText(pickerMode == 4 ? (((commandAvatarEditorMode || commandAvatarLootMode) ? "SECONDARY TURRETS (M" : "TURRETS (M") + std::to_string(activeTurretSlot + 1) + ") - SELECT CATEGORY").c_str() : (std::string("M") + std::to_string(activeTurretSlot + 1) + " - " + kCatNames[selectedWeaponCategory]).c_str(), gx + 18, gy + 26, font_large);
        for (int t = 0; t < maxAllowed; ++t) {
            int bid = (t < 10) ? (410 + t) : (414 + t);
            std::string mTag = "M" + std::to_string(t + 1) + (t < u.numTurrets ? "*" : "");
            drawBtn(bid, gx + 490 + t * 54, gy + 8, 50, 26, mTag, (t == activeTurretSlot) ? pal_RGBA(35, 110, 165, 255) : pal_RGBA(20, 34, 56, 245), (t == activeTurretSlot) ? pal_RGBA(130, 235, 255, 255) : pal_RGBA(70, 130, 190, 220));
        }
        if (pickerMode == 5) drawBtn(898, gx + gw - 280, gy + 8, 162, 26, "< BACK TO CATEGORIES", pal_RGBA(26, 62, 98, 250), pal_RGBA(110, 200, 255, 255));
        drawBtn(699, gx + gw - 110, gy + 8, 96, 26, "CLOSE [X]", pal_RGBA(115, 28, 28, 250), pal_RGBA(255, 110, 110, 255));
        static float sWeapRot = 0.0f; sWeapRot = std::fmod(sWeapRot + 0.035f, 360.0f);
        auto drawTurretCard3D = [&](int compType, const char* compId, int cxCard, int cyCard, int cw, int ch) {
            int idx = getCompFromID(static_cast<COMPONENT_TYPE>(compType), WzString::fromUtf8(compId));
            if (idx < 0 && compType != COMP_WEAPON) idx = getCompFromID(COMP_WEAPON, WzString::fromUtf8(compId));
            if (idx < 0) return;
            const iIMDBaseShape* mSh = nullptr; const iIMDBaseShape* tSh = nullptr;
            if (compType == COMP_WEAPON) { mSh = asWeaponStats[idx].pMountGraphic; tSh = asWeaponStats[idx].pIMD; }
            else if (compType == COMP_SENSOR) { mSh = asSensorStats[idx].pMountGraphic; tSh = asSensorStats[idx].pIMD; }
            else if (compType == COMP_REPAIRUNIT) { mSh = asRepairStats[idx].pMountGraphic; tSh = asRepairStats[idx].pIMD; }
            else if (compType == COMP_CONSTRUCT) { mSh = asConstructStats[idx].pMountGraphic; tSh = asConstructStats[idx].pIMD; }
            else if (compType == COMP_ECM) { mSh = asECMStats[idx].pMountGraphic; tSh = asECMStats[idx].pIMD; }
            else if (compType == COMP_BRAIN && asBrainStats[idx].psWeaponStat) { mSh = asBrainStats[idx].psWeaponStat->pMountGraphic; tSh = asBrainStats[idx].psWeaponStat->pIMD; }
            const iIMDShape* rootImd = tSh ? tSh->displayModel() : (mSh ? mSh->displayModel() : nullptr);
            if (!rootImd) return;
            float rad = (rootImd->radius > 8) ? static_cast<float>(rootImd->radius) : 45.0f;
            float fit = std::min(1.65f, std::max(0.75f, 68.0f / rad));
            pie_Begin3DScene(); pie_SetGeometricOffset(cxCard + cw / 2, cyCard + ch / 2 - 6);
            glm::mat4 m = glm::translate(glm::vec3(0.f, 0.f, 680.f)) * glm::rotate(-0.40f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(sWeapRot * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3((DROID_BUT_SCALE * fit) / 100.f));
            auto drawChain = [&](const iIMDBaseShape* b) { if (!b) return; for (const iIMDShape* imd = b->displayModel(); imd != nullptr; imd = imd->next.get()) pie_Draw3DButton(imd, imd->getTeamColourForModel(getPlayerColour(0)), m, glm::mat4(1.f)); };
            drawChain(mSh); drawChain(tSh);
            pie_BeginInterface(); pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
        };
                if (pickerMode == 4)
        {
            int cols = 4, cw = (gw - 24 - (cols - 1) * 12) / cols, ch = 175;
            for (int c = 0; c < 8; ++c)
            {
                bool catOk = !commandAvatarEditorMode || isCampaignStarterCategory(c);
                int col = c % cols, row = c / cols, cxCard = gx + 12 + col * (cw + 12), cyCard = gy + 46 + row * (ch + 14);
                clickBoxes.push_back({ 800 + c, cxCard, cyCard, cw, ch });
                pie_UniTransBoxFill(cxCard, cyCard, cxCard + cw, cyCard + ch, !catOk ? pal_RGBA(22, 24, 30, 235) : ((c == 7) ? pal_RGBA(18, 42, 36, 245) : pal_RGBA(14, 28, 48, 245)));
                iV_Box(cxCard, cyCard, cxCard + cw, cyCard + ch, !catOk ? pal_RGBA(70, 76, 88, 180) : ((c == 7) ? pal_RGBA(95, 240, 175, 240) : pal_RGBA(75, 165, 235, 240)));
                drawTurretCard3D(c == 7 ? COMP_SENSOR : COMP_WEAPON, kCatPreviewIds[c], cxCard, cyCard, cw, ch);
                if (!catOk) pie_UniTransBoxFill(cxCard + 2, cyCard + 2, cxCard + cw - 2, cyCard + ch - 2, pal_RGBA(10, 12, 16, 175));
                iV_SetTextColour(catOk ? pal_RGBA(130, 230, 255, 255) : pal_RGBA(120, 128, 140, 210)); iV_DrawText(kCatNames[c], cxCard + 10, cyCard + ch - 24, font_regular);
                iV_SetTextColour(catOk ? pal_RGBA(175, 210, 245, 220) : pal_RGBA(185, 110, 110, 220)); iV_DrawText(catOk ? "CLICK TO BROWSE MODULES" : "[LOCKED - RESEARCH]", cxCard + 10, cyCard + ch - 8, font_regular);
            }
        }
        else
        {
            std::vector<int> matches; int totalMods = static_cast<int>(sizeof(kTurretModules) / sizeof(kTurretModules[0]));
            for (int i = 0; i < totalMods; ++i) if (kTurretModules[i].cat == selectedWeaponCategory) matches.push_back(i);
            int cols = 4, cw = (gw - 24 - (cols - 1) * 12) / cols, ch = 172;
            for (size_t mIdx = 0; mIdx < matches.size() && mIdx < 8; ++mIdx)
            {
                const auto& mod = kTurretModules[matches[mIdx]];
                bool modOk = !commandAvatarEditorMode || isCampaignStarterWeapon(mod.id);
                int col = static_cast<int>(mIdx) % cols, row = static_cast<int>(mIdx) / cols, cxCard = gx + 12 + col * (cw + 12), cyCard = gy + 46 + row * (ch + 14);
                bool isSel = (tr.weaponId == mod.id);
                clickBoxes.push_back({ 810 + matches[mIdx], cxCard, cyCard, cw, ch });
                pie_UniTransBoxFill(cxCard, cyCard, cxCard + cw, cyCard + ch, !modOk ? pal_RGBA(22, 24, 30, 235) : (isSel ? pal_RGBA(22, 72, 108, 245) : pal_RGBA(14, 26, 44, 245)));
                iV_Box(cxCard, cyCard, cxCard + cw, cyCard + ch, !modOk ? pal_RGBA(70, 76, 88, 180) : (isSel ? pal_RGBA(110, 245, 175, 255) : pal_RGBA(65, 145, 215, 230)));
                drawTurretCard3D(mod.compType, mod.id, cxCard, cyCard, cw, ch);
                if (!modOk) pie_UniTransBoxFill(cxCard + 2, cyCard + 2, cxCard + cw - 2, cyCard + ch - 2, pal_RGBA(10, 12, 16, 175));
                iV_SetTextColour(modOk ? WZCOL_WHITE : pal_RGBA(120, 128, 140, 210)); iV_DrawText(mod.label, cxCard + 10, cyCard + ch - 24, font_regular);
                iV_SetTextColour(modOk ? pal_RGBA(150, 200, 240, 230) : pal_RGBA(185, 110, 110, 220)); iV_DrawText(modOk ? mod.id : "[LOCKED - RESEARCH]", cxCard + 10, cyCard + ch - 8, font_regular);
            }
        }
    }
    else if (pickerMode == 1 || pickerMode == 2 || pickerMode == 6) { clickBoxes.clear();
        int gx = 160, gy = 116, gw = sw - 320, gh = sh - 150;
        pie_UniTransBoxFill(gx, gy, gx + gw, gy + gh, pal_RGBA(8, 16, 28, 252)); iV_Box(gx, gy, gx + gw, gy + gh, pal_RGBA(110, 215, 255, 255));
        iV_SetTextColour(pal_RGBA(130, 225, 255, 255)); iV_DrawText((pickerMode == 1 || pickerMode == 6) ? "SELECT CHASSIS MODEL (3D RENDERED GALLERY)" : "SELECT PROPULSION SYSTEM (3D RENDERED GALLERY)", gx + 18, gy + 26, font_large);
        drawBtn(699, gx + gw - 110, gy + 8, 96, 26, "CLOSE [X]", pal_RGBA(115, 28, 28, 250), pal_RGBA(255, 110, 110, 255));
        static const int kMfBodyIndices[] = { 9, 12, 14 }; // Tiger Super, Retribution, Bug Heavy
        int totalBodies = commandAvatarEditorMode ? 4 : 3;
        int count = (pickerMode == 1 || pickerMode == 6) ? totalBodies : 5;
        int cols = (pickerMode == 1 || pickerMode == 6) ? (commandAvatarEditorMode ? 2 : 3) : 5;
        int cw = (gw - 24 - (cols - 1) * 10) / cols;
        int ch = (pickerMode == 1 || pickerMode == 6) ? 240 : 210;
        for (int idx = 0; idx < count; ++idx) {
            int col = idx % cols, row = idx / cols, cxCard = gx + 12 + col * (cw + 10), cyCard = gy + 44 + row * (ch + 12);
            bool isBodyGal = (pickerMode == 1 || pickerMode == 6);
            int actualIdx = (isBodyGal && !commandAvatarEditorMode) ? kMfBodyIndices[idx] : idx;
            std::string itemId = isBodyGal ? kBodies[actualIdx] : kProps[actualIdx], itemName = isBodyGal ? kBodyNames[actualIdx] : kPropNames[actualIdx];
            bool itemOk = !commandAvatarEditorMode || isBodyGal || isCampaignStarterProp(itemId);
            bool isSel = isBodyGal ? (u.bodyId == itemId) : (u.propId == itemId);
            clickBoxes.push_back({ (isBodyGal ? 600 : 650) + actualIdx, cxCard, cyCard, cw, ch });
            pie_UniTransBoxFill(cxCard, cyCard, cxCard + cw, cyCard + ch, !itemOk ? pal_RGBA(22, 24, 30, 235) : (isSel ? pal_RGBA(22, 72, 108, 245) : pal_RGBA(14, 26, 44, 240)));
            iV_Box(cxCard, cyCard, cxCard + cw, cyCard + ch, !itemOk ? pal_RGBA(70, 76, 88, 180) : (isSel ? pal_RGBA(110, 245, 175, 255) : pal_RGBA(65, 145, 215, 230)));
            int cIdx = isBodyGal ? findBodyIndexDirect(itemId) : getCompFromID(COMP_PROPULSION, WzString::fromUtf8(itemId));
            const iIMDBaseShape* bSh = (cIdx >= 0) ? (isBodyGal ? asBodyStats[cIdx].pIMD : asPropulsionStats[cIdx].pIMD) : nullptr;
            if (isBodyGal && itemId.rfind("BodyUltra6", 0) == 0) {
                const char* uPie = (itemId == "BodyUltra6Trk") ? "drhbod_ultra6_trk.pie" : ((itemId == "BodyUltra6Htr") ? "drhbod_ultra6_htr.pie" : ((itemId == "BodyUltra6Hov") ? "drhbod_ultra6_hov.pie" : "drhbod_ultra6.pie"));
                if (const iIMDBaseShape* directSh = modelGet(WzString::fromUtf8(uPie))) bSh = directSh;
            }
            if (bSh) {
                {
                    static float sGalRot = 0.0f; sGalRot = std::fmod(sGalRot + 0.045f, 360.0f);
                    const iIMDShape* rootImd = bSh->displayModel();
                    bool isU6 = isBodyGal && (itemId.rfind("BodyUltra6", 0) == 0);
                    float rad = (rootImd && rootImd->radius > 10) ? static_cast<float>(rootImd->radius) : 65.0f;
                    float fitFactor = isU6 ? 0.56f : std::min(1.45f, std::max(0.58f, 78.0f / rad));
                    float camZ = isU6 ? 980.f : 680.f;
                    pie_Begin3DScene(); pie_SetGeometricOffset(cxCard + cw / 2, cyCard + ch / 2 - 4);
                    glm::mat4 m = glm::translate(glm::vec3(0.f, 0.f, camZ)) * glm::rotate(-0.40f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(sGalRot * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3((DROID_BUT_SCALE * fitFactor) / 100.f));
                    for (const iIMDShape* imd = rootImd; imd != nullptr; imd = imd->next.get()) pie_Draw3DButton(imd, imd->getTeamColourForModel(getPlayerColour(0)), m, glm::mat4(1.f));
                    pie_BeginInterface(); pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
                }
            }
            if (!itemOk) pie_UniTransBoxFill(cxCard + 2, cyCard + 2, cxCard + cw - 2, cyCard + ch - 2, pal_RGBA(10, 12, 16, 175)); iV_SetTextColour(itemOk ? WZCOL_WHITE : pal_RGBA(120, 128, 140, 210)); iV_DrawText(itemName.c_str(), cxCard + 8, cyCard + ch - 24, font_regular);
            iV_SetTextColour(itemOk ? pal_RGBA(150, 200, 240, 230) : pal_RGBA(185, 110, 110, 220)); iV_DrawText(itemOk ? itemId.c_str() : "[LOCKED - RESEARCH]", cxCard + 8, cyCard + ch - 8, font_regular);
        }
    }
    else if (pickerMode == 3) { clickBoxes.clear(); } if (pickerMode == 3)
    {
        int gx = 72, gy = 118, gw = sw - 144, gh = sh - 156;
        pie_UniTransBoxFill(gx, gy, gx + gw, gy + gh, pal_RGBA(8, 16, 28, 252)); iV_Box(gx, gy, gx + gw, gy + gh, pal_RGBA(110, 215, 255, 255));
        iV_SetTextColour(pal_RGBA(130, 225, 255, 255)); iV_DrawText("SAVED UNIT DESIGNS (CLICK CARD TO LOAD | RED [X] TO DELETE)", gx + 18, gy + 28, font_large);
        drawBtn(699, gx + gw - 110, gy + 8, 96, 26, "CLOSE [X]", pal_RGBA(115, 28, 28, 250), pal_RGBA(255, 110, 110, 255));
        if (blueprints.empty())
        {
            iV_SetTextColour(pal_RGBA(220, 200, 130, 255));
            iV_DrawText("NO SAVED DESIGNS YET - BUILD A DESIGN AND CLICK [SAVE DESIGN] FIRST.", gx + 24, gy + 82, font_regular);
        }
        else
        {
            static float sCardRot = 0.0f; sCardRot = std::fmod(sCardRot + 0.35f, 360.0f); float cardYaw = sCardRot * 3.14159265f / 180.0f;
            int cols = 2, cw = (gw - 42) / cols, ch = 152;
            for (size_t i = 0; i < blueprints.size() && i < 6; ++i)
            {
                const auto& sb = blueprints[i];
                int col = static_cast<int>(i) % cols, row = static_cast<int>(i) / cols;
                int cx = gx + 14 + col * (cw + 14), cy = gy + 44 + row * (ch + 12);
                clickBoxes.push_back({ 700 + static_cast<int>(i), cx, cy, cw - 34, ch });
                pie_UniTransBoxFill(cx, cy, cx + cw, cy + ch, pal_RGBA(14, 28, 48, 245));
                iV_Box(cx, cy, cx + cw, cy + ch, pal_RGBA(75, 165, 235, 240));
                int pvW = 148, pvH = ch - 16, pvCx = cx + 8 + pvW / 2, pvCy = cy + 8 + pvH / 2 + 16;
                pie_UniTransBoxFill(cx + 8, cy + 8, cx + 8 + pvW, cy + ch - 8, pal_RGBA(6, 12, 22, 250));
                iV_Box(cx + 8, cy + 8, cx + 8 + pvW, cy + ch - 8, pal_RGBA(45, 110, 165, 210));
                int bIdx = findBodyIndexDirect(sb.bodyId), pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(sb.propId)); ensureLeviathanBodyIMD(bIdx, sb.bodyId);
                float maxSc = std::max({ 1.35f, sb.bodyScaleX, sb.bodyScaleY * 1.15f, sb.bodyScaleZ, sb.propScaleX, sb.propScaleY * 1.15f, sb.propScaleZ });
                float fitSc = (DROID_BUT_SCALE * 0.54f) / (100.0f * maxSc);
                pie_Begin3DScene(); pie_SetGeometricOffset(pvCx, pvCy);
                glm::mat4 rMat = glm::translate(glm::vec3(0.f, 0.f, 680.f)) * glm::rotate(-0.38f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(cardYaw, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3(fitSc));
                auto drawMini = [&](const iIMDBaseShape* bSh, const glm::mat4& m) { if (!bSh) return; for (const iIMDShape* imd = bSh->displayModel(); imd != nullptr; imd = imd->next.get()) pie_Draw3DButton(imd, imd->getTeamColourForModel(getPlayerColour(0)), m, glm::mat4(1.f)); };
                if (pIdx >= 0 && u.bodyId.rfind("BodyUltra6", 0) != 0) { glm::mat4 pm = rMat * glm::translate(glm::vec3(0.f, sb.propOffsetY, sb.propOffsetZ)) * glm::scale(glm::vec3(sb.propScaleX, sb.propScaleY, sb.propScaleZ)); if (bIdx >= 0 && !asBodyStats[bIdx].ppIMDList.empty()) { drawMini(asBodyStats[bIdx].ppIMDList[pIdx * NUM_PROP_SIDES + LEFT_PROP], pm); drawMini(asBodyStats[bIdx].ppIMDList[pIdx * NUM_PROP_SIDES + RIGHT_PROP], pm); } else drawMini(asPropulsionStats[pIdx].pIMD, pm); }
                if (bIdx >= 0) drawMini(asBodyStats[bIdx].pIMD, rMat * glm::translate(glm::vec3(0.f, sb.bodyOffsetY, sb.bodyOffsetZ)) * glm::scale(glm::vec3(sb.bodyScaleX, sb.bodyScaleY, sb.bodyScaleZ)));
                for (int t = 0; t < std::min(12, sb.numTurrets); ++t) { int wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(sb.turrets[t].weaponId)); if (wi >= 0) { glm::mat4 tm = rMat * glm::translate(glm::vec3(sb.turrets[t].snapX, sb.bodyOffsetY + sb.turrets[t].snapY, sb.bodyOffsetZ + sb.turrets[t].snapZ)) * glm::scale(glm::vec3(sb.turrets[t].scale * getMainGunChassisScale(bIdx, sb.turrets[t].weaponId))); drawMini(asWeaponStats[wi].pMountGraphic, tm); drawMini(asWeaponStats[wi].pIMD, tm); } }
                pie_BeginInterface(); pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
                int tx = cx + pvW + 18, hp = static_cast<int>(450.0f * sb.bodyScaleX * sb.bodyScaleY * sb.bodyScaleZ);
                iV_SetTextColour(pal_RGBA(120, 230, 255, 255)); iV_DrawText(sb.name.c_str(), tx, cy + 26, font_large);
                iV_SetTextColour(WZCOL_WHITE); iV_DrawText(("HULL: " + sb.bodyId + "   DRIVE: " + sb.propId).c_str(), tx, cy + 50, font_regular);
                iV_SetTextColour(pal_RGBA(120, 245, 165, 255)); iV_DrawText(("EST. HP: " + std::to_string(hp) + "   SCALE: " + std::to_string(sb.bodyScaleX).substr(0, 4) + "x").c_str(), tx, cy + 72, font_regular);
                std::string wList = "TURRETS (" + std::to_string(sb.numTurrets) + "): "; for (int t = 0; t < std::min(12, sb.numTurrets); ++t) wList += sb.turrets[t].weaponId + (t + 1 < sb.numTurrets ? ", " : "");
                iV_SetTextColour(pal_RGBA(225, 205, 130, 255)); iV_DrawText((wList.size() > 34 ? (wList.substr(0, 31) + "...") : wList).c_str(), tx, cy + 94, font_regular);
                iV_SetTextColour(pal_RGBA(145, 195, 240, 230)); iV_DrawText("CLICK CARD TO LOAD INTO EDITOR", tx, cy + ch - 14, font_regular);
                drawBtn(750 + static_cast<int>(i), cx + cw - 30, cy + 6, 24, 24, "X", pal_RGBA(155, 24, 24, 250), pal_RGBA(255, 95, 95, 255));
            }
        }
        if (deleteConfirmIdx >= 0 && deleteConfirmIdx < static_cast<int>(blueprints.size()))
        {
            int mw = 640, mh = 146, mx0 = (sw - mw) / 2, my0 = (sh - mh) / 2;
            pie_UniTransBoxFill(mx0, my0, mx0 + mw, my0 + mh, pal_RGBA(18, 10, 14, 254));
            iV_Box(mx0, my0, mx0 + mw, my0 + mh, pal_RGBA(255, 90, 90, 255));
            iV_SetTextColour(pal_RGBA(255, 130, 130, 255)); iV_DrawText("DELETE SAVED DESIGN - ARE YOU SURE?", mx0 + 24, my0 + 34, font_large);
            iV_SetTextColour(WZCOL_WHITE); iV_DrawText(("DESIGN: " + blueprints[deleteConfirmIdx].name).c_str(), mx0 + 24, my0 + 62, font_regular);
            drawBtn(790, mx0 + 48, my0 + 94, 240, 30, "YES, DELETE", pal_RGBA(150, 24, 24, 250), pal_RGBA(255, 105, 105, 255));
            drawBtn(791, mx0 + 352, my0 + 94, 240, 30, "CANCEL", pal_RGBA(32, 54, 82, 245), pal_RGBA(110, 195, 255, 255));
        }
    }
    if (pickerMode == 0 && !pendingPlacementWeaponId.empty())
    {
        int curMx = mouseX(), curMy = mouseY();
        WzString pwid = WzString::fromUtf8(pendingPlacementWeaponId);
        float cSc = (DROID_BUT_SCALE * 1.75f) / 100.0f;
        glm::mat4 cursorGhost = glm::translate(glm::vec3(0.f, 0.f, 680.f)) * glm::rotate(-0.42f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(previewYaw * 3.14159265f / 180.f, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3(cSc));
        pie_Begin3DScene(); pie_SetGeometricOffset(curMx, curMy);
        auto drawCursorPart = [&](const iIMDBaseShape* bSh) { if (!bSh) return; for (const iIMDShape* imd = bSh->displayModel(); imd != nullptr; imd = imd->next.get()) pie_Draw3DButton(imd, imd->getTeamColourForModel(getPlayerColour(0)), cursorGhost, glm::mat4(1.f)); };
        int wi = getCompFromID(COMP_WEAPON, pwid);
        if (wi >= 0) { drawCursorPart(asWeaponStats[wi].pMountGraphic); drawCursorPart(asWeaponStats[wi].pIMD); }
        else if ((wi = getCompFromID(COMP_SENSOR, pwid)) >= 0) { drawCursorPart(asSensorStats[wi].pMountGraphic); drawCursorPart(asSensorStats[wi].pIMD); }
        else if ((wi = getCompFromID(COMP_REPAIRUNIT, pwid)) >= 0) { drawCursorPart(asRepairStats[wi].pMountGraphic); drawCursorPart(asRepairStats[wi].pIMD); }
        else if ((wi = getCompFromID(COMP_CONSTRUCT, pwid)) >= 0) { drawCursorPart(asConstructStats[wi].pMountGraphic); drawCursorPart(asConstructStats[wi].pIMD); }
        else if ((wi = getCompFromID(COMP_ECM, pwid)) >= 0) { drawCursorPart(asECMStats[wi].pMountGraphic); drawCursorPart(asECMStats[wi].pIMD); }
        else if ((wi = getCompFromID(COMP_BRAIN, pwid)) >= 0 && asBrainStats[wi].psWeaponStat) { drawCursorPart(asBrainStats[wi].psWeaponStat->pMountGraphic); drawCursorPart(asBrainStats[wi].psWeaponStat->pIMD); }
        pie_BeginInterface(); pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
        iV_SetTextColour(pal_RGBA(120, 255, 210, 255));
        // legacy cursor label removed
    }
}
bool usaHandleUnitEditorClick(int mx, int my, bool rightClick)
{
    if (!editorOpen) return false;
    if (rightClick) {
        if (pickerMode != 0 || renamingClass) {
            pickerMode = 0; renamingClass = false;
            statusBanner = "CANCELLED ACTION";
            return true;
        }
        if (!pendingPlacementWeaponId.empty()) {
            pendingPlacementWeaponId.clear();
            pendingPlacementKind = 0;
            statusBanner = "CANCELLED WEAPON PLACEMENT";
            return true;
        }
        int sw = pie_GetVideoBufferWidth(), sh = pie_GetVideoBufferHeight();
        int viewLeft = 350, viewRight = sw - 350;
        if (mx >= viewLeft && mx <= viewRight && my >= 116 && my <= sh - 28 && activeDesign.numTurrets > 0 && lastHoverHit.hit) {
            int remIdx = -1;
            float bestD2 = 24.0f * 24.0f;
            for (int t = 0; t < activeDesign.numTurrets; ++t) {
                float dx = activeDesign.turrets[t].snapX - lastHoverHit.x;
                float dz = activeDesign.turrets[t].snapZ - lastHoverHit.z;
                float d2 = dx * dx + dz * dz;
                if (d2 < bestD2) { bestD2 = d2; remIdx = t; }
            }
            if (remIdx >= 0) {
                pushUndoState();
                for (int t = remIdx; t + 1 < activeDesign.numTurrets; ++t) {
                    activeDesign.turrets[t] = activeDesign.turrets[t + 1];
                }
                activeDesign.numTurrets--;
                activeTurretSlot = std::min(activeTurretSlot, std::max(0, activeDesign.numTurrets - 1));
                statusBanner = "REMOVED TURRET FROM HARDPOINT " + std::to_string(remIdx + 1);
            }
        }
        return true;
    }
    SuperHeavyBlueprint& u = activeDesign; auto& tr = u.turrets[activeTurretSlot];
    float dir = rightClick ? -1.0f : 1.0f;
    auto syncScaleRules = [&]() {
        int maxT = commandAvatarLootMode ? cachedLootTurretCap : ((u.bodyId.rfind("BodyUltra6", 0) == 0 || u.bodyId == "Body14SUP" || u.bodyId == "Body14SUPMk2") ? 6 : 3);
        
        if (u.numTurrets > maxT) u.numTurrets = maxT;
        activeTurretSlot = std::min(activeTurretSlot, std::max(0, u.numTurrets - 1));
        snapLeviathanTurretsToDeck(u); if (u.matchChassisScale && u.bodyId != "BodyUltra6" && u.propOffsetY <= 1.0f) { u.propScaleX = u.bodyScaleX; u.propScaleY = std::max(1.0f, u.bodyScaleY * 0.94f); u.propScaleZ = u.bodyScaleZ; u.bodyOffsetY = 0.0f; }
    };
    for (const auto& b : clickBoxes) {
        if (mx < b.x || mx > b.x + b.w || my < b.y || my > b.y + b.h) continue;
        if (b.id == 110) { doUndo(); return true; }
        if (b.id == 111) { doRedo(); return true; }
        if (b.id == 108 || b.id >= 202) pushUndoState();
        switch (b.id) {
        case 102: if (!renamingClass) pushUndoState(); renamingClass = !renamingClass; if (renamingClass) inputClearBuffer(); statusBanner = renamingClass ? "TYPE DESIGN NAME ON KEYBOARD (ENTER TO CONFIRM)" : ("CONFIRMED: " + u.name); break;
        case 109: pickerMode = (pickerMode == 3) ? 0 : 3; statusBanner = blueprints.empty() ? "NO SAVED DESIGNS YET" : "SELECT A SAVED DESIGN TO LOAD"; break;
        case 108: resetBlankDesign(); pickerMode = 0; statusBanner = "CLEARED DESIGN TO BLANK CANVAS"; break;
        case 112: {
            pushUndoState();
            resetBlankDesign();
            int nextNum = static_cast<int>(blueprints.size()) + 1;
            std::string candidate = "Leviathan Mk " + std::to_string(nextNum);
            while (usaFindSuperHeavyByName(candidate) != nullptr) { nextNum++; candidate = "Leviathan Mk " + std::to_string(nextNum); }
            u.name = candidate;
            u.bodyId = "BodyUltra6";
            u.propId = "tracked01";
            applyHullVariantLayout(u, 0);
            ensureLeviathanBodyIMD(findBodyIndexDirect(u.bodyId), u.bodyId);
            snapLeviathanTurretsToDeck(u);
            pickerMode = 0;
            statusBanner = "STARTED NEW DESIGN: " + u.name + " - CUSTOMIZE & CLICK [SAVE DESIGN]";
            break;
        }
        case 105: {
            if (commandAvatarEditorMode && u.propId.empty()) u.propId = "tracked01";
            if (u.bodyId.empty() || u.propId.empty()) { statusBanner = "CANNOT SAVE BLANK DESIGN - PICK CHASSIS & PROPULSION FIRST"; break; }
            if (u.numTurrets <= 0) u.numTurrets = std::min(u.numTurrets, 1);
            if (u.name.empty()) u.name = "Leviathan Design " + std::to_string(blueprints.size() + 1);
            bool upd = false;
            for (auto& ex : blueprints) { if (ex.name == u.name) { ex = u; upd = true; break; } }
            if (!upd) blueprints.push_back(u);
            if (commandAvatarEditorMode) {
                getUsaCampaignState().general.bodyId = u.bodyId;
                getUsaCampaignState().general.propId = u.propId;
                usaSaveCommandAvatarBlueprint(u);
                usaSaveSuperHeavyBlueprints();
                getUsaCampaignState().saveToPhysfs();
                statusBanner = (commandAvatarLootMode ? "SAVED TURRET LAYOUT: " : "SAVED DESIGN: ") + u.name + " (" + std::to_string(u.numTurrets) + " TURRETS)";
            } else {
                if (u.bodyId == "Body14SUP" || u.bodyId == "Body14SUPMk2") { statusBanner = "DRAGON CHASSIS IS EXCLUSIVE TO COMMAND AVATAR!"; break; }
                usaSaveSuperHeavyBlueprints();
                statusBanner = "SAVED DESIGN: " + u.name + " (" + std::to_string(blueprints.size()) + " TOTAL)";
            }
            break;
        }
        case 107: {
            if (commandAvatarEditorMode && u.propId.empty()) u.propId = "tracked01";
            if (u.bodyId.empty() || u.propId.empty()) { statusBanner = "SELECT & SAVE A DESIGN BEFORE LAUNCHING SIMULATOR!"; break; }
            if (u.numTurrets <= 0) u.numTurrets = std::min(u.numTurrets, 1);
            bUsaSimulatorWasCommandAvatar = commandAvatarEditorMode;
            if (commandAvatarEditorMode) {
                if (u.name.empty()) u.name = "Command Avatar";
                getUsaCampaignState().general.bodyId = u.bodyId; getUsaCampaignState().general.propId = u.propId;
                usaSaveCommandAvatarBlueprint(u);
                getUsaCampaignState().saveToPhysfs();
            } else {
                bool upd = false; for (auto& ex : blueprints) if (ex.name == u.name) { ex = u; upd = true; break; }
                if (!upd) blueprints.push_back(u);
                usaSaveSuperHeavyBlueprints();
            }
            usaSimulatorClassName = u.name; usaCloseUnitEditor(); usaLaunchSimulatorArena(); return true;
        }
        case 106: usaCloseUnitEditor(); break;
        case 260: applyHullVariantLayout(u, 0); statusBanner = "VARIANT: STANDARD HULL (1 TURRET SLOT)"; break;
        case 261: applyHullVariantLayout(u, 1); statusBanner = "VARIANT: DOUBLE-WIDE HULL (2 TURRET SLOTS)"; break;
        case 262: if (!isHeavyTierCompatible(u.bodyId)) { statusBanner = "ASSAULT WEDGE NOT AVAILABLE FOR TIGER / VIPER / BUG"; break; } applyHullVariantLayout(u, 2); statusBanner = "VARIANT: ASSAULT WEDGE (3 TURRET SLOTS)"; break;
        case 263: if (!isHeavyTierCompatible(u.bodyId)) { statusBanner = "SIEGE PLATFORM NOT AVAILABLE FOR TIGER / VIPER / BUG"; break; } applyHullVariantLayout(u, 3); statusBanner = "VARIANT: SIEGE PLATFORM (4 TURRET SLOTS)"; break;
        case 250: bodyBuilderMode = !bodyBuilderMode; pendingPlacementWeaponId.clear(); statusBanner = bodyBuilderMode ? "BODY BUILDER OPEN: ATTACH SUB-HULLS, EXTRA DRIVES, OR TOGGLE SCALE" : "STANDARD CHASSIS VIEW"; break;
        case 251: if (u.bodyId.empty()) { statusBanner = "SELECT A PRIMARY CHASSIS FIRST!"; break; } pickerMode = 6; statusBanner = "SELECT SUB-HULL TO ATTACH TO BODY"; break;
        case 252: pendingHullYaw = std::fmod(pendingHullYaw + 45.0f, 360.0f); statusBanner = "SUB-HULL ROTATION: " + std::to_string((int)pendingHullYaw) + " DEG"; break;
        case 253: u.numExtraHulls = 0; statusBanner = "CLEARED ALL ATTACHED SUB-HULLS"; break;
        case 254: if (u.bodyId.empty()) { statusBanner = "SELECT A PRIMARY CHASSIS FIRST!"; break; } pendingPlacementKind = 1; pendingPlacementWeaponId = u.bodyId; pendingPlacementLabel = "ARMOR CONNECTOR BLOCK"; statusBanner = "HOLDING CONNECTOR BLOCK - LEFT-CLICK BETWEEN HULLS TO BRIDGE (RMB CANCEL)"; break;
        case 255: u.numExtraProps = 0; statusBanner = "CLEARED ALL EXTRA PROPULSION DRIVES"; break;
        case 256: u.scaleUnlocked = !u.scaleUnlocked; if (!u.scaleUnlocked) { u.bodyScaleX = u.bodyScaleY = u.bodyScaleZ = 1.0f; u.propScaleX = u.propScaleY = u.propScaleZ = 1.0f; u.bodyOffsetY = 0.0f; snapLeviathanTurretsToDeck(u); } statusBanner = u.scaleUnlocked ? "SCALE OVERRIDE ENABLED (SUPER-HEAVY MODE)" : "SCALE LOCKED TO 1.0x STANDARD"; break;
        case 900: case 901: case 902: case 903: case 904: case 905: case 906: case 907: case 908: case 909: case 910: case 911: { int idx = b.id - 900; pendingPlacementKind = 1; pendingPlacementWeaponId = kBodies[idx]; pendingPlacementLabel = kBodyNames[idx]; pickerMode = 0; statusBanner = "HOLDING SUB-HULL: " + pendingPlacementLabel + " - LEFT-CLICK BODY TO FUSE (RMB CANCEL)"; break; }
        case 920: case 921: case 922: case 923: case 924: { int idx = b.id - 920; pendingPlacementKind = 2; pendingPlacementWeaponId = kProps[idx]; pendingPlacementLabel = kPropNames[idx]; pickerMode = 0; statusBanner = "HOLDING DRIVE: " + pendingPlacementLabel + " - LEFT-CLICK BODY TO MOUNT (RMB CANCEL)"; break; }
        case 201: pickerMode = (pickerMode == 1) ? 0 : 1; statusBanner = "SELECT CHASSIS FROM 3D GALLERY"; break;
        case 202: u.bodyScaleX = std::max(1.25f, std::min(3.0f, u.bodyScaleX - 0.15f * dir)); u.bodyScaleY = std::max(1.25f, std::min(3.0f, u.bodyScaleY - 0.15f * dir)); u.bodyScaleZ = std::max(1.25f, std::min(3.0f, u.bodyScaleZ - 0.15f * dir)); syncScaleRules(); break;
        case 203: u.bodyScaleX = std::max(1.25f, std::min(3.0f, u.bodyScaleX + 0.15f * dir)); u.bodyScaleY = std::max(1.25f, std::min(3.0f, u.bodyScaleY + 0.15f * dir)); u.bodyScaleZ = std::max(1.25f, std::min(3.0f, u.bodyScaleZ + 0.15f * dir)); syncScaleRules(); break;
        case 204: u.bodyScaleX = std::max(1.0f, std::min(3.0f, u.bodyScaleX + 0.10f * dir)); syncScaleRules(); break;
        case 205: u.bodyScaleY = std::max(1.0f, std::min(3.0f, u.bodyScaleY + 0.10f * dir)); syncScaleRules(); break;
        case 206: u.bodyScaleZ = std::max(1.0f, std::min(3.0f, u.bodyScaleZ + 0.10f * dir)); syncScaleRules(); break;
        case 207: u.bodyOffsetY -= 2.0f * dir; break; case 208: u.bodyOffsetY += 2.0f * dir; break; case 209: u.bodyOffsetZ -= 2.0f * dir; break; case 210: u.bodyOffsetZ += 2.0f * dir; break;
        case 220: pickerMode = (pickerMode == 2) ? 0 : 2; statusBanner = "SELECT PROPULSION FROM 3D GALLERY"; break;
        case 221: u.matchChassisScale = !u.matchChassisScale; if (u.matchChassisScale) syncScaleRules(); break;
        case 225: u.matchChassisScale = false; u.propScaleX = std::max(1.0f, std::min(3.0f, u.propScaleX - 0.15f * dir)); u.propScaleY = std::max(1.0f, std::min(3.0f, u.propScaleY - 0.15f * dir)); u.propScaleZ = std::max(1.0f, std::min(3.0f, u.propScaleZ - 0.15f * dir)); break;
        case 226: u.matchChassisScale = false; u.propScaleX = std::max(1.0f, std::min(3.0f, u.propScaleX + 0.15f * dir)); u.propScaleY = std::max(1.0f, std::min(3.0f, u.propScaleY + 0.15f * dir)); u.propScaleZ = std::max(1.0f, std::min(3.0f, u.propScaleZ + 0.15f * dir)); break;
        case 227: u.matchChassisScale = false; u.propScaleX = std::max(1.0f, std::min(3.0f, u.propScaleX + 0.10f * dir)); break;
        case 228: u.matchChassisScale = false; u.propScaleY = std::max(1.0f, std::min(3.0f, u.propScaleY + 0.10f * dir)); break;
        case 229: u.matchChassisScale = false; u.propScaleZ = std::max(1.0f, std::min(3.0f, u.propScaleZ + 0.10f * dir)); break;
        case 231: u.propOffsetY -= 2.0f * dir; break; case 232: u.propOffsetY += 2.0f * dir; break; case 233: u.propOffsetZ -= 2.0f * dir; break; case 234: u.propOffsetZ += 2.0f * dir; break;
        case 301: autoSpin = false; previewYaw -= 18.0f * dir; break; case 302: autoSpin = !autoSpin; break; case 303: autoSpin = false; previewYaw += 18.0f * dir; break;
        case 304: previewZoom = std::max(0.55f, std::min(1.85f, previewZoom - 0.15f * dir)); break; case 305: previewZoom = std::max(0.55f, std::min(1.85f, previewZoom + 0.15f * dir)); break;
        case 403: pushUndoState(); u.numTurrets = 0; activeTurretSlot = 0; statusBanner = "CLEARED ALL TURRETS"; break; case 401: u.numTurrets = std::max(0, std::min(12, u.numTurrets - (rightClick ? -1 : 1))); activeTurretSlot = std::min(activeTurretSlot, std::max(0, u.numTurrets - 1)); break;
        case 402: { int maxT = commandAvatarLootMode ? cachedLootTurretCap : ((u.bodyId.rfind("BodyUltra6", 0) == 0 || u.bodyId == "Body14SUP" || u.bodyId == "Body14SUPMk2") ? 6 : 3); u.numTurrets = std::max(0, std::min(maxT, u.numTurrets + (rightClick ? -1 : 1))); break; }
        case 410: case 411: case 412: case 413: case 414: case 415: case 416: case 417: case 418: case 419: activeTurretSlot = b.id - 410; pickerMode = 4; statusBanner = "HARDPOINT M" + std::to_string(activeTurretSlot + 1) + " - SELECT TURRET CATEGORY"; break; case 424: case 425: activeTurretSlot = b.id - 414; pickerMode = 4; statusBanner = "HARDPOINT M" + std::to_string(activeTurretSlot + 1) + " - SELECT TURRET CATEGORY"; break;
        case 426: pickerMode = (pickerMode == 7) ? 0 : 7; statusBanner = "SELECT SUPER-HEAVY MAIN GUN"; break;
        case 420: pickerMode = (pickerMode == 8 || pickerMode == 4 || pickerMode == 5) ? 0 : 8; statusBanner = "SELECT HARDPOINT (M1 - M6) TO EQUIP TURRET"; break;
        case 890: case 891: case 892: case 893: case 894: case 895: case 896: {
            int gIdx = b.id - 890;
            if (commandAvatarEditorMode && !isCampaignStarterWeapon(kMainGuns[gIdx].id)) { statusBanner = std::string("LOCKED MAIN GUN: ") + kMainGuns[gIdx].label + " - RESEARCH REQUIRED"; break; }
            pendingPlacementKind = 0; pendingPlacementWeaponId = kMainGuns[gIdx].id; pendingPlacementLabel = kMainGuns[gIdx].label; pickerMode = 0;
            statusBanner = std::string("ARMED MAIN GUN: ") + pendingPlacementLabel + " - CLICK HULL HARDPOINT TO MOUNT"; break;
        }
        case 421: tr.presetIndex = (tr.presetIndex + (rightClick ? 5 : 1)) % 6; applyTurretPreset(u, activeTurretSlot); statusBanner = std::string("PRESET: ") + kPresetNames[tr.presetIndex]; break;
        case 422: tr.scale = std::max(0.85f, std::min(2.50f, tr.scale - 0.15f * dir)); break;
        case 423: tr.scale = std::max(0.85f, std::min(2.50f, tr.scale + 0.15f * dir)); break;
        case 430: tr.snapX -= 3.0f * dir; break; case 431: tr.snapX += 3.0f * dir; break;
        case 432: tr.snapY -= 3.0f * dir; break; case 433: tr.snapY += 3.0f * dir; break;
        case 434: tr.snapZ -= 3.0f * dir; break; case 435: tr.snapZ += 3.0f * dir; break;
        case 550: {
            if (!pendingPlacementWeaponId.empty() && lastHoverHit.hit) {
                if (pendingPlacementKind == 1) {
                    if (u.numExtraHulls < 4) {
                        u.extraHulls[u.numExtraHulls++] = { pendingPlacementWeaponId, u.bodyScaleX, u.bodyScaleY, u.bodyScaleZ, lastGhostSnap.x, lastGhostSnap.y, lastGhostSnap.z, pendingHullYaw };
                        statusBanner = "FUSED SUB-HULL: " + pendingPlacementLabel + " (" + std::to_string(u.numExtraHulls) + "/4)";
                    } else { statusBanner = "MAX 4 SUB-HULLS REACHED"; }
                } else if (pendingPlacementKind == 2) {
                    u.propId = pendingPlacementWeaponId;
                    float minFlank = (u.bodyId == "BodyUltra6") ? 64.0f : 14.0f;
                    float maxFlank = (u.bodyId == "BodyUltra6") ? 104.0f : 38.0f;
                    u.propOffsetY = (pendingPlacementWeaponId == "hover01") ? -4.0f : std::max(minFlank, std::min(maxFlank, std::fabs(lastHoverHit.x)));
                    u.propOffsetZ = (u.bodyId == "BodyUltra6") ? -4.0f : lastHoverHit.z;
                    statusBanner = (pendingPlacementWeaponId == "hover01") ? "SNAPPED HOVER SKIRT UNDERNEATH HULL" : ("SNAPPED " + pendingPlacementLabel + " SYMMETRICALLY TO BOTH FLANKS");
                } else {
                    int targetSlot = activeTurretSlot, occ = -1;
                    if (pendingPlacementWeaponId.rfind("MainGun-", 0) == 0) {
                        for (int t = 0; t < u.numTurrets; ++t) if (u.turrets[t].weaponId.rfind("MainGun-", 0) == 0) { occ = t; break; }
                    }
                    if (occ < 0) {
                        for (int t = 0; t < u.numTurrets; ++t) if (std::hypot(u.turrets[t].snapX - lastHoverHit.x, u.turrets[t].snapZ - lastHoverHit.z) < 5.5f) { occ = t; break; }
                    }
                    int maxT = commandAvatarLootMode ? cachedLootTurretCap : ((u.bodyId.rfind("BodyUltra6", 0) == 0 || u.bodyId == "Body14SUP" || u.bodyId == "Body14SUPMk2") ? 6 : 3);
                    if (occ >= 0) targetSlot = occ;
                    else if (u.numTurrets < maxT) { targetSlot = u.numTurrets; u.numTurrets++; }
                    activeTurretSlot = targetSlot; auto& sr = u.turrets[targetSlot];
                    sr.nodeIndex = -1; sr.weaponId = pendingPlacementWeaponId; sr.snapX = lastHoverHit.x; sr.snapY = lastHoverHit.y; sr.snapZ = lastHoverHit.z; sr.pitch = lastHoverHit.pitch; sr.roll = lastHoverHit.roll;
                    if (commandAvatarLootMode && pendingLootUid > 0) {
                        for (int sl = 0; sl < 12; ++sl) if (lootEquippedMountUid[sl] == pendingLootUid) lootEquippedMountUid[sl] = 0;
                        lootEquippedMountUid[targetSlot] = pendingLootUid;
                        auto& g = getUsaCampaignState().general;
                        if (pendingPlacementWeaponId.rfind("MainGun-", 0) == 0) g.equippedMainGunId = pendingPlacementWeaponId;
                        for (int sl = 0; sl < 12; ++sl) g.equippedSlotUid[sl] = lootEquippedMountUid[sl];
                        getUsaCampaignState().saveToPhysfs();
                        pendingLootUid = 0;
                    }
                    statusBanner = "PLACED " + pendingPlacementLabel + " ON MOUNT " + std::to_string(targetSlot + 1);
                }
                pendingPlacementWeaponId.clear(); pendingPlacementKind = 0;
            }
            break;
        }
        case 699: deleteConfirmIdx = -1; pickerMode = 0; break;
        case 898: pickerMode = 4; statusBanner = "SELECT WEAPON OR UTILITY CATEGORY"; break;
        case 800: case 801: case 802: case 803: case 804: case 805: case 806: case 807: { int cat = b.id - 800; if (commandAvatarEditorMode && !isCampaignStarterCategory(cat)) { statusBanner = "LOCKED IN CAMPAIGN - RESEARCH REQUIRED"; break; } selectedWeaponCategory = cat; pickerMode = 5; statusBanner = std::string("CATEGORY: ") + kCatNames[selectedWeaponCategory]; break; } case 790: if (deleteConfirmIdx >= 0 && deleteConfirmIdx < static_cast<int>(blueprints.size())) { statusBanner = "DELETED DESIGN: " + blueprints[deleteConfirmIdx].name; blueprints.erase(blueprints.begin() + deleteConfirmIdx); usaSaveSuperHeavyBlueprints(); } deleteConfirmIdx = -1; break; case 791: deleteConfirmIdx = -1; break;
        case 600: case 601: case 602: case 603: case 604: case 605: case 606: case 607: case 608: case 609: case 610: case 611: case 612: case 613: case 614: case 615: { int idx = b.id - 600; if ((pickerMode == 6 || bodyBuilderMode) && !u.bodyId.empty()) { pendingPlacementKind = 1; pendingPlacementWeaponId = kBodies[idx]; pendingPlacementLabel = kBodyNames[idx]; pickerMode = 0; statusBanner = std::string("HOLDING SUB-HULL: ") + kBodyNames[idx] + " - LEFT-CLICK BODY TO FUSE (RMB CANCEL)"; } else { u.bodyId = kBodies[idx]; applyHullVariantLayout(u, u.hullVariant); applyHullVariantLayout(u, u.hullVariant); pickerMode = 0; statusBanner = std::string("EQUIPPED HULL: ") + kBodyNames[idx]; } break; }
        case 650: case 651: case 652: case 653: case 654: { int idx = b.id - 650; if (commandAvatarEditorMode && !isCampaignStarterProp(kProps[idx])) { statusBanner = std::string("LOCKED PROPULSION: ") + kPropNames[idx] + " - RESEARCH REQUIRED"; break; } u.propId = kProps[idx]; pickerMode = 0; applyHullVariantLayout(u, 0); statusBanner = std::string("EQUIPPED DRIVE: ") + kPropNames[idx]; break; }
                case 930: case 931: case 932: case 933: case 934: case 935: case 936: lootArmoryCategory = b.id - 931; break;
                        default: if (b.id >= 2000) {
            int delIdx = b.id - 2000;
            auto& g = getUsaCampaignState().general;
            if (delIdx >= 0 && delIdx < static_cast<int>(g.weaponInventory.size())) {
                int delUid = g.weaponInventory[delIdx].uid;
                std::string delName = g.weaponInventory[delIdx].displayName;
                for (int sl = 0; sl < 12; ++sl) {
                    if (g.equippedSlotUid[sl] == delUid) g.equippedSlotUid[sl] = 0;
                    if (lootEquippedMountUid[sl] == delUid) lootEquippedMountUid[sl] = 0;
                }
                if (pendingLootUid == delUid) { pendingLootUid = 0; pendingPlacementWeaponId.clear(); }
                g.weaponInventory.erase(g.weaponInventory.begin() + delIdx);
                getUsaCampaignState().saveToPhysfs();
                statusBanner = "DELETED LOOT ITEM: " + delName;
            }
        } else if (b.id >= 970 && b.id < 980) {
            int depIdx = b.id - 970;
            if (depIdx >= 0 && depIdx < static_cast<int>(blueprints.size())) {
                activeDesign = blueprints[depIdx];
                if (activeDesign.bodyId.rfind("BodyUltra6", 0) != 0) activeDesign.bodyId = "BodyUltra6";
                if (activeDesign.propId.empty()) activeDesign.propId = "tracked01";
                ensureLeviathanBodyIMD(findBodyIndexDirect(activeDesign.bodyId), activeDesign.bodyId);
                snapLeviathanTurretsToDeck(activeDesign);
                cachedLootTurretCap = (activeDesign.hullVariant >= 3 || activeDesign.numTurrets > 6 || activeDesign.name.find("Strider") != std::string::npos || activeDesign.name.find("STRIDER") != std::string::npos) ? 12 : usaGetAvatarTurretCapacity();
                activeTurretSlot = 0; pickerMode = 0; pendingPlacementWeaponId.clear(); pendingLootUid = 0;
                statusBanner = "SELECTED DEPLOYED AVATAR #" + std::to_string(depIdx + 1) + ": " + activeDesign.name;
            }
        } else if (b.id >= 950 && b.id < 970) {
            int invIdx = b.id - 950;
            const auto& inv = getUsaCampaignState().general.weaponInventory;
            if (invIdx >= 0 && invIdx < static_cast<int>(inv.size())) {
                const auto& it = inv[invIdx];
                pendingPlacementKind = 0; pendingPlacementWeaponId = it.weaponId; pendingPlacementLabel = it.displayName; pendingLootUid = it.uid; pickerMode = 0;
                statusBanner = std::string("ARMED LOOT: [") + usaGetRarityName(it.rarity) + "] " + it.displayName + " — LEFT-CLICK 3D HULL TO PLACE";
            }
        } else if (b.id >= 810 && b.id < 890) { int mIdx = b.id - 810; if (commandAvatarEditorMode && !isCampaignStarterWeapon(kTurretModules[mIdx].id)) { statusBanner = std::string("LOCKED WEAPON: ") + kTurretModules[mIdx].label + " - RESEARCH REQUIRED"; break; } pendingPlacementKind = 0; pendingPlacementWeaponId = kTurretModules[mIdx].id; pendingPlacementLabel = kTurretModules[mIdx].label; pickerMode = 0; statusBanner = std::string("ARMED: ") + pendingPlacementLabel + " - CLICK ANY GLOWING HULL SNAP POINT TO MOUNT"; } else if (b.id >= 750 && b.id < 750 + static_cast<int>(blueprints.size())) { deleteConfirmIdx = b.id - 750; } else if (deleteConfirmIdx < 0 && b.id >= 700 && b.id < 700 + static_cast<int>(blueprints.size())) { activeDesign = blueprints[b.id - 700]; ensureLeviathanBodyIMD(findBodyIndexDirect(activeDesign.bodyId), activeDesign.bodyId); snapLeviathanTurretsToDeck(activeDesign); if (commandAvatarEditorMode) { getUsaCampaignState().general.bodyId = activeDesign.bodyId; getUsaCampaignState().general.propId = activeDesign.propId; usaSaveCommandAvatarBlueprint(activeDesign); getUsaCampaignState().saveToPhysfs(); } activeTurretSlot = 0; pickerMode = 0; statusBanner = "LOADED SAVED DESIGN: " + activeDesign.name; } break;
        }
        return true;
    }
    return true;
}
void usaLaunchSimulatorArena()
{
    if (!activeDesign.bodyId.empty() && !activeDesign.propId.empty()) { usaSimulatorClassName = activeDesign.name; }
    bUsaSimulatorMode = true; bUsaPrebattle = false; bUsaStripVanillaLobby = true; bUsaSessionActive = true;
    uint32_t simSeed = static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count() & 0xFFFFFu) | 1u;
    WzMapGenParams genParams{};
    genParams.seed = simSeed; genParams.width = 144; genParams.height = 144; genParams.players = 2;
    genParams.tileset = 0; genParams.symmetry = 0; genParams.water_spawns = 1;
    genParams.scavengers = 0; genParams.scavenger_bases = 0; genParams.height_levels = 5;
    genParams.base_oil = 4; genParams.extra_oil = 10; genParams.trucks_per_player = 0;
    genParams.feature_density = 45; genParams.height_variation = 40; genParams.flatness = 55;
    std::string genMapName = "USA_SIM_" + std::to_string(simSeed & 0xFFFFu);
    clearSpecialInMemoryMap();
    uint8_t* memPtr = nullptr; size_t memLen = 0; LEVEL_DATASET* psLev = nullptr;
    extern LEVEL_LIST psLevels;
    if (wz_generate_map_mem(genParams, genMapName.c_str(), &memPtr, &memLen) == 0 && memPtr != nullptr && memLen > 0) {
        std::vector<uint8_t> wzBytes(memPtr, memPtr + memLen);
        wz_free_map_mem(memPtr, memLen);
        if (setSpecialInMemoryMap(std::move(wzBytes))) {
            for (LEVEL_DATASET* lv : psLevels) {
                if (lv && lv->realFileName != nullptr && std::string(lv->realFileName).rfind("<in-memory>::mapArchive::", 0) == 0) { psLev = lv; break; }
            }
        }
    }
    std::string resolvedMap = psLev ? psLev->pName : genMapName;
    std::string jStr = "{\n  \"challenge\": {\n    \"name\": \"Unit Class Simulator Arena\",\n    \"map\": \"" + resolvedMap + "\",\n    \"maxPlayers\": 2,\n    \"scavengers\": false,\n    \"allowPositionChange\": false,\n    \"bases\": 0,\n    \"powerLevel\": 2,\n    \"alliances\": 0,\n    \"techLevel\": 3,\n    \"player_0\": { \"name\": \"The Project\", \"team\": 0, \"position\": 0, \"colour\": 0 },\n    \"player_1\": { \"name\": \"Simulator Range\", \"team\": 1, \"position\": 1, \"colour\": 7 }\n  }\n}\n";
    PHYSFS_mkdir("tests");
    if (PHYSFS_File* sf = PHYSFS_openWrite("tests/usa_sim.flag")) { PHYSFS_writeBytes(sf, "1", 1); PHYSFS_close(sf); }
    if (PHYSFS_File* f = PHYSFS_openWrite("tests/usa.json")) { PHYSFS_writeBytes(f, jStr.data(), jStr.size()); PHYSFS_close(f); }
    std::string bStr = "{\n  \"stateName\": \"COMBAT TEST ARENA (USA_SIM)\",\n  \"factionName\": \"Simulator Range\",\n  \"mapName\": \"" + resolvedMap + "\",\n  \"mode\": \"simulator\",\n  \"turn\": 1,\n  \"power\": 50000\n}\n";
    if (PHYSFS_File* bf = PHYSFS_openWrite("tests/usa_briefing.json")) { PHYSFS_writeBytes(bf, bStr.data(), bStr.size()); PHYSFS_close(bf); }
    usaSetSkirmishTestName("usa.json"); challengeName = "usa.json";
    setHostLaunch(HostLaunch::Skirmish);
    sstrcpy(game.map, resolvedMap.c_str());
    game.hash = psLev ? psLev->realFileHash : levGetMapNameHash(game.map);
    game.maxPlayers = 2; game.base = CAMP_CLEAN; game.scavengers = false;
    bMultiPlayer = true; ingame.side = InGameSide::HOST_OR_SINGLEPLAYER; game.type = LEVEL_TYPE::SKIRMISH;
    changeTitleMode(TITLE); changeTitleUI(std::make_shared<WzMultiplayerOptionsTitleUI>(wzTitleUICurrent));
}
void usaDrawRotatingWeapon3D(const std::string& weaponId, int cx, int cy, float yawRad, int teamCol)
{
    if (weaponId.empty()) return;
    int wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(weaponId));
    if (wi < 0 || wi >= static_cast<int>(asWeaponStats.size()) || !asWeaponStats[wi].pIMD) {
        usaEnsureOverworldDesignAssets();
        wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(weaponId));
    }
    if (wi < 0 || wi >= static_cast<int>(asWeaponStats.size())) return;
    const iIMDBaseShape* mSh = asWeaponStats[wi].pMountGraphic;
    const iIMDBaseShape* wSh = asWeaponStats[wi].pIMD;
    if (!wSh && !mSh) return;
    const iIMDShape* rootImd = wSh ? wSh->displayModel() : mSh->displayModel();
    float rad = (rootImd && rootImd->radius > 6) ? static_cast<float>(rootImd->radius) : 34.0f;
    float fitFactor = std::min(2.15f, std::max(0.85f, 56.0f / rad));
    pie_Begin3DScene();
    pie_SetGeometricOffset(cx, cy + 10);
    glm::mat4 rMat = glm::translate(glm::vec3(0.f, 0.f, 680.f)) * glm::rotate(-0.42f, glm::vec3(1.f, 0.f, 0.f)) * glm::rotate(yawRad, glm::vec3(0.f, 1.f, 0.f)) * glm::scale(glm::vec3((DROID_BUT_SCALE * fitFactor) / 100.0f));
    auto draw3dW = [&](const iIMDBaseShape* bSh) {
        if (!bSh) return;
        for (const iIMDShape* imd = bSh->displayModel(); imd != nullptr; imd = imd->next.get())
            pie_Draw3DButton(imd, imd->getTeamColourForModel(getPlayerColour(teamCol)), rMat, glm::mat4(1.f));
    };
    draw3dW(mSh);
    draw3dW(wSh);
    pie_BeginInterface();
    pie_SetGeometricOffset(pie_GetVideoBufferWidth() / 2, pie_GetVideoBufferHeight() / 2);
}