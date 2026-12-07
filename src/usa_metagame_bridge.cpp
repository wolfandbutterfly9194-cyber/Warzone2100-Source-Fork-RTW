#include <unordered_map>
static std::unordered_map<uint32_t, float> sDroidPrintProgressMap;
float usaGetDroidPrintProgress(uint32_t droidId) {
    auto it = sDroidPrintProgressMap.find(droidId);
    return (it != sDroidPrintProgressMap.end()) ? it->second : 1.0f;
}
#include "effects.h"
#include <array>
#include "projectile.h"
#include "display3d.h"
#include "usa_unit_editor.h"
extern int usaBeachheadLzX, usaBeachheadLzY;
#include "usa_battle_setup.h"
#include "fpath.h"
#include <chrono>
#include <cstdio>
#include <SDL3/SDL_events.h>
#include "usa_metagame_bridge.h"
#include "usa_overworld_ui.h"
#include "usa_battle_setup.h"
#include "usa_campaign_state.h"
#include "template.h"
#include "design.h"
#include "lib/ivis_opengl/piestate.h"
#include "lib/framework/frameresource.h"
#include "intimage.h"
#include "component.h"
#include "init.h"
#include "levels.h"
#include "structure.h"
#include "combat.h"
#include "research.h"
#include "lib/widget/widget.h"
#include <physfs.h>
#include "hci.h"
#include "loop.h"
bool bUsaEndSimRequest = false; bool bUsaReturnToEditorAfterSim = false;
#include "frontend.h"
#include "usa_overworld_ui.h"
#include "usa_battle_setup.h"

#include "lib/framework/frame.h"
#include "lib/framework/input.h"
#include "lib/framework/physfs_ext.h"
#include "lib/ivis_opengl/pieblitfunc.h"
#include "lib/ivis_opengl/screen.h"
#include "lib/widget/widget.h"
#include "lib/widget/form.h"
#include "lib/widget/label.h"
#include "lib/widget/button.h"

#include "hci.h"
#include "loop.h"
#include "frontend.h"
#include "advvis.h"
#include "visibility.h"
#include "qtscript.h"
#include "keybind.h"
extern bool godMode;
extern bool radarPermitted;
#include "objmem.h"
#include "structure.h"
#include "combat.h"
#include "droid.h"
#include "map.h"
#include "order.h"
#include "power.h"
#include <sstream>
#include "intdisplay.h"
#include "multiplay.h"
#include "multiint.h"
#include "frontend.h"
#include "main.h"
#include "titleui/titleui.h"
#include "clparse.h"

#include <nlohmann/json.hpp>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

bool scavRallyPending = false;
int scavWaveNumber = 1;
std::chrono::steady_clock::time_point scavRallyStartTime;


void dispatchOpforOrders(bool stageAtRally);

void usaProduceOpforUnits(bool isScav);
bool bUsaPrebattle = false;
bool bUsaStripVanillaLobby = (USA_RESTORE_VANILLA_SKIRMISH == 0);
bool bUsaSessionActive = false;
bool bUsaGeneralDesignMode = false;
UsaOverworldDesignMode usaOverworldDesignMode = UsaOverworldDesignMode::NONE;

namespace
{
    bool usaEnsureOverworldDesignAssetsInternal()
    {
        int b14 = getCompFromID(COMP_BODY, WzString::fromUtf8("Body14SUP"));
        int w0 = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("wheeled01"));
        int mg = getCompFromID(COMP_WEAPON, WzString::fromUtf8("MG3Mk1"));
        bool modelsLoaded = !asBodyStats.empty() && !asPropulsionStats.empty() && !asWeaponStats.empty()
                         && asBodyStats[0].pIMD != nullptr
                         && asPropulsionStats[0].pIMD != nullptr
                         && asWeaponStats[0].pIMD != nullptr
                         && b14 >= 0 && asBodyStats[b14].pIMD != nullptr
                         && w0 >= 0 && asPropulsionStats[w0].pIMD != nullptr
                         && mg >= 0 && asWeaponStats[mg].pIMD != nullptr;
        if (modelsLoaded) return true;

        rebuildSearchPath(mod_multiplay, true);
        for (int blk = 1; blk <= 4; ++blk) { resReleaseBlockData(blk); }
        resLoad("wrf/vidmem3.wrf", 1);
        resLoad("wrf/basic.wrf", 2);
        resLoad("wrf/stats.wrf", 3);
        resLoad("wrf/camres.wrf", 4);
        if (IntImages == nullptr) imageInitBitmaps();
        auto allocList = [](COMPONENT_TYPE t, size_t n) {
            if (apCompLists[0][t] == nullptr && n > 0) { apCompLists[0][t] = new UBYTE[n]; }
            if (apCompLists[0][t] != nullptr && n > 0) { std::memset(apCompLists[0][t], AVAILABLE, n); }
        };
        allocList(COMP_BODY, asBodyStats.size());
        allocList(COMP_PROPULSION, asPropulsionStats.size());
        allocList(COMP_WEAPON, asWeaponStats.size());
        allocList(COMP_SENSOR, asSensorStats.size());
        allocList(COMP_ECM, asECMStats.size());
        allocList(COMP_CONSTRUCT, asConstructStats.size());
        allocList(COMP_REPAIRUNIT, asRepairStats.size());
        allocList(COMP_BRAIN, asBrainStats.size());
        selectedPlayer = 0;
        return !asBodyStats.empty();
    }
}

void usaOpenOverworldDesigner(UsaOverworldDesignMode mode)
{
    if (!usaEnsureOverworldDesignAssetsInternal()) return;
    if (usaOverworldDesignMode != UsaOverworldDesignMode::NONE)
    {
        intRemoveDesign();
    }
    usaOverworldDesignMode = mode;
    bUsaGeneralDesignMode = (mode == UsaOverworldDesignMode::GENERAL_DESIGN);
    bMultiPlayer = true;
    intAddDesign(true);
    intProcessDesign(IDDES_TEMPLSTART);
    widgReveal(psWScreen, IDDES_STOREBUTTON); widgSetButtonState(psWScreen, IDDES_STOREBUTTON, 0);
    widgReveal(psWScreen, IDDES_FORM);
}

void usaCloseOverworldDesigner()
{
    if (usaOverworldDesignMode != UsaOverworldDesignMode::NONE)
    {
        usaOverworldDesignMode = UsaOverworldDesignMode::NONE;
        bUsaGeneralDesignMode = false;
        intRemoveDesign();
    }
}
bool bUsaExitDesignToMap = false;

namespace
{
	constexpr UDWORD ID_USA_PANEL = 91000;
	constexpr UDWORD ID_USA_BTN_LAUNCH = 91001;
	constexpr UDWORD ID_USA_BTN_ABORT = 91002;
	constexpr UDWORD ID_USA_INGAME_SAVEEXIT = 91005;

	bool screenInitialized = false;
	bool inGameHudAttached = false;
	bool isBaseBuildMode = false;

	struct BriefingData
	{
		std::string stateName = "UNKNOWN SECTOR";
		std::string factionName = "HOSTILE FORCES";
		std::string mapName = "Sk-HighGround";
		std::string mode = "battle";
		int turn = 1;
		int power = 1500;
		std::vector<std::string> techs;
		std::vector<std::string> squad;
	};

	BriefingData loadBriefingJson()
	{
		BriefingData data;
		if (!PHYSFS_exists("tests/usa_briefing.json")) return data;

		PHYSFS_File* file = PHYSFS_openRead("tests/usa_briefing.json");
		if (!file) return data;

		PHYSFS_sint64 len = PHYSFS_fileLength(file);
		std::string rawJson;
		if (len > 0)
		{
			rawJson.resize(static_cast<size_t>(len));
			PHYSFS_readBytes(file, rawJson.data(), static_cast<PHYSFS_uint64>(len));
		}
		PHYSFS_close(file);

		if (rawJson.empty()) return data;

		try
		{
			auto j = nlohmann::json::parse(rawJson);
			data.stateName = j.value("stateName", data.stateName);
			data.factionName = j.value("factionName", data.factionName);
			data.mapName = j.value("mapName", data.mapName);
			data.mode = j.value("mode", data.mode);
			data.turn = j.value("turn", 1);
			data.power = j.value("power", 1500);

			if (j.contains("techs") && j["techs"].is_array())
			{
				for (const auto& t : j["techs"]) data.techs.push_back(t.get<std::string>());
			}
			if (j.contains("squad") && j["squad"].is_array())
			{
				for (const auto& s : j["squad"]) data.squad.push_back(s.get<std::string>());
			}
		}
		catch (...)
		{
			debug(LOG_WARNING, "USA Prebattle: Failed to parse tests/usa_briefing.json");
		}
		return data;
	}

	void makeBriefingLabel(const std::shared_ptr<WIDGET>& parent, int x, int y, int w, int h, const std::string& text, WzTextAlignment align = WLAB_ALIGNLEFT, PIELIGHT color = WZCOL_TEXT_BRIGHT)
	{
		auto lbl = std::make_shared<W_LABEL>();
		parent->attach(lbl);
		lbl->setGeometry(x, y, w, h);
		lbl->setString(WzString::fromUtf8(text));
		lbl->setTextAlignment(align);
		lbl->setFont(font_regular, color);
	}

	void makeStyledButton(UDWORD parentFormId, UDWORD id, int x, int y, int w, int h, const std::string& label, bool disabled = false)
	{
		W_BUTINIT sButInit;
		sButInit.formID = parentFormId;
		sButInit.id = id;
		sButInit.x = static_cast<short>(x);
		sButInit.y = static_cast<short>(y);
		sButInit.width = static_cast<uint16_t>(w);
		sButInit.height = static_cast<uint16_t>(h);
		sButInit.style = WBUT_TXTCENTRE | (disabled ? WBUT_DISABLE : 0);
		sButInit.FontID = font_medium;
		sButInit.pText = label.c_str();
		sButInit.pDisplay = displayTextOption;
		sButInit.pUserData = new DisplayTextOptionCache();
		sButInit.onDelete = [](WIDGET* psWidget) {
			delete static_cast<DisplayTextOptionCache*>(psWidget->pUserData);
			psWidget->pUserData = nullptr;
			};

		widgAddButton(psWScreen, &sButInit);
	}
}
static bool combatTimerStarted = false; static bool opforTriggeredNow = false; static int lastShownSec = -1; void usaResetPrebattleScreen() { screenInitialized = false; combatTimerStarted = false; inGameHudAttached = false; extern bool usaLzSelectionPending; extern int usaScavAwarenessSeconds; usaLzSelectionPending = false; usaScavAwarenessSeconds = 0; opforTriggeredNow = false; lastShownSec = -1; }
void startUsaPrebattleScreen()
{
    if (screenInitialized) return;
    widgDelete(psWScreen, FRONTEND_BOTFORM);
    widgDelete(psWScreen, FRONTEND_TOPFORM);
    usaInitOverworldUi();
    screenInitialized = true;
}

void runUsaPrebattleTick()
{
    if (!screenInitialized) startUsaPrebattleScreen();
    if (usaOverworldDesignMode != UsaOverworldDesignMode::NONE)
    {
        if (keyPressed(KEY_ESC))
        {
            usaCloseOverworldDesigner();
            renderUsaOverworldUi();
            return;
        }
        pie_BoxFill(0, 0, static_cast<int>(screenWidth), static_cast<int>(screenHeight), pal_RGBA(14, 20, 30, 255));
        WidgetTriggers const &triggers = widgRunScreen(psWScreen);
        for (const auto &trigger : triggers)
        {
            if (trigger.widget != nullptr)
            {
                intProcessDesign(trigger.widget->id);
            }
        }
        intRunDesign();
        widgDisplayScreen(psWScreen);
        return;
    }
    if (!runUsaOverworldUi()) { screenInitialized = false; return; }
    renderUsaOverworldUi();
}
void saveUsaBaseSnapshotAndExit()
{
    std::ostringstream out;
    out << "USA_SNAPSHOT_BEGIN POWER=" << static_cast<int>(getPower(0)) << "\n";

    for (const auto& psStruct : apsStructLists.at(0))
    {
        if (psStruct != nullptr && !psStruct->died && psStruct->status == SS_BUILT && psStruct->pStructureType != nullptr)
        {
            int tx = psStruct->pos.x / 128;
            int ty = psStruct->pos.y / 128;
            out << "USA_STRUCT|" << psStruct->pStructureType->id.toUtf8() << " " << tx << " " << ty << "\n";
        }
    }

    for (const auto& psDroid : apsDroidLists.at(0))
    {
        if (psDroid != nullptr && !psDroid->died)
        {
            const auto* bodyStats = psDroid->getBodyStats();
            const auto* propStats = psDroid->getPropulsionStats();
            const auto* weapStats = (psDroid->numWeaps > 0) ? psDroid->getWeaponStats(0) : nullptr;

            std::string bodyId = bodyStats ? bodyStats->id.toUtf8() : "Body1REC";
            std::string propId = propStats ? propStats->id.toUtf8() : "wheeled01";
            std::string weapId = weapStats ? weapStats->id.toUtf8() : "Spade1Mk1";

            int tx = psDroid->pos.x / 128;
            int ty = psDroid->pos.y / 128;
            out << "USA_DROID|" << bodyId << " " << propId << " " << weapId << " " << tx << " " << ty << "\n";
        }
    }

    std::string payload = out.str();
    PHYSFS_File* f = PHYSFS_openWrite("tests/usa_base_snapshot.txt");
    if (f != nullptr)
    {
        PHYSFS_writeBytes(f, payload.data(), payload.size());
        PHYSFS_close(f);
    }

    usaExportSessionResults(true);
    debug(LOG_INFO, "USA_HUD_SAVE_EXIT_TRIGGERED");
    fflush(nullptr);
    bUsaSessionActive = false;
    bUsaPrebattle = true;
    screenInitialized = false;
    changeTitleMode(TITLE);
}

static std::chrono::steady_clock::time_point combatStartTime;

void triggerOpforAttackNow()
{
    

    

    if (opforTriggeredNow)
    {
        return;
    }
    opforTriggeredNow = true;
    triggerEventChat(0, -1, "USA_ATTACK_NOW"); PHYSFS_File* f = PHYSFS_openWrite("challenges/usa_opfor_trigger.flag");
    if (f != nullptr)
    {
        const char* msg = "opforCountdownSec = 0;\n";
        PHYSFS_writeBytes(f, msg, 23);
        PHYSFS_close(f);
    }
    WIDGET* statusBtn = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT);
    if (statusBtn != nullptr)
    {
        static_cast<W_BUTTON*>(statusBtn)->setString("OPFOR AWARE // HOSTILES ADVANCING");
    }
    WIDGET* atkBtn = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT + 1);
    if (atkBtn != nullptr)
    {
        widgSetButtonState(psWScreen, ID_USA_INGAME_SAVEEXIT + 1, WBUT_DISABLE);
    }
}

int usaScavAwarenessSeconds = 0;
static UDWORD scavUnawareStartTick = 0;
static bool scavAwareOfPlayer = false;
static int scavWaveIndex = 1;
static bool scavWaveAttacking = false;
static std::vector<std::tuple<std::string, int, int>> initialScavCoreStructs;

void usaProduceOpforUnits(bool isScav, size_t targetCap, bool produceBuilders)
{
    static int waveRound = 0;
    waveRound++;
    static std::vector<DROID_TEMPLATE*> scavTemplates;
    static DROID_TEMPLATE* scavBuilderTmpl = nullptr;

    if (isScav)
    {
        if (scavTemplates.empty())
        {
            struct ScavDef { const char* name; const char* body; const char* prop; const char* weap; };
            static const ScavDef defs[] = {
                { "Scav Trike", "B4body-sml-trike01", "BaBaProp", "BaBaMG" },
                { "Scav Buggy", "B3body-sml-buggy01", "BaBaProp", "BaBaMG" },
                { "Scav Rocket Buggy", "B3bodyRKbuggy01", "BaBaProp", "BabaPitRocket" },
                { "Scav Cannon Truck", "ScavTruckBody", "BaBaProp", "BaBaCannon" },
                { "Scav Raider", "B1BaBaPerson01", "BaBaLegs", "BaBaMG" },
                { "Scav Rocketeer", "B1BaBaPerson01-Ultimate", "BaBaLegs", "BabaPitRocket" }
            };
            for (const auto& sd : defs)
            {
                DROID_TEMPLATE* found = nullptr;
                enumerateTemplates(1, [&](DROID_TEMPLATE* psT) {
                    if (psT && psT->name.toUtf8() == sd.name) { found = psT; return false; }
                    return true;
                });
                if (found == nullptr)
                {
                    int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(sd.body));
                    int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(sd.prop));
                    int wIdx = getCompFromID(COMP_WEAPON, WzString::fromUtf8(sd.weap));
                    if (bIdx < 0) bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("Body1REC"));
                    if (pIdx < 0) pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("wheeled01"));
                    if (wIdx < 0) wIdx = getCompFromID(COMP_WEAPON, WzString::fromUtf8("MG1Mk1"));
                    if (bIdx >= 0 && pIdx >= 0)
                    {
                        auto tmpl = std::make_unique<DROID_TEMPLATE>();
                        static int opforSeq = 0;
                        tmpl->name = WzString::fromUtf8(sd.name);
                        tmpl->id = WzString::fromUtf8("SimScav_" + std::to_string(++opforSeq));
                        for (int c = 0; c < DROID_MAXCOMP; ++c) tmpl->asParts[c] = 0;
                        tmpl->asParts[COMP_BODY] = bIdx;
                        tmpl->asParts[COMP_PROPULSION] = pIdx;
                        if (wIdx >= 0) { tmpl->numWeaps = 1; *(tmpl->asWeaps) = wIdx; }
                        tmpl->droidType = droidTemplateType(tmpl.get());
                        found = addTemplate(1, std::move(tmpl));
                    }
                }
                if (found != nullptr) scavTemplates.push_back(found);
            }
        }
        if (scavBuilderTmpl == nullptr)
        {
            int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("ScavTruckBody"));
            if (bIdx < 0) bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("B1BaBaPerson01"));
            int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("BaBaProp"));
            if (pIdx < 0) pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("BaBaLegs"));
            int cIdx = getCompFromID(COMP_CONSTRUCT, WzString::fromUtf8("Spade1Mk1"));
            if (bIdx >= 0 && pIdx >= 0 && cIdx >= 0)
            {
                auto tmpl = std::make_unique<DROID_TEMPLATE>();
                tmpl->name = WzString::fromUtf8("Scav Engineer");
                tmpl->id = WzString::fromUtf8("ScavEngineerTmpl");
                for (int c = 0; c < DROID_MAXCOMP; ++c) tmpl->asParts[c] = 0;
                tmpl->asParts[COMP_BODY] = bIdx;
                tmpl->asParts[COMP_PROPULSION] = pIdx;
                tmpl->asParts[COMP_CONSTRUCT] = cIdx;
                tmpl->droidType = DROID_CONSTRUCT;
                scavBuilderTmpl = addTemplate(1, std::move(tmpl));
            }
        }
    }

    size_t curCombat = 0, curBuilders = 0;
    for (DROID* d : apsDroidLists.at(1))
    {
        if (!d || d->died) continue;
        if (d->droidType == DROID_CONSTRUCT) curBuilders++;
        else curCombat++;
    }

    int fIdx = 0;
    for (STRUCTURE* psStruct : apsStructLists.at(1))
    {
        if (!psStruct || psStruct->died || psStruct->status != SS_BUILT) continue;
        if (!psStruct->isFactory() && psStruct->pStructureType->id.toUtf8() != "A0BaBaFactory") continue;
        if (!psStruct->pFunctionality || psStruct->pFunctionality->factory.psSubject != nullptr) continue;

        if (!isScav)
        {
            std::vector<DROID_TEMPLATE*> avail = fillTemplateList(psStruct);
            std::vector<DROID_TEMPLATE*> combat;
            for (DROID_TEMPLATE* t : avail)
                if (t && t->droidType != DROID_CONSTRUCT && t->droidType != DROID_TRANSPORTER && t->droidType != DROID_SUPERTRANSPORTER)
                    combat.push_back(t);
            if (!combat.empty())
                structSetManufacture(psStruct, combat.at((fIdx + waveRound) % combat.size()), ModeImmediate);
        }
        else
        {
            for (UDWORD si = 0; si < numStructureStats; ++si)
                if (asStructureStats[si].id == psStruct->pStructureType->id) { asStructureStats[si].upgrade[1].production = 180; break; }
            if (produceBuilders && scavBuilderTmpl != nullptr && curBuilders < 6)
            {
                structSetManufacture(psStruct, scavBuilderTmpl, ModeImmediate);
                curBuilders++;
            }
            else if (!scavTemplates.empty() && curCombat < targetCap)
            {
                structSetManufacture(psStruct, scavTemplates[(fIdx + waveRound) % scavTemplates.size()], ModeImmediate);
                curCombat++;
            }
        }
        fIdx++;
    }
}
void usaProduceOpforUnits(bool isScav) { usaProduceOpforUnits(isScav, 50, false); }
void dispatchOpforOrders(bool attackAll)
{
    std::vector<BASE_OBJECT*> p0Targets;
    for (STRUCTURE* psStruct : apsStructLists.at(0))
        if (psStruct && !psStruct->died) p0Targets.push_back(psStruct);
    for (DROID* psD : apsDroidLists.at(0))
        if (psD && !psD->died && psD->droidType != DROID_TRANSPORTER && psD->droidType != DROID_SUPERTRANSPORTER) p0Targets.push_back(psD);
    if (p0Targets.empty()) return;

    int idx = 0;
    for (DROID* psEnemy : apsDroidLists.at(1))
    {
        if (!psEnemy || psEnemy->died || psEnemy->droidType == DROID_CONSTRUCT) continue;
        if (attackAll)
        {
            if (psEnemy->order.type != DORDER_ATTACK || psEnemy->order.psObj == nullptr || psEnemy->order.psObj->died)
                orderDroidObj(psEnemy, DORDER_ATTACK, p0Targets[idx % p0Targets.size()], ModeImmediate);
        }
        else
        {
            int ex = map_coord(psEnemy->pos.x), ey = map_coord(psEnemy->pos.y);
            if (TileHasStructure(mapTile(ex, ey)))
            {
                int rx = std::max(6, std::min(mapWidth - 7, ex + (static_cast<int>(psEnemy->id % 9) - 4)));
                int ry = std::max(6, std::min(mapHeight - 7, ey + 6));
                orderDroidLoc(psEnemy, DORDER_MOVE, world_coord(rx) + TILE_UNITS / 2, world_coord(ry) + TILE_UNITS / 2, ModeImmediate);
            }
            else if (psEnemy->order.type == DORDER_NONE)
            {
                orderDroid(psEnemy, DORDER_HOLD, ModeImmediate);
            }
        }
        idx++;
    }
}
[[maybe_unused]] static void runScavBuilderAndGarrisonPosture()
{
    static const char* scavDefIds[] = { "A0BaBaBunker", "A0BaBaFlameTower", "A0BaBaGunTower", "A0BaBaRocketPit" };
    int bIdx = 0;
    for (DROID* eng : apsDroidLists.at(1))
    {
        if (!eng || eng->died || eng->droidType != DROID_CONSTRUCT) continue;
        if (eng->order.type == DORDER_BUILD || eng->order.type == DORDER_REPAIR) continue;

        STRUCTURE* dmgStruct = nullptr;
        for (STRUCTURE* s : apsStructLists.at(1))
            if (s && !s->died && s->status == SS_BUILT && s->body < s->structureBody()) { dmgStruct = s; break; }
        if (dmgStruct != nullptr) { orderDroidObj(eng, DORDER_REPAIR, dmgStruct, ModeImmediate); continue; }

        bool restored = false;
        for (const auto& entry : initialScavCoreStructs)
        {
            const std::string& sid = std::get<0>(entry);
            int sx = std::get<1>(entry), sy = std::get<2>(entry);
            if (sx < 6 || sy < 6 || sx >= mapWidth - 6 || sy >= mapHeight - 6) continue;
            if (!TileHasStructure(mapTile(sx, sy)))
            {
                for (UDWORD i = 0; i < numStructureStats; ++i)
                {
                    if (asStructureStats[i].id.toUtf8() == sid)
                    {
                        apStructTypeLists[1][i] = AVAILABLE;
                        asStructureStats[i].upgrade[1].limit = std::max<uint8_t>(20, asStructureStats[i].upgrade[1].limit);
                        orderDroidStatsLocDir(eng, DORDER_BUILD, &asStructureStats[i], world_coord(sx) + TILE_UNITS / 2, world_coord(sy) + TILE_UNITS / 2, 0, ModeImmediate);
                        restored = true;
                        break;
                    }
                }
            }
            if (restored) break;
        }
        if (restored) continue;

        std::vector<std::pair<int, int>> anchors;
        for (STRUCTURE* s : apsStructLists.at(1))
            if (s && !s->died && s->pStructureType->type != REF_WALL && s->pStructureType->type != REF_WALLCORNER)
                anchors.push_back({ map_coord(s->pos.x), map_coord(s->pos.y) });
        if (!anchors.empty())
        {
            auto anc = anchors[(bIdx++) % anchors.size()];
            const char* defId = scavDefIds[bIdx % 4];
            for (UDWORD i = 0; i < numStructureStats; ++i)
            {
                if (asStructureStats[i].id.toUtf8() == defId)
                {
                    apStructTypeLists[1][i] = AVAILABLE;
                    asStructureStats[i].upgrade[1].limit = std::max<uint8_t>(30, asStructureStats[i].upgrade[1].limit);
                    int bx = std::max(6, std::min(mapWidth - 7, anc.first + ((bIdx % 2 == 0) ? 4 : -4)));
                    int by = std::max(6, std::min(mapHeight - 7, anc.second + ((bIdx % 3) - 1) * 4));
                    if (!TileHasStructure(mapTile(bx, by)))
                        orderDroidStatsLocDir(eng, DORDER_BUILD, &asStructureStats[i], world_coord(bx) + TILE_UNITS / 2, world_coord(by) + TILE_UNITS / 2, 0, ModeImmediate);
                    break;
                }
            }
        }
    }
    std::vector<STRUCTURE*> guardPoints;
    for (STRUCTURE* s : apsStructLists.at(1))
        if (s && !s->died && s->pStructureType->type != REF_WALL && s->pStructureType->type != REF_WALLCORNER) guardPoints.push_back(s);
    std::vector<BASE_OBJECT*> p0Targets;
    for (STRUCTURE* s : apsStructLists.at(0)) if (s && !s->died) p0Targets.push_back(s);
    for (DROID* d : apsDroidLists.at(0)) if (d && !d->died && d->droidType != DROID_TRANSPORTER) p0Targets.push_back(d);

    bool sendRaid = ((gameTime / GAME_TICKS_PER_SEC) % 25 == 0);
    int uIdx = 0;
    for (DROID* d : apsDroidLists.at(1))
    {
        if (!d || d->died || d->droidType == DROID_CONSTRUCT) continue;
        if (sendRaid && (uIdx % 4 == 0) && !p0Targets.empty())
            orderDroidObj(d, DORDER_ATTACK, p0Targets[uIdx % p0Targets.size()], ModeImmediate);
        else if (!guardPoints.empty() && d->order.type == DORDER_NONE)
        {
            STRUCTURE* gp = guardPoints[uIdx % guardPoints.size()];
            int gx = std::max(6, std::min(mapWidth - 7, map_coord(gp->pos.x) + ((uIdx % 5) - 2) * 2));
            int gy = std::max(6, std::min(mapHeight - 7, map_coord(gp->pos.y) + (((uIdx / 5) % 5) - 2) * 2));
            orderDroidLoc(d, DORDER_MOVE, world_coord(gx) + TILE_UNITS / 2, world_coord(gy) + TILE_UNITS / 2, ModeImmediate);
        }
        uIdx++;
    }
}

static void detonateOrphanedScavWalls()
{
    std::vector<STRUCTURE*> coreStructs, wallStructs;
    for (STRUCTURE* s : apsStructLists.at(1))
    {
        if (!s || s->died) continue;
        std::string sid = s->pStructureType->id.toUtf8();
        bool isWall = (s->pStructureType->type == REF_WALL || s->pStructureType->type == REF_WALLCORNER ||
                       sid.find("Wall") != std::string::npos || sid.find("TankTrap") != std::string::npos);
        if (isWall) wallStructs.push_back(s);
        else coreStructs.push_back(s);
    }
    for (STRUCTURE* w : wallStructs)
    {
        bool hasNearbyBase = false;
        int wx = map_coord(w->pos.x), wy = map_coord(w->pos.y);
        for (STRUCTURE* c : coreStructs)
            if (std::hypot(wx - map_coord(c->pos.x), wy - map_coord(c->pos.y)) <= 14.0) { hasNearbyBase = true; break; }
        if (!hasNearbyBase) destroyStruct(w, graphicsTime);
    }
}

static bool simAttackActive = false;
static bool simArenaInitialized = false;
static int simSpawnSeq = 0;
constexpr UDWORD ID_USA_SIM_BAR = 91500;
constexpr UDWORD ID_USA_SIM_SCAV8 = 91501;
constexpr UDWORD ID_USA_SIM_SCAV24 = 91502;
constexpr UDWORD ID_USA_SIM_KILLALL = 91503;
constexpr UDWORD ID_USA_SIM_LEAVE = 91504;
constexpr UDWORD ID_USA_SIM_TRUCK = 91505;

void spawnSimTruck()
{
    int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("Body1REC"));
    int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("wheeled01"));
    int cIdx = getCompFromID(COMP_CONSTRUCT, WzString::fromUtf8("Spade1Mk1"));
    if (bIdx < 0 || pIdx < 0 || cIdx < 0) return;
    if (apStructTypeLists[0] != nullptr && numStructureStats > 0) std::memset(apStructTypeLists[0], AVAILABLE, numStructureStats);
    setPower(0, 50000);
    int spawnX = usaBeachheadLzX, spawnY = usaBeachheadLzY;
    for (DROID* d : apsDroidLists.at(0)) { if (d && !d->died) { spawnX = std::clamp(map_coord(d->pos.x) + 3, 4, mapWidth - 5); spawnY = std::clamp(map_coord(d->pos.y) + 2, 4, mapHeight - 5); break; } }
    auto tmpl = std::make_unique<DROID_TEMPLATE>();
    tmpl->name = WzString::fromUtf8("Sim Engineer Truck");
    tmpl->id = WzString::fromUtf8("SimArenaTruck_" + std::to_string(++simSpawnSeq));
    for (int c = 0; c < DROID_MAXCOMP; ++c) tmpl->asParts[c] = 0;
    tmpl->asParts[COMP_BODY] = bIdx;
    tmpl->asParts[COMP_PROPULSION] = pIdx;
    tmpl->asParts[COMP_CONSTRUCT] = cIdx;
    tmpl->numWeaps = 0;
    tmpl->droidType = DROID_CONSTRUCT;
    if (DROID_TEMPLATE* pt = addTemplate(0, std::move(tmpl)))
    {
        DROID* tr = reallyBuildDroid(pt, Position(world_coord(spawnX) + TILE_UNITS / 2, world_coord(spawnY) + TILE_UNITS / 2, 0), 0, false);
        if (!tr) tr = reallyBuildDroid(pt, Position(world_coord(usaBeachheadLzX) + TILE_UNITS / 2, world_coord(usaBeachheadLzY) + TILE_UNITS / 2, 0), 0, false);
        if (tr) { addDroid(tr, apsDroidLists); tr->selected = true; }
    }
}

void spawnSimScavBatch(bool heavyHorde)
{
    int count = heavyHorde ? 24 : 8;
    struct ScavDef { const char* name; const char* body; const char* prop; const char* weap; };
    static const ScavDef defs[] = {
        { "Scav Trike", "B4body-sml-trike01", "BaBaProp", "BaBaMG" },
        { "Scav Buggy", "B3body-sml-buggy01", "BaBaProp", "BaBaMG" },
        { "Scav Rocket Buggy", "B3bodyRKbuggy01", "BaBaProp", "BabaPitRocket" },
        { "Scav Cannon Truck", "ScavTruckBody", "BaBaProp", "BaBaCannon" },
        { "Scav Raider", "B1BaBaPerson01", "BaBaLegs", "BaBaMG" },
        { "Scav Rocketeer", "B1BaBaPerson01-Ultimate", "BaBaLegs", "BabaPitRocket" }
    };
    int baseX = usaBeachheadLzX, baseY = usaBeachheadLzY;
    DROID* anchor = nullptr;
    for (DROID* d : apsDroidLists.at(0)) { if (d && !d->died) { anchor = d; baseX = map_coord(d->pos.x); baseY = map_coord(d->pos.y); break; } }
    int spawnX = std::clamp(baseX + ((baseX < mapWidth / 2) ? 20 : -20), 8, mapWidth - 9);
    int spawnY = std::clamp(baseY + ((baseY < mapHeight / 2) ? 16 : -16), 8, mapHeight - 9);
    for (int rad = 0; rad < 20; ++rad) {
        bool foundTile = false;
        for (int dy = -rad; dy <= rad && !foundTile; ++dy) {
            for (int dx = -rad; dx <= rad; ++dx) {
                int tx = std::clamp(spawnX + dx, 8, mapWidth - 9);
                int ty = std::clamp(spawnY + dy, 8, mapHeight - 9);
                if (!fpathBlockingTile(tx, ty, PROPULSION_TYPE_WHEELED)) { spawnX = tx; spawnY = ty; foundTile = true; break; }
            }
        }
        if (foundTile) break;
    }
    if (alliances[0][1] == ALLIANCE_FORMED) { alliances[0][1] = ALLIANCE_BROKEN; alliances[1][0] = ALLIANCE_BROKEN; }
    for (int i = 0; i < count; ++i)
    {
        const auto& sd = defs[(simSpawnSeq + i) % 6];
        int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(sd.body));
        int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(sd.prop));
        int wIdx = getCompFromID(COMP_WEAPON, WzString::fromUtf8(sd.weap));
        if (bIdx < 0) bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("Body1REC"));
        if (pIdx < 0) pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("wheeled01"));
        if (wIdx < 0) wIdx = getCompFromID(COMP_WEAPON, WzString::fromUtf8("MG1Mk1"));
        if (bIdx < 0 || pIdx < 0) continue;
        auto tmpl = std::make_unique<DROID_TEMPLATE>();
        tmpl->name = WzString::fromUtf8(sd.name);
        tmpl->id = WzString::fromUtf8("SimArenaScav_" + std::to_string(++simSpawnSeq));
        for (int c = 0; c < DROID_MAXCOMP; ++c) tmpl->asParts[c] = 0;
        tmpl->asParts[COMP_BODY] = bIdx; tmpl->asParts[COMP_PROPULSION] = pIdx;
        if (wIdx >= 0) { tmpl->numWeaps = 1; *(tmpl->asWeaps) = wIdx; }
        tmpl->droidType = droidTemplateType(tmpl.get());
        if (DROID_TEMPLATE* pt = addTemplate(1, std::move(tmpl)))
        {
            int tx = std::clamp(spawnX + (i % 6) * 2 - 5, 4, mapWidth - 5);
            int ty = std::clamp(spawnY + (i / 6) * 2 - 3, 4, mapHeight - 5);
            DROID* nd = reallyBuildDroid(pt, Position(world_coord(tx) + TILE_UNITS / 2, world_coord(ty) + TILE_UNITS / 2, 0), 1, false);
            if (!nd) nd = reallyBuildDroid(pt, Position(world_coord(spawnX) + TILE_UNITS / 2, world_coord(spawnY) + TILE_UNITS / 2, 0), 1, false);
            if (nd)
            {
                addDroid(nd, apsDroidLists);
                if (anchor) orderDroidObj(nd, DORDER_ATTACK, anchor, ModeImmediate);
                else orderDroidLoc(nd, DORDER_MOVE, world_coord(baseX) + TILE_UNITS / 2, world_coord(baseY) + TILE_UNITS / 2, ModeImmediate);
            }
        }
    }
}

void killAllSimEnemies()
{
    std::vector<DROID*> enemies;
    for (int p = 1; p < MAX_PLAYERS; ++p)
        for (DROID* d : apsDroidLists.at(p))
            if (d && !d->died) enemies.push_back(d);
    for (DROID* d : enemies) destroyDroid(d, graphicsTime);
}

void leaveSimulatorArena()
{
    bUsaSimulatorMode = false;
    bUsaSessionActive = false;
    bUsaPrebattle = false;
    simArenaInitialized = false;
    inGameHudAttached = false;
    combatTimerStarted = false;
    PHYSFS_delete("tests/usa_sim.flag");
    bUsaReturnToEditorAfterSim = true;
    bUsaEndSimRequest = true;
}

bool usaHandleCustomBattleEnd(bool won)
{
    if (!bUsaSessionActive) return false;
    UsaCampaignState& camp = getUsaCampaignState();
    extern bool bUsaSimulatorFromOverworld;
    

    if (bUsaSimulatorMode)
    {
        leaveSimulatorArena();
        return true;
    }

    usaClearTacOpsSessionDrops();
    camp.lastBattleWon = won;
    camp.lastBattleWasTacOps = bUsaTacOpsMode;

    if (bUsaTacOpsMode)
    {
        if (won)
        {
            camp.power += 350;
            camp.lastOpPowerGained = 350;
            usaGrantTacOpsCompletionDrop(usaTacOpsTier);
            camp.lastBattleTitle = "OPERATION SUCCEEDED  //  TIER " + std::to_string(std::max(1, usaTacOpsTier)) + " DEBRIEFING";
            camp.lastBattleSubtitle = "OBJECTIVE CLEARED: +350 PWR  |  +" + std::to_string(camp.lastOpTechScrapGained) + " TECH SCRAP (TOTAL: " + std::to_string(camp.techScrap) + ")  |  5x RECOVERED LOOT";
        }
        else
        {
            camp.lastOpPowerGained = 0;
            camp.lastOpTechScrapGained = 0;
            camp.lastBattleTitle = "OPERATION FAILED  //  COMMAND AVATAR DOWN";
            camp.lastBattleSubtitle = "MISSION ABORTED: +0 PWR  |  +0 TECH SCRAP  |  NO LOOT RECOVERED";
        }
    }
    else
    {
        int tidx = camp.activeTargetIndex;
        std::string stName = (tidx >= 0 && tidx < static_cast<int>(camp.states.size())) ? camp.states[tidx].name : "TARGET SECTOR";
        if (camp.activeSessionIsDefense)
        {
            if (won)
            {
                int pwr = 250, scrap = 20;
                camp.power += pwr; camp.techScrap += scrap;
                camp.lastOpPowerGained = pwr; camp.lastOpTechScrapGained = scrap;
                camp.lastBattleTitle = "TERRITORY DEFENDED  //  " + stName + " SECURED";
                camp.lastBattleSubtitle = "DEFENSE VICTORY: +" + std::to_string(pwr) + " PWR  |  +" + std::to_string(scrap) + " TECH SCRAP (TOTAL: " + std::to_string(camp.techScrap) + ")";
            }
            else
            {
                if (tidx >= 0 && tidx < static_cast<int>(camp.states.size())) camp.states[tidx].owner = UsaFaction::SCAV_BADLANDS;
                camp.lastOpPowerGained = 0; camp.lastOpTechScrapGained = 0;
                camp.lastBattleTitle = "TERRITORY LOST  //  " + stName + " OVERRUN";
                camp.lastBattleSubtitle = "DEFENSE DEFEAT: Sector control lost to hostile forces.";
            }
        }
        else
        {
            if (won)
            {
                if (tidx >= 0 && tidx < static_cast<int>(camp.states.size())) camp.states[tidx].owner = UsaFaction::THE_PROJECT;
                int pwr = 400, scrap = 25;
                camp.power += pwr; camp.techScrap += scrap;
                camp.lastOpPowerGained = pwr; camp.lastOpTechScrapGained = scrap;
                camp.lastBattleTitle = "TERRITORY CONQUERED  //  " + stName + " ANNEXED";
                camp.lastBattleSubtitle = "CONQUEST VICTORY: +" + std::to_string(pwr) + " PWR  |  +" + std::to_string(scrap) + " TECH SCRAP (TOTAL: " + std::to_string(camp.techScrap) + ")";
            }
            else
            {
                camp.lastOpPowerGained = 0; camp.lastOpTechScrapGained = 0;
                camp.lastBattleTitle = "ASSAULT FAILED  //  " + stName + " REPELLED";
                camp.lastBattleSubtitle = "CONQUEST DEFEAT: Invasion force repelled. Enemy retains sector control.";
            }
        }
    }

    camp.saveToPhysfs();
    bUsaSimulatorFromOverworld = false;
    bUsaGeneralDesignMode = false;
    usaOverworldDesignMode = UsaOverworldDesignMode::NONE;
    gUsaShowTacOpsCompletionScreen = true;
    if (bUsaTacOpsMode && won) {
        if (psWScreen != nullptr) {
            if (widgGetFromID(psWScreen, 91598) != nullptr) widgDelete(psWScreen, 91598);
            if (widgGetFromID(psWScreen, 91599) != nullptr) widgDelete(psWScreen, 91599);
        }
        return true;
    }
    bUsaTacOpsMode = false;
    leaveSimulatorArena();
    return true;
}

bool usaLzSelectionPending = false;
int usaLzBoxMinX = 10, usaLzBoxMaxX = 26, usaLzBoxMinY = 10, usaLzBoxMaxY = 26;

namespace
{
    int gHeroHudTab = 0;
    enum : UDWORD { ID_USA_HERO_DOCK = 994100, ID_USA_HERO_BTN_SKILLS = 994101, ID_USA_HERO_BTN_STATS = 994102, ID_USA_HERO_PANEL = 994110, ID_USA_HERO_SKILL_SALVO = 994111, ID_USA_HERO_STAT_BASE = 994120 };
    DROID* usaFindSelectedHeroGeneral() {
        if (apsDroidLists.empty()) return nullptr;
        for (DROID* d : apsDroidLists.at(0)) {
            if (!d || d->died || !d->selected) continue;
            const BODY_STATS* bs = d->getBodyStats();
            if ((bs && (bs->id == "Body14SUP" || bs->id == "Body10MBT" || bs->id == "Body11ABT")) || std::strcmp(d->aName, "Command Avatar") == 0 || std::strcmp(d->aName, "Supreme Commander (Dragon HQ)") == 0) return d;
        }
        return nullptr;
    }
    void usaDrawHeroDockForm(WIDGET *psWidget, UDWORD xOffset, UDWORD yOffset) {
        int dx = static_cast<int>(psWidget->x() + xOffset), dy = static_cast<int>(psWidget->y() + yOffset);
        pie_UniTransBoxFill(dx, dy, dx + psWidget->width(), dy + psWidget->height(), pal_RGBA(10, 26, 52, 165));
        iV_Box(dx, dy, dx + psWidget->width(), dy + psWidget->height(), pal_RGBA(70, 175, 255, 225));
        UsaGeneralState& gs = getUsaCampaignState().general;
        int reqXp = usaGetHeroXpForNextLevel(gs.heroLevel);
        std::string hdr = (gs.statPoints > 0)
            ? ("LVL " + std::to_string(gs.heroLevel) + "  [+" + std::to_string(gs.statPoints) + " PTS]")
            : ("LVL " + std::to_string(gs.heroLevel) + " (" + std::to_string(gs.heroXp) + "/" + std::to_string(reqXp) + " XP)");
        iV_SetTextColour(gs.statPoints > 0 ? pal_RGBA(255, 220, 90, 255) : pal_RGBA(150, 225, 255, 255));
        iV_DrawText(hdr.c_str(), dx + 6, dy + 13, font_small);
    }
    void usaDrawHeroPanelForm(WIDGET *psWidget, UDWORD xOffset, UDWORD yOffset) {
        int panX = static_cast<int>(psWidget->x() + xOffset), panY = static_cast<int>(psWidget->y() + yOffset);
        pie_UniTransBoxFill(panX, panY, panX + psWidget->width(), panY + psWidget->height(), pal_RGBA(10, 26, 52, 170));
        iV_Box(panX, panY, panX + psWidget->width(), panY + psWidget->height(), pal_RGBA(70, 175, 255, 230));
        DROID* hero = usaFindSelectedHeroGeneral(); if (!hero) return;
        UsaGeneralState& gs = getUsaCampaignState().general;
        if (gHeroHudTab == 1) {
            bool act = usaIsHeroSalvoActive(gameTime); float rem = usaGetHeroSalvoRemainingSec(gameTime), cd = usaGetHeroSalvoCooldownSec(gameTime);
            iV_SetTextColour(pal_RGBA(255, 115, 115, 255)); iV_DrawText("SKILL: RAPID FIRE SALVO (+200% BASE ROF / 30s)", panX + 10, panY + 18, font_small);
            std::string stLine = act ? ("STATUS: ACTIVE - " + std::to_string(static_cast<int>(rem * 10.0f) / 10) + "." + std::to_string(static_cast<int>(rem * 10.0f) % 10) + "s REMAINING")
                : (cd > 0.0f ? ("STATUS: COOLDOWN - " + std::to_string(static_cast<int>(cd * 10.0f) / 10) + "." + std::to_string(static_cast<int>(cd * 10.0f) % 10) + "s")
                             : "STATUS: READY (30s DURATION / 45s CD)");
            iV_SetTextColour(act ? pal_RGBA(255, 90, 90, 255) : pal_RGBA(190, 230, 255, 255)); iV_DrawText(stLine.c_str(), panX + 10, panY + 38, font_small);
            float repCd = usaGetHeroRepairCooldownSec(gameTime);
            std::string repLine = (repCd > 0.0f) ? ("SELF-REPAIR: COOLDOWN " + std::to_string(static_cast<int>(repCd * 10.0f) / 10) + "." + std::to_string(static_cast<int>(repCd * 10.0f) % 10) + "s")
                                                 : "SELF-REPAIR: READY (100 PWR | +40% HP | 20s CD)";
            iV_SetTextColour((repCd > 0.0f) ? pal_RGBA(255, 165, 95, 255) : pal_RGBA(120, 245, 175, 255));
            iV_DrawText(repLine.c_str(), panX + 10, panY + 100, font_small);
        } else if (gHeroHudTab == 2) {
            std::string topTxt = "GENERAL STATS (LVL " + std::to_string(gs.heroLevel) + ") | UNSPENT PTS: " + std::to_string(gs.statPoints);
            iV_SetTextColour(pal_RGBA(255, 220, 95, 255)); iV_DrawText(topTxt.c_str(), panX + 10, panY + 18, font_small);
            int kinArm = bodyArmour(*hero->getBodyStats(), hero->player, WC_KINETIC) + gs.ptsArmor * 4, totalDmg = 0;
            float maxRng = 0.0f, totalRof = 0.0f; bool salvoOn = usaIsHeroSalvoActive(gameTime);
            float rofMult = 1.0f + 0.05f * gs.ptsRof + (salvoOn ? 2.0f : 0.0f), dmgMult = 1.0f + 0.06f * gs.ptsDamage;
            for (unsigned w = 0; w < hero->numWeaps; ++w) {
                if ((*(hero->asWeaps + w)).nStat == 0) continue;
                const WEAPON_STATS& ws = asWeaponStats.at((*(hero->asWeaps + w)).nStat);
                totalDmg += static_cast<int>(weaponDamage(ws, hero->player) * dmgMult);
                maxRng = std::max(maxRng, static_cast<float>(proj_GetLongRange(ws, hero->player) + gs.ptsRange * (TILE_UNITS / 2)) / static_cast<float>(TILE_UNITS));
                totalRof += (60.0f * static_cast<float>(GAME_TICKS_PER_SEC) / static_cast<float>(std::max<unsigned>(1u, weaponFirePause(ws, hero->player)))) * rofMult;
            }
            float spd = static_cast<float>(hero->baseSpeed) / static_cast<float>(TILE_UNITS);
            std::array<const char*, 6> labels = {{ "HULLPOINTS", "ARMOR", "DAMAGE", "RANGE", "ROF", "SPEED" }};
            std::array<std::string, 6> vals = {{
                std::to_string(hero->body) + "/" + std::to_string(hero->originalBody),
                std::to_string(kinArm),
                std::to_string(totalDmg),
                std::to_string(static_cast<int>(maxRng * 10.0f) / 10) + "." + std::to_string(static_cast<int>(maxRng * 10.0f) % 10),
                std::to_string(static_cast<int>(totalRof)) + "/m",
                std::to_string(static_cast<int>(spd * 100.0f) / 100) + "." + std::to_string((static_cast<int>(spd * 100.0f) % 100) / 10) + std::to_string(static_cast<int>(spd * 100.0f) % 10)
            }};
            std::array<float, 6> ratios = {{ std::min(1.0f, hero->originalBody / 15000.0f), std::min(1.0f, kinArm / 220.0f), std::min(1.0f, totalDmg / 2500.0f), std::min(1.0f, maxRng / 32.0f), std::min(1.0f, totalRof / 900.0f), std::min(1.0f, spd / 4.5f) }};
            for (int r = 0; r < 6; ++r) {
                int ry = panY + 30 + r * 28, bx = panX + 162, bw = 134, bh = 12, fw = static_cast<int>(bw * ratios.at(r));
                iV_SetTextColour(pal_RGBA(185, 225, 255, 255)); iV_DrawText(labels.at(r), panX + 10, ry + 15, font_small);
                iV_SetTextColour(pal_RGBA(255, 255, 255, 255)); iV_DrawText(vals.at(r).c_str(), panX + 94, ry + 15, font_small);
                pie_UniTransBoxFill(bx, ry + 5, bx + bw, ry + 5 + bh, pal_RGBA(8, 20, 42, 185));
                if (fw > 0) pie_UniTransBoxFill(bx, ry + 5, bx + fw, ry + 5 + bh, (r == 4 && salvoOn) ? pal_RGBA(255, 70, 70, 235) : pal_RGBA(60, 195, 255, 235));
                iV_Box(bx, ry + 5, bx + bw, ry + 5 + bh, pal_RGBA(95, 185, 255, 220));
            }
        }
    }    void usaRenderHeroGeneralSelectionHud() {
        if (psWScreen == nullptr || psWScreen->psForm == nullptr) return;
        DROID* hero = usaFindSelectedHeroGeneral();
        if (hero == nullptr) {
            if (widgGetFromID(psWScreen, ID_USA_HERO_DOCK) != nullptr) widgDelete(psWScreen, ID_USA_HERO_DOCK);
            if (widgGetFromID(psWScreen, ID_USA_HERO_PANEL) != nullptr) widgDelete(psWScreen, ID_USA_HERO_PANEL);
            return;
        }
        int dockW = 188, dockH = 44;
        bool hasScreenPos = (hero->sDisplay.screenX > 0 || hero->sDisplay.screenY > 0);
        int dockX = hasScreenPos
            ? std::max(8, std::min<int>(static_cast<int>(screenWidth) - dockW - 8, hero->sDisplay.screenX + std::max(18, static_cast<int>(hero->sDisplay.screenR)) + 12))
            : 12;
        int dockY = hasScreenPos
            ? std::max(46, std::min<int>(static_cast<int>(screenHeight) - dockH - 8, hero->sDisplay.screenY - 22))
            : 54;
        if (widgGetFromID(psWScreen, ID_USA_HERO_DOCK) == nullptr) {
            W_FORMINIT df; df.formID = 0; df.id = ID_USA_HERO_DOCK; df.x = static_cast<SWORD>(dockX); df.y = static_cast<SWORD>(dockY); df.width = static_cast<UWORD>(dockW); df.height = static_cast<UWORD>(dockH);
            df.pDisplay = usaDrawHeroDockForm;
            widgAddForm(psWScreen, &df);
            W_BUTINIT bSk; bSk.formID = ID_USA_HERO_DOCK; bSk.id = ID_USA_HERO_BTN_SKILLS; bSk.x = 2; bSk.y = 18; bSk.width = 78; bSk.height = 24; bSk.pText = "Skills";
            if (W_BUTTON* btn = widgAddButton(psWScreen, &bSk)) btn->addOnClickHandler([](W_BUTTON&) { gHeroHudTab = (gHeroHudTab == 1) ? 0 : 1; });
            W_BUTINIT bSt; bSt.formID = ID_USA_HERO_DOCK; bSt.id = ID_USA_HERO_BTN_STATS; bSt.x = 84; bSt.y = 18; bSt.width = 82; bSt.height = 24; bSt.pText = "Stats";
            if (W_BUTTON* btn = widgAddButton(psWScreen, &bSt)) btn->addOnClickHandler([](W_BUTTON&) { gHeroHudTab = (gHeroHudTab == 2) ? 0 : 2; });
        } else if (WIDGET* wDock = widgGetFromID(psWScreen, ID_USA_HERO_DOCK)) { wDock->move(dockX, dockY); }
        if (gHeroHudTab == 0) { if (widgGetFromID(psWScreen, ID_USA_HERO_PANEL) != nullptr) widgDelete(psWScreen, ID_USA_HERO_PANEL); return; }
        static int builtTab = 0;
        int panW = (gHeroHudTab == 1) ? 310 : 340, panH = (gHeroHudTab == 1) ? 154 : 212;
        int panX = std::max(8, std::min<int>(static_cast<int>(screenWidth) - panW - 8, dockX));
        int panY = (dockY + dockH + panH + 8 <= static_cast<int>(screenHeight)) ? (dockY + dockH + 4) : std::max(46, dockY - panH - 4);
        if (widgGetFromID(psWScreen, ID_USA_HERO_PANEL) == nullptr || builtTab != gHeroHudTab) {
            if (widgGetFromID(psWScreen, ID_USA_HERO_PANEL) != nullptr) widgDelete(psWScreen, ID_USA_HERO_PANEL);
            builtTab = gHeroHudTab;
            W_FORMINIT pf; pf.formID = 0; pf.id = ID_USA_HERO_PANEL; pf.x = static_cast<SWORD>(panX); pf.y = static_cast<SWORD>(panY); pf.width = static_cast<UWORD>(panW); pf.height = static_cast<UWORD>(panH);
            pf.pDisplay = usaDrawHeroPanelForm;
            widgAddForm(psWScreen, &pf);
            if (gHeroHudTab == 1) {
                W_BUTINIT sb; sb.formID = ID_USA_HERO_PANEL; sb.id = ID_USA_HERO_SKILL_SALVO; sb.x = 10; sb.y = 54; sb.width = panW - 20; sb.height = 28; sb.pText = "ACTIVATE: RAPID FIRE SALVO";
                if (W_BUTTON* btn = widgAddButton(psWScreen, &sb)) btn->addOnClickHandler([](W_BUTTON&) { usaActivateHeroSalvo(gameTime); });

                W_BUTINIT rb; rb.formID = ID_USA_HERO_PANEL; rb.id = ID_USA_HERO_SKILL_SALVO + 1; rb.x = 10; rb.y = 114; rb.width = panW - 20; rb.height = 28; rb.pText = "SELF-REPAIR (100 PWR | 20s CD)";
                if (W_BUTTON* btn = widgAddButton(psWScreen, &rb)) btn->addOnClickHandler([](W_BUTTON&) {
                    DROID* h = usaFindSelectedHeroGeneral();
                    if (!h || h->died) return;
                    if (usaGetHeroRepairCooldownSec(gameTime) > 0.0f) { addConsoleMessage("Self-Repair is still on cooldown!", DEFAULT_JUSTIFY, SYSTEM_MESSAGE); return; }
                    if (getPower(0) < 100) { addConsoleMessage("Insufficient Power! Self-Repair requires 100 PWR.", DEFAULT_JUSTIFY, SYSTEM_MESSAGE); return; }
                    if (h->body >= h->originalBody) { addConsoleMessage("Command Avatar hull already at 100% integrity.", DEFAULT_JUSTIFY, SYSTEM_MESSAGE); return; }
                    usePower(0, 100);
                    UDWORD heal = std::max<UDWORD>(150, (h->originalBody * 40) / 100);
                    h->body = std::min(h->originalBody, h->body + heal);
                    usaTriggerHeroRepairCooldown(gameTime);
                    addConsoleMessage("Command Avatar Self-Repair engaged (+40% Hull | -100 PWR).", DEFAULT_JUSTIFY, SYSTEM_MESSAGE);
                });
            } else if (gHeroHudTab == 2) {
                for (int s = 0; s < 6; ++s) {
                    W_BUTINIT pb; pb.formID = ID_USA_HERO_PANEL; pb.id = ID_USA_HERO_STAT_BASE + s; pb.x = panW - 34; pb.y = 28 + s * 28; pb.width = 24; pb.height = 22; pb.pText = "+";
                    if (W_BUTTON* btn = widgAddButton(psWScreen, &pb)) btn->addOnClickHandler([s](W_BUTTON&) {
                        UsaGeneralState& st = getUsaCampaignState().general; if (st.statPoints <= 0) return; st.statPoints--;
                        if (s == 0) st.ptsHp++; else if (s == 1) st.ptsArmor++; else if (s == 2) st.ptsDamage++; else if (s == 3) st.ptsRange++; else if (s == 4) st.ptsRof++; else if (s == 5) st.ptsSpeed++;
                        getUsaCampaignState().saveToPhysfs();
                    });
                }
            }
        } else if (WIDGET* wPan = widgGetFromID(psWScreen, ID_USA_HERO_PANEL)) { wPan->move(panX, panY); }
    }
}
void updateUsaInGameHud()
{
    if (bUsaSessionActive && psWScreen != nullptr) {
        usaRenderHeroGeneralSelectionHud();
        bool hasTruckSel = false;
        for (DROID* d : apsDroidLists.at(0)) { if (d && !d->died && d->selected && d->droidType == DROID_CONSTRUCT) { hasTruckSel = true; break; } }
        static bool customBuildDrawerOpen = false;
        static std::string pendingCustomStructId = "";
        STRUCTURE* selHabTower = nullptr;
        for (STRUCTURE* psSt : apsStructLists.at(0)) {
            if (psSt && !psSt->died && psSt->selected && psSt->pStructureType && psSt->pStructureType->id == WzString::fromUtf8("A0HabTower")) { selHabTower = psSt; break; }
        }
        if (selHabTower != nullptr && selHabTower->status == SS_BUILT) {
            int mx = mouseX(), my = mouseY();
            int ux = 168, uy = static_cast<int>(screenHeight) - 44, uw = 236, uh = 36;
            bool isMk2 = (selHabTower->capacity >= 1);
            bool uHov = (!isMk2 && mx >= ux && mx <= ux + uw && my >= uy && my <= uy + uh);
            pie_UniTransBoxFill(ux, uy, ux + uw, uy + uh, isMk2 ? pal_RGBA(24, 34, 28, 250) : (uHov ? pal_RGBA(44, 50, 60, 252) : pal_RGBA(28, 30, 34, 250)));
            iV_Box(ux, uy, ux + uw, uy + uh, isMk2 ? pal_RGBA(95, 225, 135, 255) : pal_RGBA(120, 195, 255, 255));
            iV_SetTextColour(WZCOL_WHITE);
            iV_DrawText(isMk2 ? "HAB COMPLEX: STAGE 2 ACTIVE" : "UPGRADE HAB UNIT (STAGE 2)", static_cast<float>(ux + 12), static_cast<float>(uy + 23), font_regular);
            if (uHov && mousePressed(MOUSE_LMB)) { selHabTower->capacity = 1; selHabTower->body = std::max(selHabTower->body, selHabTower->structureBody() * 2); }
        }
        if (hasTruckSel) {
            // Vanilla-style upgrade: select trucks and click on an existing built Hab Unit Tower to upgrade it to Stage 2
            if (pendingCustomStructId.empty() && mousePressed(MOUSE_LMB) && mouseY() > 48 && mouseY() < static_cast<int>(screenHeight) - 110) {
                int clickTx = map_coord(mousePos.x), clickTy = map_coord(mousePos.y);
                for (STRUCTURE* psSt : apsStructLists.at(0)) {
                    if (psSt && !psSt->died && psSt->status == SS_BUILT && psSt->capacity < 1 &&
                        psSt->pStructureType && psSt->pStructureType->id == WzString::fromUtf8("A0HabTower")) {
                        int stx = map_coord(psSt->pos.x), sty = map_coord(psSt->pos.y);
                        if (std::abs(clickTx - stx) <= 3 && std::abs(clickTy - sty) <= 3) {
                            psSt->capacity = 1;
                            if (psSt->pStructureType->pIMD.size() > 1 && psSt->pStructureType->pIMD[1] != nullptr) {
                                psSt->sDisplay.imd = psSt->pStructureType->pIMD[1];
                            }
                            psSt->status = SS_BEING_BUILT; psSt->currentBuildPts = std::max<UDWORD>(1u, psSt->pStructureType->buildPoints / 2u);
                            for (DROID* d : apsDroidLists.at(0)) {
                                if (d && !d->died && d->selected && d->droidType == DROID_CONSTRUCT) {
                                    orderDroidObj(d, DORDER_HELPBUILD, psSt, ModeImmediate);
                                }
                            }
                            break;
                        }
                    }
                }
            }
            int mx = mouseX(), my = mouseY();
            // Compact Blue Star + Hammer icon button docked beside the bottom-left reticule HUD
            int ix = 168, iy = static_cast<int>(screenHeight) - 44, iw = 38, ih = 36;
            bool iconHov = (mx >= ix && mx <= ix + iw && my >= iy && my <= iy + ih);
            pie_UniTransBoxFill(ix, iy, ix + iw, iy + ih, customBuildDrawerOpen ? pal_RGBA(44, 48, 56, 252) : (iconHov ? pal_RGBA(38, 42, 48, 250) : pal_RGBA(26, 28, 32, 248)));
            iV_Box(ix, iy, ix + iw, iy + ih, customBuildDrawerOpen ? pal_RGBA(120, 195, 255, 255) : pal_RGBA(95, 102, 114, 245));

            // Draw Blue 5-Point Star Emblem
            int cx = ix + 19, cy = iy + 18;
            PIELIGHT starBlue = pal_RGBA(55, 165, 255, 255);
            PIELIGHT starHi   = pal_RGBA(140, 220, 255, 255);
            iV_Line(cx, cy - 12, cx + 4, cy - 4, starBlue); iV_Line(cx + 4, cy - 4, cx + 12, cy - 3, starBlue);
            iV_Line(cx + 12, cy - 3, cx + 6, cy + 3, starBlue); iV_Line(cx + 6, cy + 3, cx + 8, cy + 11, starBlue);
            iV_Line(cx + 8, cy + 11, cx, cy + 6, starBlue); iV_Line(cx, cy + 6, cx - 8, cy + 11, starBlue);
            iV_Line(cx - 8, cy + 11, cx - 6, cy + 3, starBlue); iV_Line(cx - 6, cy + 3, cx - 12, cy - 3, starBlue);
            iV_Line(cx - 12, cy - 3, cx - 4, cy - 4, starBlue); iV_Line(cx - 4, cy - 4, cx, cy - 12, starBlue);
            pie_UniTransBoxFill(cx - 4, cy - 4, cx + 5, cy + 5, starBlue);
            iV_Line(cx - 2, cy - 8, cx + 2, cy - 8, starHi);

            // Draw Steel Hammer Overlay on top of the Blue Star
            PIELIGHT hamHandle = pal_RGBA(210, 175, 115, 255);
            PIELIGHT hamHead   = pal_RGBA(225, 232, 242, 255);
            iV_Line(cx - 6, cy + 8, cx + 5, cy - 3, hamHandle);
            iV_Line(cx - 5, cy + 9, cx + 6, cy - 2, hamHandle);
            pie_UniTransBoxFill(cx + 1, cy - 7, cx + 9, cy - 2, hamHead);
            iV_Box(cx + 1, cy - 7, cx + 9, cy - 2, pal_RGBA(40, 44, 52, 255));

            if (iconHov && mousePressed(MOUSE_LMB)) {
                customBuildDrawerOpen = !customBuildDrawerOpen;
                if (!customBuildDrawerOpen) pendingCustomStructId.clear();
            }

            if (customBuildDrawerOpen) {
                // Opaque Dark Grey Custom Build Drawer docked directly above the icon
                int pw = 236, ph = 96, px = ix, py = iy - ph - 6;
                pie_UniTransBoxFill(px, py, px + pw, py + ph, pal_RGBA(28, 30, 34, 252));
                iV_Box(px, py, px + pw, py + ph, pal_RGBA(92, 98, 108, 255));
                iV_SetTextColour(pal_RGBA(205, 212, 222, 255));
                iV_DrawText("CUSTOM STRUCTURES", static_cast<float>(px + 10), static_cast<float>(py + 18), font_regular);

                struct CItem { const char* id; const char* lbl; int by; };
                CItem items[2] = { { "A0HabTower", "HAB UNIT TOWER (3x2)", py + 26 }, { "A0RoadTile", "ASPHALT ROAD (1x1)", py + 60 } };
                for (int i = 0; i < 2; ++i) {
                    bool sel = (pendingCustomStructId == items[i].id);
                    bool hov = (mx >= px + 8 && mx <= px + pw - 8 && my >= items[i].by && my <= items[i].by + 28);
                    pie_UniTransBoxFill(px + 8, items[i].by, px + pw - 8, items[i].by + 28, sel ? pal_RGBA(64, 70, 80, 255) : (hov ? pal_RGBA(50, 54, 62, 255) : pal_RGBA(38, 41, 47, 255)));
                    iV_Box(px + 8, items[i].by, px + pw - 8, items[i].by + 28, sel ? pal_RGBA(120, 195, 255, 255) : pal_RGBA(80, 86, 96, 255));
                    iV_SetTextColour(WZCOL_WHITE);
                    iV_DrawText(items[i].lbl, static_cast<float>(px + 16), static_cast<float>(items[i].by + 19), font_regular);
                    if (hov && mousePressed(MOUSE_LMB)) {
                        pendingCustomStructId = (pendingCustomStructId == items[i].id) ? "" : items[i].id;
                        for (int sIdx = 0; sIdx < static_cast<int>(numStructureStats); ++sIdx) {
                            if (asStructureStats[sIdx].id == WzString::fromUtf8(items[i].id)) {
                                if (apStructTypeLists[0]) apStructTypeLists[0][sIdx] = AVAILABLE;
                                break;
                            }
                        }
                    }
                }
            }

            bool overUi = iconHov || (customBuildDrawerOpen && mx >= ix && mx <= ix + 236 && my >= iy - 102 && my <= iy);
            if (!pendingCustomStructId.empty() && !overUi && mousePressed(MOUSE_LMB) && my > 48) {
                int sIdx = -1;
                for (int i = 0; i < static_cast<int>(numStructureStats); ++i) { if (asStructureStats[i].id == WzString::fromUtf8(pendingCustomStructId)) { sIdx = i; break; } }
                if (sIdx >= 0) {
                    int tx = std::clamp(map_coord(mousePos.x), 4, mapWidth - 5);
                    int ty = std::clamp(map_coord(mousePos.y), 4, mapHeight - 5);
                    for (DROID* d : apsDroidLists.at(0)) {
                        if (d && !d->died && d->selected && d->droidType == DROID_CONSTRUCT) {
                            orderDroidStatsLocDir(d, DORDER_BUILD, &asStructureStats[sIdx], world_coord(tx) + TILE_UNITS / 2, world_coord(ty) + TILE_UNITS / 2, 0, ModeQueue);
                        }
                    }
                    if (!keyDown(KEY_LSHIFT) && !keyDown(KEY_RSHIFT)) pendingCustomStructId.clear();
                }
            }
            if (mousePressed(MOUSE_RMB)) { pendingCustomStructId.clear(); customBuildDrawerOpen = false; }
        } else { pendingCustomStructId.clear(); customBuildDrawerOpen = false; }
    }
    if (!bUsaSimulatorMode && PHYSFS_exists("tests/usa_sim.flag")) { bUsaSimulatorMode = true; }
    if (bUsaSimulatorMode && psWScreen != nullptr)
    {
        if (gameTime < 50 && simArenaInitialized) { simArenaInitialized = false; inGameHudAttached = false; simAttackActive = false; }
        bUsaSessionActive = true;
        usaLzSelectionPending = false;
        if (!simArenaInitialized)
        {
            usaApplyNativeBattleSetup();
            playerPos.p.x = world_coord(usaBeachheadLzX);
            playerPos.p.z = world_coord(usaBeachheadLzY);
            godMode = true; revealAll(0); setRevealStatus(true); radarPermitted = true; preProcessVisibility();
            simArenaInitialized = true;
            combatTimerStarted = true;
        }
        if (!inGameHudAttached && psWScreen->psForm != nullptr)
        {
            inGameHudAttached = true;
            int barW = 900, barH = 34, barX = std::max(10, (static_cast<int>(screenWidth) - barW) / 2);
            W_FORMINIT sForm; sForm.formID = 0; sForm.id = ID_USA_SIM_BAR;
            sForm.x = static_cast<SWORD>(barX); sForm.y = 8; sForm.width = static_cast<UWORD>(barW); sForm.height = static_cast<UWORD>(barH);
            widgAddForm(psWScreen, &sForm);

            auto addSimBtn = [&](UDWORD id, int bx, int bw, const char* txt, std::function<void()> cb) {
                W_BUTINIT bi; bi.formID = ID_USA_SIM_BAR; bi.id = id;
                bi.x = static_cast<SWORD>(bx); bi.y = 3; bi.width = static_cast<UWORD>(bw); bi.height = 28;
                bi.pText = txt;
                if (W_BUTTON* btn = widgAddButton(psWScreen, &bi)) {
                    btn->addOnClickHandler([cb](W_BUTTON&) { cb(); });
                }
            };
            addSimBtn(ID_USA_SIM_SCAV8,   6,   180, "SPAWN SCAV SQUAD (8)", []() { spawnSimScavBatch(false); });
            addSimBtn(ID_USA_SIM_SCAV24,  192, 184, "SPAWN SCAV HORDE (24)", []() { spawnSimScavBatch(true); });
            addSimBtn(ID_USA_SIM_TRUCK,   382, 134, "SPAWN TRUCK", []() { spawnSimTruck(); });
            addSimBtn(ID_USA_SIM_KILLALL, 522, 178, "KILL ALL ENEMIES", []() { killAllSimEnemies(); });
            addSimBtn(ID_USA_SIM_LEAVE,   706, 188, "LEAVE SIMULATION", []() { leaveSimulatorArena(); });
        }
        return;
    }
    auto usaAvatarNukeAllEnemies = []() {
        std::vector<DROID*> enemyDroids;
        std::vector<STRUCTURE*> enemyStructs;
        for (int p = 1; p < MAX_PLAYERS; ++p) {
            for (DROID* d : apsDroidLists.at(p)) {
                if (d && !d->died) enemyDroids.push_back(d);
            }
            for (STRUCTURE* s : apsStructLists.at(p)) {
                if (s && !s->died) enemyStructs.push_back(s);
            }
        }
        for (DROID* d : enemyDroids) {
            if (d && !d->died) destroyDroid(d, gameTime);
        }
        for (STRUCTURE* s : enemyStructs) {
            if (s && !s->died) destroyStruct(s, gameTime);
        }
        if (bUsaTacOpsMode) {
            extern bool usaHandleCustomBattleEnd(bool won);
            usaHandleCustomBattleEnd(true);
        }
    };
    if ((bUsaTacOpsMode || bUsaSessionActive || bUsaSimulatorMode) && (keyDown(KEY_LCTRL) || keyDown(KEY_RCTRL)) && keyPressed(KEY_K))
    {
        usaAvatarNukeAllEnemies();
    }
    
    if (bUsaTacOpsMode && gUsaShowTacOpsCompletionScreen)
    {
        int sw = static_cast<int>(screenWidth), sh = static_cast<int>(screenHeight);
        float sx = static_cast<float>(sw) / 1360.0f, sy = static_cast<float>(sh) / 768.0f;
        int mx = mouseX(), my = mouseY();
        pie_UniTransBoxFill(0, 0, sw, sh, pal_RGBA(4, 8, 14, 200));
        int dw = static_cast<int>(1060 * sx), dh = static_cast<int>(610 * sy);
        int dx0 = (sw - dw) / 2, dy0 = static_cast<int>(78 * sy);
        pie_UniTransBoxFill(dx0, dy0, dx0 + dw, dy0 + dh, pal_RGBA(10, 18, 32, 252));
        iV_Box(dx0, dy0, dx0 + dw, dy0 + dh, pal_RGBA(95, 235, 160, 255));

        const auto& camp = getUsaCampaignState();
        iV_SetTextColour(pal_RGBA(110, 250, 175, 255));
        std::string title = camp.lastBattleTitle.empty() ? "OPERATION SUCCEEDED  //  MISSION DEBRIEFING" : camp.lastBattleTitle;
        iV_DrawText(title.c_str(), static_cast<float>(dx0 + 24 * sx), static_cast<float>(dy0 + 30 * sy), font_large);

        iV_SetTextColour(pal_RGBA(255, 220, 110, 255));
        std::string sub = camp.lastBattleSubtitle.empty()
            ? ("REWARDS: +" + std::to_string(camp.lastOpPowerGained) + " PWR  |  +" + std::to_string(camp.lastOpTechScrapGained) + " TECH SCRAP")
            : camp.lastBattleSubtitle;
        iV_DrawText(sub.c_str(), static_cast<float>(dx0 + 24 * sx), static_cast<float>(dy0 + 58 * sy), font_regular);

        iV_SetTextColour(pal_RGBA(130, 225, 255, 255));
        iV_DrawText("RECOVERED ARMAMENTS & LOOT DROPS:", static_cast<float>(dx0 + 24 * sx), static_cast<float>(dy0 + 92 * sy), font_regular);

        const auto& drops = usaGetTacOpsSessionDrops();
        for (size_t i = 0; i < drops.size() && i < 5; ++i) {
            const auto& it = drops[i];
            int cy = dy0 + static_cast<int>((108 + i * 84) * sy), ch = static_cast<int>(76 * sy), cw = dw - static_cast<int>(48 * sx);
            PIELIGHT rc = (it.rarity == AvatarWeaponRarity::LEGENDARY) ? pal_RGBA(255, 195, 55, 255)
                        : ((it.rarity == AvatarWeaponRarity::EPIC) ? pal_RGBA(195, 105, 255, 255)
                        : ((it.rarity == AvatarWeaponRarity::RARE) ? pal_RGBA(80, 175, 255, 255)
                        : ((it.rarity == AvatarWeaponRarity::UNCOMMON) ? pal_RGBA(85, 235, 125, 255) : pal_RGBA(165, 195, 230, 255))));
            pie_UniTransBoxFill(dx0 + static_cast<int>(24 * sx), cy, dx0 + static_cast<int>(24 * sx) + cw, cy + ch, pal_RGBA(16, 26, 44, 248));
            iV_Box(dx0 + static_cast<int>(24 * sx), cy, dx0 + static_cast<int>(24 * sx) + cw, cy + ch, rc);
            iV_SetTextColour(rc);
            iV_DrawText((std::string("[") + usaGetRarityName(it.rarity) + "] " + it.displayName).c_str(), static_cast<float>(dx0 + 38 * sx), static_cast<float>(cy + 24 * sy), font_regular);
            std::string st;
            if (it.bonusDamagePct > 0) st += "+" + std::to_string(it.bonusDamagePct) + "% DMG  ";
            if (it.bonusRofPct > 0) st += "+" + std::to_string(it.bonusRofPct) + "% ROF  ";
            if (it.bonusArmorPenPct > 0) st += "+" + std::to_string(it.bonusArmorPenPct) + "% PEN  ";
            if (it.bonusRangePct > 0) st += "+" + std::to_string(it.bonusRangePct) + "% RNG  ";
            if (it.bonusRotPct > 0) st += "+" + std::to_string(it.bonusRotPct) + "% ROT";
            if (st.empty()) st = "STANDARD FACTORY SPEC";
            iV_SetTextColour(WZCOL_WHITE);
            iV_DrawText(st.c_str(), static_cast<float>(dx0 + 38 * sx), static_cast<float>(cy + 46 * sy), font_regular);
            if (it.affix != AvatarWeaponAffix::NONE) {
                iV_SetTextColour(pal_RGBA(255, 220, 110, 255));
                iV_DrawText((std::string("SPECIAL AFFIX: ") + usaGetAffixName(it.affix)).c_str(), static_cast<float>(dx0 + 38 * sx), static_cast<float>(cy + 66 * sy), font_regular);
            }
        }

        int btnX = dx0 + dw - static_cast<int>(255 * sx), btnY = dy0 + dh - static_cast<int>(56 * sy);
        int btnW = static_cast<int>(235 * sx), btnH = static_cast<int>(40 * sy);
        bool hov = (mx >= btnX && mx <= btnX + btnW && my >= btnY && my <= btnY + btnH);
        pie_UniTransBoxFill(btnX, btnY, btnX + btnW, btnY + btnH, hov ? pal_RGBA(34, 122, 82, 255) : pal_RGBA(24, 92, 60, 255));
        iV_Box(btnX, btnY, btnX + btnW, btnY + btnH, pal_RGBA(95, 235, 160, 255));
        iV_SetTextColour(WZCOL_WHITE);
        iV_DrawText("RETURN TO WORLD MAP", static_cast<float>(btnX + 24 * sx), static_cast<float>(btnY + 25 * sy), font_regular);

        if ((hov && mousePressed(MOUSE_LMB)) || keyPressed(KEY_RETURN)) {
            extern bool bUsaReturnToEditorAfterSim, bUsaSimulatorFromOverworld, bUsaSimulatorMode, bUsaPrebattle;
            gUsaShowTacOpsCompletionScreen = false;
            bUsaTacOpsMode = false;
            getUsaCampaignState().saveToPhysfs();
            leaveSimulatorArena();
            bUsaReturnToEditorAfterSim = false;
            bUsaSimulatorFromOverworld = false;
            bUsaSimulatorMode = false;
            bUsaPrebattle = true;
        }
        return;
    }
        {
        extern void usaSetPrinterBeam(uint32_t id, Vector3i sp, Vector3i un, float pr);
        extern void usaClearPrinterBeam(uint32_t id);
        extern void usaClearAllPrinterBeams();
        struct ActivePrintJob { uint32_t droidId; int player; uint32_t startMs; int groundZ; int targetX; int targetY; uint32_t printerId; };
        struct PrinterState { int slotIdx; uint32_t activeDroidId; std::vector<uint32_t> stagedIds; };
        static std::vector<ActivePrintJob> sActivePrints;
        static std::unordered_map<uint32_t, PrinterState> sPrinterStates;
        static uint32_t sLastSparkTick = 0, sLastChimneySmoke = 0;
        if (gameTime < 100) { sActivePrints.clear(); sPrinterStates.clear(); sDroidPrintProgressMap.clear(); usaClearAllPrinterBeams(); sLastSparkTick = 0; sLastChimneySmoke = 0; }
        if (!gamePaused() && gameTime > 1000)
        {
            if ((gameTime - sLastChimneySmoke) >= 420)
            {
                sLastChimneySmoke = gameTime;
                for (int p = 1; p < MAX_PLAYERS; ++p)
                {
                    for (STRUCTURE* ps : apsStructLists.at(p))
                    {
                        if (!ps || ps->died || ps->status != SS_BUILT || !ps->pStructureType || ps->pStructureType->id != "ScavMatterPrinter") continue;
                        Vector3i ch1(ps->pos.x - 106, ps->pos.z + 158, ps->pos.y + 42);
                        effectGiveAuxVar(115);
                        addEffect(&ch1, EFFECT_SMOKE, SMOKE_TYPE_DRIFTING, false, nullptr, 0, gameTime);
                        Vector3i ch2(ps->pos.x - 106, ps->pos.z + 148, ps->pos.y + 82);
                        effectGiveAuxVar(105);
                        addEffect(&ch2, EFFECT_SMOKE, SMOKE_TYPE_DRIFTING, false, nullptr, 0, gameTime);
                        Vector3i arcPos(ps->pos.x + 15, ps->pos.z + 174, ps->pos.y + 10);
                        addEffect(&arcPos, EFFECT_EXPLOSION, EXPLOSION_TYPE_DISCOVERY, false, nullptr, 0, gameTime);
                    }
                }
            }
            // 1. Update active ground-up crimson construction prints (1350ms per unit)
            if ((gameTime - sLastSparkTick) >= 75)
            {
                sLastSparkTick = gameTime;
                for (size_t idx = 0; idx < sActivePrints.size(); )
                {
                    auto& job = sActivePrints[idx];
                    DROID* jd = IdToDroid(job.droidId, job.player);
                    if (!jd || jd->died) {
                        sDroidPrintProgressMap.erase(job.droidId); usaClearPrinterBeam(job.printerId);
                        auto pit = sPrinterStates.find(job.printerId);
                        if (pit != sPrinterStates.end() && pit->second.activeDroidId == job.droidId) pit->second.activeDroidId = 0;
                        sActivePrints.erase(sActivePrints.begin() + idx);
                        continue;
                    }
                    float prog = std::min<float>(1.0f, float(gameTime - job.startMs) / 1350.0f);
                    sDroidPrintProgressMap[job.droidId] = prog;
                    jd->pos.z = job.groundZ;
                    if (STRUCTURE* pr = IdToStruct(job.printerId, job.player)) { usaSetPrinterBeam(job.printerId, Vector3i(pr->pos.x + 15, pr->pos.z + 172, -(pr->pos.y - 10)), Vector3i(jd->pos.x, job.groundZ + static_cast<int>(prog * 24.0f), -jd->pos.y), prog); }
                    if (prog >= 1.0f) {
                        sDroidPrintProgressMap.erase(job.droidId); usaClearPrinterBeam(job.printerId);
                        auto pit = sPrinterStates.find(job.printerId);
                        if (pit != sPrinterStates.end()) {
                            pit->second.activeDroidId = 0;
                            pit->second.stagedIds.push_back(job.droidId);
                            // Once all 8 staging slots around the Matter Printer are printed, launch the full staged wave!
                            if (pit->second.stagedIds.size() >= 8) {
                                for (uint32_t sid : pit->second.stagedIds) {
                                    if (DROID* sd = IdToDroid(sid, job.player)) {
                                        if (!sd->died) orderDroidLoc(sd, DORDER_SCOUT, job.targetX, job.targetY, ModeImmediate);
                                    }
                                }
                                pit->second.stagedIds.clear();
                            }
                        }
                        sActivePrints.erase(sActivePrints.begin() + idx);
                    }
                    else { ++idx; }
                }
            }

            // 2. Each ScavMatterPrinter builds 1 unit at a time in sequence across 8 perimeter slots around the structure
            static const int ringDx[8] = { -160,   0,  160,  220,  160,    0, -160, -220 };
            static const int ringDy[8] = { -210, -220, -210,    0,  210,  220,  210,    0 };
            static const uint16_t ringDir[8] = { 32768, 32768, 32768, 16384, 0, 0, 0, 49152 };
            struct PrintDef { const char* name; const char* body; const char* prop; const char* weap; };
            static const PrintDef pDefs[] = {
                { "Printed Trike", "B4body-sml-trike01", "BaBaProp", "BaBaMG" },
                { "Printed Buggy", "B3body-sml-buggy01", "BaBaProp", "BaBaMG" },
                { "Printed Rocket Buggy", "B3bodyRKbuggy01", "BaBaProp", "BabaPitRocket" },
                { "Printed Cannon Truck", "ScavTruckBody", "BaBaProp", "BaBaCannon" },
                { "Printed Raider", "B1BaBaPerson01", "BaBaLegs", "BaBaMG" }
            };
            DROID* p0Target = nullptr;
            for (DROID* d0 : apsDroidLists.at(0)) { if (d0 && !d0->died) { p0Target = d0; break; } }
            int atkX = p0Target ? p0Target->pos.x : world_coord(mapWidth / 2);
            int atkY = p0Target ? p0Target->pos.y : world_coord(mapHeight - 16);

            for (int p = 1; p < MAX_PLAYERS; ++p)
            {
                if (apsDroidLists.at(p).size() >= 64) continue;
                for (STRUCTURE* ps : apsStructLists.at(p))
                {
                    if (!ps || ps->died || ps->status != SS_BUILT || !ps->pStructureType || ps->pStructureType->id != "ScavMatterPrinter") continue;
                    auto& pst = sPrinterStates[ps->id];
                    if (pst.activeDroidId != 0 && IdToDroid(pst.activeDroidId, p) != nullptr) continue;
                    pst.activeDroidId = 0;

                    int slot = pst.slotIdx % 8;
                    pst.slotIdx++;
                    const auto& pd = pDefs[(++simSpawnSeq) % 5];
                    int bi = getCompFromID(COMP_BODY, WzString::fromUtf8(pd.body)); if (bi < 0) bi = getCompFromID(COMP_BODY, WzString::fromUtf8("Body1REC"));
                    int pi = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(pd.prop)); if (pi < 0) pi = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("wheeled01"));
                    int wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(pd.weap)); if (wi < 0) wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8("MG1Mk1"));
                    if (bi < 0 || pi < 0) continue;

                    auto ut = std::make_unique<DROID_TEMPLATE>();
                    ut->name = WzString::fromUtf8(pd.name); ut->id = WzString::fromUtf8("ScavPrint_" + std::to_string(simSpawnSeq));
                    for (int c = 0; c < DROID_MAXCOMP; ++c) ut->asParts[c] = 0;
                    ut->asParts[COMP_BODY] = bi; ut->asParts[COMP_PROPULSION] = pi;
                    if (wi >= 0) { ut->numWeaps = 1; *(ut->asWeaps) = wi; }
                    ut->droidType = droidTemplateType(ut.get());
                    if (DROID_TEMPLATE* pt = addTemplate(p, std::move(ut))) {
                        int sx = std::max(TILE_UNITS * 4, std::min(world_coord(mapWidth - 4), ps->pos.x + ringDx[slot]));
                        int sy = std::max(TILE_UNITS * 4, std::min(world_coord(mapHeight - 4), ps->pos.y + ringDy[slot]));
                        if (DROID* sc = reallyBuildDroid(pt, Position(sx, sy, 0), p, false)) {
                            int gz = map_Height(sx, sy);
                            sc->pos.z = gz;
                            sc->rot.direction = ringDir[slot];
                            addDroid(sc, apsDroidLists);
                            pst.activeDroidId = sc->id;
                            sDroidPrintProgressMap[sc->id] = 0.05f;
                            sActivePrints.push_back({ sc->id, p, gameTime, gz, atkX, atkY, ps->id });
                        }
                    }
                }
            }
        }
    }
    if (bUsaTacOpsMode && psWScreen != nullptr && psWScreen->psForm != nullptr)
    {
        static bool tacHudAttached = false;
        if (gameTime < 50) tacHudAttached = false;
        if (!tacHudAttached)
        {
            tacHudAttached = true;
            W_BUTINIT nb; nb.formID = 0; nb.id = 91598;
            nb.x = static_cast<SWORD>(std::max(10, static_cast<int>(screenWidth) - 455)); nb.y = 10; nb.width = 215; nb.height = 30;
            nb.pText = "[TEST] NUKE ALL ENEMIES";
            if (W_BUTTON* nbtn = widgAddButton(psWScreen, &nb)) {
                nbtn->addOnClickHandler([usaAvatarNukeAllEnemies](W_BUTTON&) {
                    usaAvatarNukeAllEnemies();
                });
            }
            W_BUTINIT eb; eb.formID = 0; eb.id = 91599;
            eb.x = static_cast<SWORD>(std::max(10, static_cast<int>(screenWidth) - 230)); eb.y = 10; eb.width = 215; eb.height = 30;
            eb.pText = "EXTRACT TO WORLD MAP";
            if (W_BUTTON* btn = widgAddButton(psWScreen, &eb)) {
                btn->addOnClickHandler([](W_BUTTON&) {
                    bUsaTacOpsMode = false;
                    extern bool bUsaSimulatorFromOverworld; bUsaSimulatorFromOverworld = false;
                    bUsaGeneralDesignMode = false;
                    usaOverworldDesignMode = UsaOverworldDesignMode::NONE;
                    getUsaCampaignState().saveToPhysfs();
                    leaveSimulatorArena();
                });
            }
        }
    }
    if (!bUsaSessionActive || psWScreen == nullptr) return;
    alliances[0][1] = ALLIANCE_BROKEN; alliances[1][0] = ALLIANCE_BROKEN;
    revealAll(1);
    for (DROID* d0 : apsDroidLists.at(0)) { if (d0 && !d0->died) d0->visible[1] = UBYTE_MAX; }
    for (STRUCTURE* s0 : apsStructLists.at(0)) { if (s0 && !s0->died) s0->visible[1] = UBYTE_MAX; }

    UsaCampaignState& campState = getUsaCampaignState(); if (bUsaSimulatorMode || bUsaTacOpsMode || campState.activeSessionIsBaseMode) { usaLzSelectionPending = false; usaScavAwarenessSeconds = 0; }
    static bool dropshipUnloaded = false, dropshipDeparted = false;
    static int landedTicks = 0;
    static UDWORD lastShipTick = 0;

    if (!combatTimerStarted)
    {
        dropshipUnloaded = false; dropshipDeparted = false; landedTicks = 0;
        scavWaveIndex = 1; scavWaveAttacking = false; scavUnawareStartTick = 0; scavAwareOfPlayer = false; initialScavCoreStructs.clear();
        usaApplyNativeBattleSetup();
        for (STRUCTURE* s : apsStructLists.at(1))
            if (s && !s->died && s->pStructureType->type != REF_WALL && s->pStructureType->type != REF_WALLCORNER)
                initialScavCoreStructs.emplace_back(s->pStructureType->id.toUtf8(), map_coord(s->pos.x), map_coord(s->pos.y));
        combatTimerStarted = true; godMode = true; revealAll(0); setRevealStatus(true); radarPermitted = true; preProcessVisibility();
        if (!bUsaSimulatorMode && !bUsaTacOpsMode && !campState.activeSessionIsBaseMode && !campState.activeSessionIsDefense)
        {
            // Find best safe LZ near empty resource features and >= 26 tiles from enemy structures
            int bestX = usaBeachheadLzX, bestY = usaBeachheadLzY, bestScore = -999999;
            for (int y = 12; y < mapHeight - 12; y += 4)
            {
                for (int x = 12; x < mapWidth - 12; x += 4)
                {
                    if (TileHasStructure(mapTile(x, y)) || fpathBlockingTile(x, y, PROPULSION_TYPE_WHEELED)) continue;
                    double minEnemyDist = 999.0;
                    for (STRUCTURE* es : apsStructLists.at(1))
                        if (es && !es->died) minEnemyDist = std::min(minEnemyDist, std::hypot(x - map_coord(es->pos.x), y - map_coord(es->pos.y)));
                    if (minEnemyDist < 26.0) continue;
                    int nearOil = 0;
                    for (int oy = std::max(4, y - 14); oy <= std::min(mapHeight - 5, y + 14); ++oy)
                        for (int ox = std::max(4, x - 14); ox <= std::min(mapWidth - 5, x + 14); ++ox)
                            if (BASE_OBJECT* obj = mapTile(ox, oy)->psObject)
                                if (obj->type == OBJ_FEATURE && static_cast<FEATURE*>(obj)->psStats && static_cast<FEATURE*>(obj)->psStats->subType == FEAT_OIL_RESOURCE) nearOil++;
                    int score = nearOil * 40 + static_cast<int>(std::min(45.0, minEnemyDist));
                    if (score > bestScore) { bestScore = score; bestX = x; bestY = y; }
                }
            }
            usaBeachheadLzX = bestX; usaBeachheadLzY = bestY;
            usaLzBoxMinX = std::max(8, bestX - 8); usaLzBoxMaxX = std::min(mapWidth - 9, bestX + 8);
            usaLzBoxMinY = std::max(8, bestY - 8); usaLzBoxMaxY = std::min(mapHeight - 9, bestY + 8);
            usaLzSelectionPending = true;
            
            playerPos.p.x = world_coord(bestX); playerPos.p.z = world_coord(bestY);
        }
        else { usaLzSelectionPending = false; } if (bUsaTacOpsMode) usaLzSelectionPending = false;
    }

    if (!bUsaSimulatorMode && !bUsaTacOpsMode && !campState.activeSessionIsDefense && !dropshipDeparted)
    {
        DROID* ship = nullptr;
        for (DROID* d : apsDroidLists.at(0))
            if (d && !d->died && (d->droidType == DROID_TRANSPORTER || d->droidType == DROID_SUPERTRANSPORTER || std::string(d->aName) == "Invasion Dropship"))
                { ship = d; break; }
        bool stepShip = (gameTime - lastShipTick >= 25);
        if (stepShip) lastShipTick = gameTime;
        if (usaLzSelectionPending)
        {
            if (ship != nullptr) { ship->sMove.Status = MOVEINACTIVE; ship->pos.x = -1000; ship->pos.y = -1000; ship->pos.z = 1200; }
        }
        else
        {
            if (ship != nullptr && ship->pos.x < 0) { int ex = (usaBeachheadLzX < mapWidth / 2) ? 3 : (mapWidth - 4); int ey = (usaBeachheadLzY < mapHeight / 2) ? 3 : (mapHeight - 4); ship->pos.x = world_coord(ex) + TILE_UNITS / 2; ship->pos.y = world_coord(ey) + TILE_UNITS / 2; ship->pos.z = map_Height(ship->pos.x, ship->pos.y) + 340; } if (ship == nullptr && !dropshipUnloaded)
            {
                int tIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("TransporterBody"));
                int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("V-Tol"));
                if (tIdx >= 0 && pIdx >= 0)
                {
                    auto tt = std::make_unique<DROID_TEMPLATE>();
                    tt->name = WzString::fromUtf8("Invasion Dropship");
                    tt->id = WzString::fromUtf8("UsaInvDropship_" + std::to_string(gameTime));
                    for (int k = 0; k < DROID_MAXCOMP; ++k) tt->asParts[k] = 0;
                    tt->asParts[COMP_BODY] = tIdx; tt->asParts[COMP_PROPULSION] = pIdx;
                    tt->droidType = DROID_TRANSPORTER;
                    int edgeX = (usaBeachheadLzX < mapWidth / 2) ? 3 : (mapWidth - 4);
                    int edgeY = (usaBeachheadLzY < mapHeight / 2) ? 3 : (mapHeight - 4);
                    int wx = world_coord(edgeX) + TILE_UNITS / 2, wy = world_coord(edgeY) + TILE_UNITS / 2;
                    if (DROID* ns = reallyBuildDroid(tt.get(), Position(wx, wy, map_Height(wx, wy) + 340), 0, false))
                    {
                        ns->droidType = DROID_TRANSPORTER;
                        addDroid(ns, apsDroidLists);
                        ship = ns;
                    }
                }
            }
            if (ship != nullptr && stepShip)
        {
            ship->sMove.Status = MOVEINACTIVE; ship->rot.pitch = 0;
            if (!dropshipUnloaded)
            {
                int targetWx = world_coord(usaBeachheadLzX) + TILE_UNITS / 2, targetWy = world_coord(usaBeachheadLzY) + TILE_UNITS / 2;
                double dx = targetWx - ship->pos.x, dy = targetWy - ship->pos.y, dist = std::hypot(dx, dy);
                int groundZ = map_Height(ship->pos.x, ship->pos.y);
                if (dist > 48.0)
                {
                    ship->pos.x += static_cast<int>((dx / dist) * 16.0);
                    ship->pos.y += static_cast<int>((dy / dist) * 16.0);
                    ship->rot.direction = static_cast<uint16_t>(std::atan2(dx, dy) * 32768.0 / 3.14159265);
                    int desiredZ = groundZ + std::max(24, static_cast<int>(dist * 0.25));
                    ship->pos.z = (ship->pos.z > desiredZ) ? std::max(desiredZ, ship->pos.z - 14) : desiredZ;
                }
                else
                {
                    ship->pos.x = targetWx; ship->pos.y = targetWy;
                    ship->pos.z = std::max(groundZ + 8, ship->pos.z - 16);
                    if (ship->pos.z <= groundZ + 14) landedTicks++;
                }
                if (landedTicks >= 12)
                {
                    dropshipUnloaded = true; int cap = 10;
                    if (campState.invasionLoadout.empty())
                    {
                        campState.invasionLoadout.push_back({"Viper MG Wheels", "Body1REC", "wheeled01", "MG1Mk1", 8});
                    }
                    for (const auto& item : campState.invasionLoadout)
                    {
                        for (int n = 0; n < item.count && cap > 0; ++n, --cap)
                        {
                            int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(item.bodyId));
                            int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(item.propId));
                            int wIdx = getCompFromID(COMP_WEAPON, WzString::fromUtf8(item.weaponId));
                            if (bIdx < 0 || pIdx < 0) continue;
                            auto tmpl = std::make_unique<DROID_TEMPLATE>();
                            tmpl->name = WzString::fromUtf8(item.name);
                            tmpl->id = WzString::fromUtf8("Inv_" + std::to_string(gameTime) + "_" + std::to_string(cap));
                            for (int k = 0; k < DROID_MAXCOMP; ++k) tmpl->asParts[k] = 0;
                            tmpl->asParts[COMP_BODY] = bIdx; tmpl->asParts[COMP_PROPULSION] = pIdx;
                            if (wIdx >= 0) { tmpl->numWeaps = 1; *(tmpl->asWeaps) = wIdx; tmpl->droidType = DROID_WEAPON; }
                            else { tmpl->droidType = droidTemplateType(tmpl.get()); }
                            if (DROID_TEMPLATE* pt = addTemplate(0, std::move(tmpl)))
                            {
                                int sx = std::clamp(usaBeachheadLzX + ((10 - cap) % 4) - 1, 2, mapWidth - 3);
                                int sy = std::clamp(usaBeachheadLzY + 2 + ((10 - cap) / 4), 2, mapHeight - 3);
                                DROID* nd = reallyBuildDroid(pt, Position(world_coord(sx) + TILE_UNITS / 2, world_coord(sy) + TILE_UNITS / 2, 0), 0, false);
                                if (!nd) nd = reallyBuildDroid(pt, Position(world_coord(usaBeachheadLzX) + TILE_UNITS / 2, world_coord(usaBeachheadLzY + 2) + TILE_UNITS / 2, 0), 0, false);
                                if (nd) addDroid(nd, apsDroidLists);
                            }
                        }
                    }
                    for (int e = 0; e < 2; ++e)
                    {
                        int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("Body1REC")), pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("wheeled01")), cIdx = getCompFromID(COMP_CONSTRUCT, WzString::fromUtf8("Spade1Mk1"));
                        if (bIdx >= 0 && pIdx >= 0 && cIdx >= 0)
                        {
                            auto tmpl = std::make_unique<DROID_TEMPLATE>();
                            tmpl->name = WzString::fromUtf8("Combat Engineer");
                            tmpl->id = WzString::fromUtf8("Eng_" + std::to_string(e) + "_" + std::to_string(gameTime));
                            for (int k = 0; k < DROID_MAXCOMP; ++k) tmpl->asParts[k] = 0;
                            tmpl->asParts[COMP_BODY] = bIdx; tmpl->asParts[COMP_PROPULSION] = pIdx; tmpl->asParts[COMP_CONSTRUCT] = cIdx;
                            tmpl->droidType = DROID_CONSTRUCT;
                            if (DROID_TEMPLATE* pt = addTemplate(0, std::move(tmpl)))
                                if (DROID* nd = reallyBuildDroid(pt, Position(world_coord(usaBeachheadLzX + e) + TILE_UNITS / 2, world_coord(usaBeachheadLzY + 2) + TILE_UNITS / 2, 0), 0, false))
                                    addDroid(nd, apsDroidLists);
                        }
                    }
                }
            }
            else
            {
                int edgeX = (usaBeachheadLzX < mapWidth / 2) ? 3 : (mapWidth - 4), edgeY = (usaBeachheadLzY < mapHeight / 2) ? 3 : (mapHeight - 4); int edgeWx = world_coord(edgeX) + TILE_UNITS / 2, edgeWy = world_coord(edgeY) + TILE_UNITS / 2, groundZ = map_Height(ship->pos.x, ship->pos.y);
                double dx = edgeWx - ship->pos.x, dy = edgeWy - ship->pos.y, dist = std::hypot(dx, dy);
                if (ship->pos.z < groundZ + 220 && dist > 120.0) ship->pos.z += 16;
                else if (dist > 64.0) { ship->pos.x += static_cast<int>((dx / dist) * 18.0); ship->pos.y += static_cast<int>((dy / dist) * 18.0); ship->rot.direction = static_cast<uint16_t>(std::atan2(dx, dy) * 32768.0 / 3.14159265); ship->pos.z = groundZ + 260; }
                else { dropshipDeparted = true; vanishDroid(ship); }
            }
        }
        }
    }
    if (bUsaSimulatorMode || campState.activeSessionIsBaseMode) return;

    static UDWORD lastAiTick = 0;
    if (gameTime - lastAiTick < GAME_TICKS_PER_SEC) return;
    lastAiTick = gameTime;

    detonateOrphanedScavWalls();

    if (bUsaTacOpsMode)
    {
        usaLzSelectionPending = false;
        if (gameTime < 400) {
            for (int p = 0; p < 2; ++p) {
                std::vector<STRUCTURE*> techRm;
                for (STRUCTURE* s : apsStructLists.at(p)) {
                    if (!s || s->died) continue;
                    std::string sid = s->pStructureType->id.toUtf8();
                    if (p == 0 || sid == "A0CommandCentre" || sid == "A0LightFactory" || sid == "A0PowerGenerator" || sid == "A0ResearchFacility" || sid == "A0CyborgFactory")
                        techRm.push_back(s);
                }
                for (STRUCTURE* s : techRm) removeStruct(s, true);
                std::vector<DROID*> truckRm;
                for (DROID* d : apsDroidLists.at(p)) {
                    if (d && !d->died && d->droidType == DROID_CONSTRUCT) truckRm.push_back(d);
                }
                for (DROID* d : truckRm) vanishDroid(d);
            }
        }
        static UDWORD lastTacOpsProdTick = 0;
        static bool tacOpsCleared = false;
        static bool tacOpsTransportLanded = false;
        static int extX = 32, extY = 12;
        if (gameTime < 100) { lastTacOpsProdTick = 0; tacOpsCleared = false; tacOpsTransportLanded = false; }

        STRUCTURE* activeFactory = nullptr;
        int remainingCoreStructs = 0;
        for (STRUCTURE* s : apsStructLists.at(1))
        {
            if (!s || s->died) continue;
            std::string sid = s->pStructureType->id.toUtf8();
            bool isWall = (s->pStructureType->type == REF_WALL || s->pStructureType->type == REF_WALLCORNER || sid.find("Wall") != std::string::npos);
            if (!isWall)
            {
                remainingCoreStructs++;
                if (s->pStructureType->type == REF_FACTORY || sid.find("Factory") != std::string::npos || sid.find("BaBa") != std::string::npos && s->capacity > 0) activeFactory = s;
            }
        }
        int remainingScavUnits = 0;
        for (DROID* d : apsDroidLists.at(1)) if (d && !d->died) remainingScavUnits++;

        // Crude Matter-Printing Factories: rapidly print 6-unit clone blocks every 5s, stage at factory, then attack in 18-unit mob clusters
        if (activeFactory && remainingScavUnits < 60 && (gameTime - lastTacOpsProdTick >= GAME_TICKS_PER_SEC * 5))
        {
            lastTacOpsProdTick = gameTime;
            int fx = map_coord(activeFactory->pos.x), fy = map_coord(activeFactory->pos.y);
            bool foundTile = false;
            for (int r = 2; r <= 7 && !foundTile; ++r) {
                for (int dy = -r; dy <= r && !foundTile; ++dy) {
                    for (int dx = -r; dx <= r && !foundTile; ++dx) {
                        int tx = std::clamp(fx + dx, 3, mapWidth - 4), ty = std::clamp(fy + dy, 3, mapHeight - 4);
                        if (!TileHasStructure(mapTile(tx, ty)) && !fpathBlockingTile(tx, ty, PROPULSION_TYPE_WHEELED)) {
                            fx = tx; fy = ty; foundTile = true;
                        }
                    }
                }
            }
            const char* bIds[3] = { "B4body-sml-trike01", "B3body-sml-buggy01", "B2crJeep" };
            const char* wIds[3] = { "BaBaMG", "BaBaCannon", "BaBaRocket" };
            for (int m = 0; m < 6; ++m) {
                int pick = ((gameTime / GAME_TICKS_PER_SEC) + m) % 3;
                int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(bIds[pick]));
                int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("BaBaProp"));
                int wIdx = getCompFromID(COMP_WEAPON, WzString::fromUtf8(wIds[pick]));
                if (bIdx >= 0 && pIdx >= 0 && wIdx >= 0) {
                    auto tmpl = std::make_unique<DROID_TEMPLATE>();
                    tmpl->name = WzString::fromUtf8("Scav Matter-Clone");
                    tmpl->id = WzString::fromUtf8("TacOpsScav_" + std::to_string(gameTime) + "_" + std::to_string(m));
                    for (int k = 0; k < DROID_MAXCOMP; ++k) tmpl->asParts[k] = 0;
                    tmpl->asParts[COMP_BODY] = bIdx; tmpl->asParts[COMP_PROPULSION] = pIdx; *(tmpl->asWeaps) = wIdx;
                    tmpl->numWeaps = 1; tmpl->droidType = DROID_WEAPON;
                    if (DROID_TEMPLATE* pt = addTemplate(1, std::move(tmpl))) {
                        int sx = std::clamp(fx + (m % 3) - 1, 2, mapWidth - 3);
                        int sy = std::clamp(fy + (m / 3), 2, mapHeight - 3);
                        if (DROID* d = reallyBuildDroid(pt, Position(world_coord(sx) + TILE_UNITS / 2, world_coord(sy) + TILE_UNITS / 2, 0), 1, false)) {
                            addDroid(d, apsDroidLists);
                            orderDroid(d, DORDER_HOLD, ModeImmediate);
                        }
                    }
                }
            }
        }

        DROID* avatar = nullptr;
        for (DROID* d : apsDroidLists.at(0)) {
            if (d && !d->died && d->droidType != DROID_TRANSPORTER && d->droidType != DROID_SUPERTRANSPORTER) { avatar = d; break; }
        }
        if (!avatar && !tacOpsCleared && gameTime > 120)
        {
            tacOpsCleared = true;
            usaHandleCustomBattleEnd(false);
            return;
        }
        if (avatar) {
            int stagedCount = 0;
            bool stagedEngaged = false;
            for (DROID* d : apsDroidLists.at(1)) {
                if (!d || d->died || d->droidType == DROID_CONSTRUCT) continue;
                if (d->order.type != DORDER_ATTACK) {
                    stagedCount++;
                    if (d->body < d->originalBody || iHypot((d->pos - avatar->pos).xy()) <= TILE_UNITS * 22) stagedEngaged = true;
                }
            }
            if (stagedCount >= 18 || stagedEngaged) {
                for (DROID* d : apsDroidLists.at(1)) {
                    if (d && !d->died && d->droidType != DROID_CONSTRUCT && d->order.type != DORDER_ATTACK) {
                        orderDroidObj(d, DORDER_ATTACK, avatar, ModeImmediate);
                    }
                }
            }
            for (STRUCTURE* s : apsStructLists.at(1)) {
                if (!s || s->died || s->numWeaps == 0 || s->asWeaps[0].nStat == 0) continue;
                WEAPON_STATS* ws = &asWeaponStats[s->asWeaps[0].nStat];
                int rng = proj_GetLongRange(*ws, 1);
                if (iHypot((s->pos - avatar->pos).xy()) <= rng) {
                    setStructureTarget(s, avatar, 0, ORIGIN_VISUAL);
                    combFire(&s->asWeaps[0], s, avatar, 0);
                }
            }
        }

        if (remainingCoreStructs == 0 && remainingScavUnits == 0 && !tacOpsCleared && gameTime > 120)
        {
            tacOpsCleared = true;
            usaHandleCustomBattleEnd(true);
            return;
        }
        if (false)
        {
            extX = mapWidth / 2; extY = 12;
            for (int r = 0; r < 14; ++r) {
                if (!fpathBlockingTile(extX, extY + r, PROPULSION_TYPE_WHEELED) && !TileHasStructure(mapTile(extX, extY + r))) { extY += r; break; }
            }
            int tIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("TransporterBody"));
            int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("V-Tol"));
            if (tIdx >= 0 && pIdx >= 0) {
                auto tt = std::make_unique<DROID_TEMPLATE>();
                tt->name = WzString::fromUtf8("Extraction Transport");
                tt->id = WzString::fromUtf8("TacOpsExtract_" + std::to_string(gameTime));
                for (int k = 0; k < DROID_MAXCOMP; ++k) tt->asParts[k] = 0;
                tt->asParts[COMP_BODY] = tIdx; tt->asParts[COMP_PROPULSION] = pIdx;
                tt->numWeaps = 0; tt->droidType = DROID_TRANSPORTER;
                if (DROID_TEMPLATE* pt = addTemplate(0, std::move(tt))) {
                    if (DROID* ship = reallyBuildDroid(pt, Position(world_coord(extX) + TILE_UNITS / 2, world_coord(extY) + TILE_UNITS / 2, 0), 0, false)) {
                        addDroid(ship, apsDroidLists);
                        tacOpsTransportLanded = true;
                    }
                }
            }
            addConsoleMessage("AREA CLEAR! Extraction Transport has landed at the NORTH end of the corridor — board it to extract!", DEFAULT_JUSTIFY, SYSTEM_MESSAGE);
        }

        // Check if Command Avatar boarded the Extraction Transport
        if (tacOpsTransportLanded && avatar)
        {
            if (iHypot((avatar->pos - Position(world_coord(extX) + TILE_UNITS / 2, world_coord(extY) + TILE_UNITS / 2, 0)).xy()) <= TILE_UNITS * 4)
            {
                tacOpsTransportLanded = false;
                bUsaTacOpsMode = false;
                
                gUsaShowTacOpsCompletionScreen = true;
                leaveSimulatorArena();
            }
        }
        return;
    }

    bool isScav = ((campState.activeTargetIndex >= 0 && isUsaScavFaction(campState.states[campState.activeTargetIndex].owner)) ||
                   loadBriefingJson().factionName.find("Scav") != std::string::npos);
    if (!isScav)
    {
        addPower(1, 2500);
        usaProduceOpforUnits(false, 80, false);
        dispatchOpforOrders(true);
        return;
    }

    if (usaLzSelectionPending)
    {
        usaScavAwarenessSeconds = 300;
        for (DROID* d : apsDroidLists.at(1))
            if (d && !d->died && d->order.type != DORDER_HOLD) orderDroid(d, DORDER_HOLD, ModeImmediate);
        return;
    }

    if (scavUnawareStartTick == 0)
    {
        scavUnawareStartTick = gameTime;
        scavAwareOfPlayer = false;
    }

    if (!scavAwareOfPlayer)
    {
        for (DROID* d : apsDroidLists.at(1))
            if (d && !d->died && d->body < d->originalBody) { scavAwareOfPlayer = true; break; }
        if (!scavAwareOfPlayer)
            for (STRUCTURE* s : apsStructLists.at(1))
                if (s && !s->died && s->body < s->structureBody()) { scavAwareOfPlayer = true; break; }

        int elapsedSec = static_cast<int>((gameTime - scavUnawareStartTick) / GAME_TICKS_PER_SEC);
        int remSec = std::max(0, 300 - elapsedSec);
        usaScavAwarenessSeconds = remSec;
        if (remSec <= 0) scavAwareOfPlayer = true;
    }

    if (!scavAwareOfPlayer)
    {
        // Force every Scav unit on the map to hold position until timer expires or player engages
        for (DROID* d : apsDroidLists.at(1))
            if (d && !d->died && d->order.type != DORDER_HOLD) orderDroid(d, DORDER_HOLD, ModeImmediate);
        return;
    }
    usaScavAwarenessSeconds = 0;

    static const size_t waveCaps[6] = { 0, 50, 100, 150, 200, 250 };
    size_t combatCount = 0;
    for (DROID* d : apsDroidLists.at(1))
        if (d && !d->died && d->droidType != DROID_CONSTRUCT) combatCount++;

    if (scavWaveIndex <= 5)
    {
        size_t targetWaveSize = waveCaps[scavWaveIndex];
        addPower(1, 5000);
        if (!scavWaveAttacking)
        {
            usaProduceOpforUnits(true, targetWaveSize, false);
            dispatchOpforOrders(false);
            bool engagedByPlayer = false;
            for (DROID* d : apsDroidLists.at(1))
                if (d && !d->died && d->body < d->originalBody) { engagedByPlayer = true; break; }
            if (combatCount >= targetWaveSize || (engagedByPlayer && combatCount >= targetWaveSize / 2))
            {
                scavWaveAttacking = true;
                dispatchOpforOrders(true);
            }
        }
        else
        {
            dispatchOpforOrders(true);
            if (combatCount <= 4)
            {
                scavWaveAttacking = false;
                scavWaveIndex++;
            }
        }
    }
    else
    {
        addPower(1, 3500);
        usaProduceOpforUnits(true, 45, true);
        runScavBuilderAndGarrisonPosture();
    }
}

bool usaEnsureOverworldDesignAssets() { return usaEnsureOverworldDesignAssetsInternal(); }

struct PrinterBeamTarget { Vector3i spirePos; Vector3i unitPos; float prog; };
std::unordered_map<uint32_t, PrinterBeamTarget> sPrinterBeamMap;
bool usaGetPrinterActiveBeam(uint32_t printerId, Vector3i& outSpire, Vector3i& outUnit, float& outProg) {
    auto it = sPrinterBeamMap.find(printerId);
    if (it == sPrinterBeamMap.end()) return false;
    outSpire = it->second.spirePos;
    outUnit = it->second.unitPos;
    outProg = it->second.prog;
    return true;
}
void usaSetPrinterBeam(uint32_t id, Vector3i sp, Vector3i un, float pr) { sPrinterBeamMap[id] = { sp, un, pr }; }
void usaClearPrinterBeam(uint32_t id) { sPrinterBeamMap.erase(id); }
void usaClearAllPrinterBeams() { sPrinterBeamMap.clear(); }
