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
    bool overworldDesignStatsLoaded = false;

    bool usaEnsureOverworldDesignAssetsInternal()
    {
        if (overworldDesignStatsLoaded) return true;
        rebuildSearchPath(mod_multiplay, true);
        for (int blk = 1; blk <= 4; ++blk) { resReleaseBlockData(blk); } resLoad("wrf/vidmem3.wrf", 1);
        resLoad("wrf/basic.wrf", 2);
        resLoad("wrf/stats.wrf", 3);
        resLoad("wrf/camres.wrf", 4);
        if (IntImages == nullptr) imageInitBitmaps();
        auto allocList = [](COMPONENT_TYPE t, size_t n) {
            if (apCompLists[0][t] == nullptr && n > 0)
            {
                apCompLists[0][t] = new UBYTE[n];
                std::memset(apCompLists[0][t], AVAILABLE, n);
            }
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
        overworldDesignStatsLoaded = !asBodyStats.empty();
        return overworldDesignStatsLoaded;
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
static bool combatTimerStarted = false; static bool opforTriggeredNow = false; static int lastShownSec = -1; void usaResetPrebattleScreen() { screenInitialized = false; combatTimerStarted = false; inGameHudAttached = false; opforTriggeredNow = false; lastShownSec = -1; }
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

void usaProduceOpforUnits(bool isScav)
{
    static int waveRound = 0;
    waveRound++;

    struct ScavDef { const char* name; const char* body; const char* prop; const char* weap; };
    static const ScavDef scavDefs[] = {
        { "Scav Technical",  "B2JeepBody",         "BaBaProp", "BaBaMG"     },
        { "Scav Trike",      "B4body-sml-trike01", "BaBaProp", "Rocket-Pod" },
        { "Scav Buggy",      "B3body-sml-buggy01", "BaBaProp", "Flame1Mk1"  },
        { "Scav Battle Bus", "B2JeepBody",         "BaBaProp", "Cannon1Mk1" },
        { "Scav Firetruck",  "B2tractor",          "BaBaProp", "Flame1Mk1"  }
    };

    std::vector<DROID_TEMPLATE*> scavTemplates;
    if (isScav)
    {
        for (const auto& sd : scavDefs)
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

    int fIdx = 0;
    for (STRUCTURE* psStruct : apsStructLists.at(1))
    {
        if (!psStruct || psStruct->died || psStruct->status != SS_BUILT) continue;
        if (!psStruct->isFactory() && psStruct->pStructureType->id.toUtf8() != "A0BaBaFactory") continue;

        if (!isScav)
        {
            if (psStruct->pFunctionality->factory.psSubject != nullptr) continue;
            std::vector<DROID_TEMPLATE*> avail = fillTemplateList(psStruct);
            std::vector<DROID_TEMPLATE*> combat;
            for (DROID_TEMPLATE* t : avail)
            {
                if (t && t->droidType != DROID_CONSTRUCT && t->droidType != DROID_TRANSPORTER && t->droidType != DROID_SUPERTRANSPORTER)
                {
                    combat.push_back(t);
                }
            }
            if (!combat.empty())
            {
                structSetManufacture(psStruct, combat.at((fIdx + waveRound) % combat.size()), ModeImmediate);
            }
        }
        else if (!scavTemplates.empty())
        {
            size_t waveCap = opforTriggeredNow ? std::min<size_t>(220, 120 + static_cast<size_t>(scavWaveNumber) * 20) : 140;
            if (apsDroidLists.at(1).size() >= waveCap) break;
            if (psStruct->pFunctionality && psStruct->pFunctionality->factory.psSubject == nullptr)
            {
                DROID_TEMPLATE* psChosen = scavTemplates[(fIdx + waveRound) % scavTemplates.size()];
                for (UDWORD si = 0; si < numStructureStats; ++si) { if (asStructureStats[si].id == psStruct->pStructureType->id) { asStructureStats[si].upgrade[1].production = 150; break; } }
                structSetManufacture(psStruct, psChosen, ModeImmediate);
            }
        }
        fIdx++;
    }
}
void dispatchOpforOrders(bool stageAtRally)
{
    std::vector<BASE_OBJECT*> p0Targets;
    for (STRUCTURE* psStruct : apsStructLists.at(0))
    {
        if (psStruct && !psStruct->died) p0Targets.push_back(psStruct);
    }
    for (DROID* psD : apsDroidLists.at(0))
    {
        if (psD && !psD->died) p0Targets.push_back(psD);
    }
    if (p0Targets.empty()) return;

    int baseX = p0Targets.front()->pos.x;
    int baseY = p0Targets.front()->pos.y;

    if (stageAtRally)
    {
        int mapMidX = world_coord(mapWidth / 2);
        int mapMidY = world_coord(mapHeight / 2);
        double dx = static_cast<double>(mapMidX - baseX);
        double dy = static_cast<double>(mapMidY - baseY);
        double len = std::hypot(dx, dy);
        if (len < 1.0) { dx = 1.0; dy = 0.0; len = 1.0; }
        int dist = world_coord(18);
        int rallyX = std::max(world_coord(5), std::min(world_coord(mapWidth - 6), baseX + static_cast<int>((dx / len) * dist)));
        int rallyY = std::max(world_coord(5), std::min(world_coord(mapHeight - 6), baseY + static_cast<int>((dy / len) * dist)));

        int idx = 0;
        for (DROID* psEnemy : apsDroidLists.at(1))
        {
            if (psEnemy && !psEnemy->died && psEnemy->droidType != DROID_CONSTRUCT)
            {
                int ox = rallyX + world_coord((idx % 5) - 2);
                int oy = rallyY + world_coord(((idx / 5) % 5) - 2);
                orderDroidLoc(psEnemy, DORDER_MOVE, ox, oy, ModeImmediate);
                idx++;
            }
        }
    }
    else
    {
        int idx = 0;
        for (DROID* psEnemy : apsDroidLists.at(1))
        {
            if (psEnemy && !psEnemy->died && psEnemy->droidType != DROID_CONSTRUCT)
            {
                BASE_OBJECT* target = p0Targets[idx % p0Targets.size()];
                orderDroidObj(psEnemy, DORDER_ATTACK, target, ModeImmediate);
                idx++;
            }
        }
    }
}

    static bool simAttackActive = false;
    static bool simArenaInitialized = false;
    static int simSpawnSeq = 0;
    void spawnSimScavBatch(bool vehicles) { static auto lastBatchTime = std::chrono::steady_clock::now() - std::chrono::seconds(5); auto now = std::chrono::steady_clock::now(); if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastBatchTime).count() < 500 || apsDroidLists.at(1).size() >= 40) return; lastBatchTime = now;
        static int opforSeq = 0;
        struct SimDef { const char* name; const char* body; const char* prop; const char* weap; };
        static const SimDef infDefs[] = {
            { "Scav Raider", "B1BaBaPerson01", "BaBaLegs", "BaBaMG" },
            { "Scav Rocketeer", "B1BaBaPerson01-Ultimate", "BaBaLegs", "BabaPitRocket" },
            { "Scav Flamer", "B1BaBaPerson01", "BaBaLegs", "BabaFlame" }
        };
        static const SimDef vehDefs[] = {
            { "Scav Trike", "B4body-sml-trike01", "BaBaProp", "BaBaMG" },
            { "Scav Buggy", "B3body-sml-buggy01", "BaBaProp", "BaBaMG" },
            { "Scav Rocket Buggy", "B3bodyRKbuggy01", "BaBaProp", "BabaPitRocket" },
            { "Scav Cannon Truck", "ScavTruckBody", "BaBaProp", "BaBaCannon" }
        };
        int count = vehicles ? 6 : 10;
        for (int i = 0; i < count; ++i)
        {
            const SimDef& sd = vehicles ? vehDefs[i % 4] : infDefs[i % 3];
            int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(sd.body));
            int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(sd.prop));
            int wIdx = getCompFromID(COMP_WEAPON, WzString::fromUtf8(sd.weap));
            if (bIdx < 0 || pIdx < 0 || wIdx < 0) continue;
            auto tmpl = std::make_unique<DROID_TEMPLATE>();
            tmpl->name = WzString::fromUtf8(sd.name); tmpl->id = WzString::fromUtf8("SimScav_" + std::to_string(++opforSeq));
            for (int k = 0; k < DROID_MAXCOMP; ++k) tmpl->asParts[k] = 0;
            tmpl->asParts[COMP_BODY] = bIdx; tmpl->asParts[COMP_PROPULSION] = pIdx;
            tmpl->numWeaps = 1; *(tmpl->asWeaps) = wIdx;
            tmpl->droidType = vehicles ? DROID_WEAPON : DROID_PERSON;
            DROID_TEMPLATE* pt = addTemplate(1, std::move(tmpl));
            if (!pt) continue;
            int anchorX = mapWidth / 2;
            int anchorY = mapHeight / 2;
            int sx = std::max(6, std::min(mapWidth - 7, anchorX - 4 + (i % 5) * 2));
            int sy = std::max(6, std::min(mapHeight - 7, anchorY - 2 + (i / 5) * 2));
            DROID* nd = reallyBuildDroid(pt, Position(world_coord(sx) + TILE_UNITS / 2, world_coord(sy) + TILE_UNITS / 2, 0), 1, false);
            if (nd) { addDroid(nd, apsDroidLists); orderDroid(nd, DORDER_HOLD, ModeImmediate); }
        }
    }
static bool usaDeferredExitRequested = false;
void updateUsaInGameHud()
{
	if (usaDeferredExitRequested) { usaDeferredExitRequested = false; extern void usaExportSessionResults(bool playerWon); bool won = getUsaCampaignState().activeSessionIsBaseMode ? true : false; usaExportSessionResults(won); bUsaSessionActive = false; bUsaPrebattle = true; screenInitialized = false; changeTitleMode(TITLE); return; }
        if (bUsaSimulatorMode && psWScreen != nullptr) { if (gameTime < 50 && simArenaInitialized) { simArenaInitialized = false; inGameHudAttached = false; simAttackActive = false; } bUsaSessionActive = true; }
    if (!bUsaSessionActive || psWScreen == nullptr)
    {
        return;
    }

    UsaCampaignState& campState = getUsaCampaignState(); if (getPlayerColour(0) != campState.playerColorIndex) { setPlayerColour(0, campState.playerColorIndex); }
    static bool dropshipUnloaded = false, dropshipDeparted = false; static int landedTicks = 0; static UDWORD lastShipTick = 0;
    if (!combatTimerStarted) { dropshipUnloaded = false; dropshipDeparted = false; landedTicks = 0; }
    static int dropEdgeX = 5, dropEdgeY = 5;
    bool isMbFirstDrop = (campState.activeTargetIndex >= 0 && campState.states[campState.activeTargetIndex].code == "MB" && campState.states[campState.activeTargetIndex].savedEntities.empty()); if (((!campState.activeSessionIsBaseMode && !campState.activeSessionIsDefense) || isMbFirstDrop) && !dropshipDeparted)
    {
        DROID* ship = nullptr; for (DROID* d : apsDroidLists.at(0)) { if (d && !d->died && (d->droidType == DROID_TRANSPORTER || d->droidType == DROID_SUPERTRANSPORTER || std::string(d->aName) == "Invasion Dropship")) { ship = d; break; } }
        bool stepShip = (gameTime - lastShipTick >= 25); if (stepShip) lastShipTick = gameTime;
        if (ship != nullptr && stepShip)
        {
            ship->sMove.Status = MOVEINACTIVE; ship->rot.pitch = 0;
            if (!dropshipUnloaded)
            {
                int targetWx = world_coord(usaBeachheadLzX) + TILE_UNITS / 2, targetWy = world_coord(usaBeachheadLzY) + TILE_UNITS / 2;
                double dx = targetWx - ship->pos.x, dy = targetWy - ship->pos.y, dist = std::hypot(dx, dy);
                int groundZ = map_Height(ship->pos.x, ship->pos.y);
                if (dist > 48.0) { ship->pos.x += static_cast<int>((dx / dist) * 16.0); ship->pos.y += static_cast<int>((dy / dist) * 16.0); ship->rot.direction = static_cast<uint16_t>(std::atan2(dx, dy) * 32768.0 / 3.14159265); int desiredZ = groundZ + std::max(24, static_cast<int>(dist * 0.25)); ship->pos.z = (ship->pos.z > desiredZ) ? std::max(desiredZ, ship->pos.z - 14) : desiredZ; }
                else { ship->pos.x = targetWx; ship->pos.y = targetWy; ship->pos.z = std::max(groundZ + 8, ship->pos.z - 16); if (ship->pos.z <= groundZ + 14) landedTicks++; }
                if (landedTicks >= 12)
                {
                    dropshipUnloaded = true; int cap = 10;
                    if (false && !campState.general.bodyId.empty() && cap > 0) { cap--; int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(campState.general.bodyId)), pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(campState.general.propId)), w1 = getCompFromID(COMP_WEAPON, WzString::fromUtf8(campState.general.weapon1Id)), w2 = getCompFromID(COMP_WEAPON, WzString::fromUtf8(campState.general.weapon2Id)), br = getCompFromID(COMP_BRAIN, WzString::fromUtf8("CommandBrain01")); if (bIdx >= 0 && pIdx >= 0) { auto gt = std::make_unique<DROID_TEMPLATE>(); gt->name = WzString::fromUtf8("Command Avatar"); gt->id = WzString::fromUtf8("Command Avatar"); for (int k = 0; k < DROID_MAXCOMP; ++k) gt->asParts[k] = 0; gt->asParts[COMP_BODY] = bIdx; gt->asParts[COMP_PROPULSION] = pIdx; if (br >= 0) gt->asParts[COMP_BRAIN] = br; if (w1 >= 0) { gt->numWeaps = (w2 >= 0) ? 2 : 1; *(gt->asWeaps) = w1; if (w2 >= 0) *(gt->asWeaps + 1) = w2; } gt->droidType = DROID_COMMAND; DROID_TEMPLATE* gpt = addTemplate(0, std::move(gt)); if (gpt) { DROID* gd = reallyBuildDroid(gpt, Position(targetWx, targetWy, 0), 0, false); if (gd) addDroid(gd, apsDroidLists); } } }
                    std::vector<DesignedBlueprint> fullManifest; if (isMbFirstDrop) { fullManifest = { { "Combat Engineer", "Body1REC", "wheeled01", "Spade1Mk1", 0, 4 }, { "Viper MG Wheels", "Body1REC", "wheeled01", "MG1Mk1", 0, 4 } }; } else { fullManifest = { { "Combat Engineer", "Body1REC", "wheeled01", "Spade1Mk1", 0, 2 } }; const auto& srcList = campState.invasionLoadout.empty() ? campState.squad : campState.invasionLoadout; for (const auto& item : srcList) fullManifest.push_back(item); }
                    for (const auto& bp : fullManifest) { for (int c = 0; c < bp.count && cap > 0; ++c) { int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8(bp.bodyId)), pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(bp.propId)), wIdx = getCompFromID(COMP_WEAPON, WzString::fromUtf8(bp.weaponId)); if (bIdx >= 0 && pIdx >= 0) { auto tmpl = std::make_unique<DROID_TEMPLATE>(); tmpl->name = WzString::fromUtf8(bp.name); tmpl->id = WzString::fromUtf8(bp.name); for (int k = 0; k < DROID_MAXCOMP; ++k) tmpl->asParts[k] = 0; tmpl->asParts[COMP_BODY] = bIdx; tmpl->asParts[COMP_PROPULSION] = pIdx; int cIdx = (wIdx < 0) ? getCompFromID(COMP_CONSTRUCT, WzString::fromUtf8(bp.weaponId)) : -1; if (wIdx >= 0) { tmpl->numWeaps = 1; *(tmpl->asWeaps) = wIdx; tmpl->droidType = droidTemplateType(tmpl.get()); } else if (cIdx >= 0) { tmpl->asParts[COMP_CONSTRUCT] = cIdx; tmpl->droidType = DROID_CONSTRUCT; } else { tmpl->droidType = droidTemplateType(tmpl.get()); } DROID_TEMPLATE* pt = addTemplate(0, std::move(tmpl)); if (pt) { int sTx = usaBeachheadLzX, sTy = usaBeachheadLzY; bool foundTile = false; for (int rad = 1; rad <= 12 && !foundTile; ++rad) { for (int ox = -rad; ox <= rad && !foundTile; ++ox) { for (int oy = -rad; oy <= rad && !foundTile; ++oy) { int cx = std::max(5, std::min(mapWidth - 6, usaBeachheadLzX + ox)), cy = std::max(5, std::min(mapHeight - 6, usaBeachheadLzY + oy)); if (!fpathBlockingTile(cx, cy, PROPULSION_TYPE_WHEELED) && !TileHasStructure(mapTile(cx, cy))) { bool used = false; for (DROID* ed : apsDroidLists.at(0)) { if (ed && !ed->died && map_coord(ed->pos.x) == cx && map_coord(ed->pos.y) == cy) { used = true; break; } } if (!used) { sTx = cx; sTy = cy; foundTile = true; } } } } } DROID* nd = reallyBuildDroid(pt, Position(world_coord(sTx) + TILE_UNITS / 2, world_coord(sTy) + TILE_UNITS / 2, 0), 0, false); if (nd) { if (cIdx >= 0) nd->droidType = DROID_CONSTRUCT; addDroid(nd, apsDroidLists); } } } cap--; } }
                    dropEdgeX = (usaBeachheadLzX < mapWidth / 2) ? 3 : (mapWidth - 4); dropEdgeY = (usaBeachheadLzY < mapHeight / 2) ? 3 : (mapHeight - 4); intRefreshScreen();
                }
            }
            else
            {
                int goalWx = world_coord(dropEdgeX) + TILE_UNITS / 2, goalWy = world_coord(dropEdgeY) + TILE_UNITS / 2;
                double dx = goalWx - ship->pos.x, dy = goalWy - ship->pos.y, dist = std::hypot(dx, dy);
                if (dist > 64.0) { ship->pos.x += static_cast<int>((dx / dist) * 18.0); ship->pos.y += static_cast<int>((dy / dist) * 18.0); ship->rot.direction = static_cast<uint16_t>(std::atan2(dx, dy) * 32768.0 / 3.14159265); int flyZ = map_Height(ship->pos.x, ship->pos.y) + 380; ship->pos.z = (ship->pos.z < flyZ) ? std::min(flyZ, ship->pos.z + 18) : flyZ; }
                else { vanishDroid(ship); dropshipDeparted = true; }
            }
        }
    }
    if (false && bUsaGeneralDesignMode)
    {
        static bool designOpened = false;
        if (!designOpened && psWScreen != nullptr)
        {
            designOpened = true;
            bMultiPlayer = true;
    intAddDesign(true);
    intProcessDesign(IDDES_TEMPLSTART);
    widgReveal(psWScreen, IDDES_STOREBUTTON); widgSetButtonState(psWScreen, IDDES_STOREBUTTON, 0);
    widgReveal(psWScreen, IDDES_FORM);
        }
        return;
    }

    if (!godMode)
    {
        godMode = true;
        revealAll(0);
        setRevealStatus(true);
        radarPermitted = true;
        preProcessVisibility();
    }

    if (isBaseBuildMode)
    {
        const int btnW = 320;
        const int btnH = 28;
        const int btnX = (pie_GetVideoBufferWidth() - btnW) / 2;
        const int btnY = 10;

        if (!inGameHudAttached || widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT) == nullptr)
        {
            makeStyledButton(
                0,
                ID_USA_INGAME_SAVEEXIT,
                btnX,
                btnY,
                btnW,
                btnH,
                "[ SAVE BASE & EXIT TO MAP (F10) ]",
                false
            );

            WIDGET* btn = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT);
            if (btn != nullptr)
            {
                static_cast<W_BUTTON*>(btn)->addOnClickHandler([](W_BUTTON&) {
                    saveUsaBaseSnapshotAndExit();
                });
            }
            if (WIDGET* b4 = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT + 4)) static_cast<W_BUTTON*>(b4)->addOnClickHandler([](W_BUTTON&) { PHYSFS_delete("tests/usa_sim.flag"); bUsaSimulatorMode = false; overworldDesignStatsLoaded = false; simArenaInitialized = false; inGameHudAttached = false; simAttackActive = false; extern bool bUsaEndSimRequest; extern bool bUsaReturnToEditorAfterSim; bUsaEndSimRequest = true; bUsaReturnToEditorAfterSim = true; }); inGameHudAttached = true;
        }

        if (keyPressed(KEY_F10))
        {
            saveUsaBaseSnapshotAndExit();
        }
        return;
    }

    if (bUsaSimulatorMode || PHYSFS_exists("tests/usa_sim.flag"))
    {
        if (gameTime < 8) simArenaInitialized = false; if (!simArenaInitialized && gameTime >= 10) { usaApplyNativeBattleSetup(); simArenaInitialized = true;
            opforTriggeredNow = false;
        }

        if (!inGameHudAttached || widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT) == nullptr)
        {
int bw = 176, bh = 26, gap = 6;
int px = 10, py = std::max(120, pie_GetVideoBufferHeight() - 350), pw = bw + 16, ph = (bh + gap) * 5 + 24;
W_FORMINIT sFormInit;
sFormInit.formID = 0;
sFormInit.id = ID_USA_INGAME_SAVEEXIT + 10;
sFormInit.style = WFORM_PLAIN;
sFormInit.x = static_cast<short>(px);
sFormInit.y = static_cast<short>(py);
sFormInit.width = static_cast<uint16_t>(pw);
sFormInit.height = static_cast<uint16_t>(ph);
sFormInit.pDisplay = [](WIDGET* psWidget, UDWORD xOffset, UDWORD yOffset) {
int x0 = psWidget->x() + xOffset, y0 = psWidget->y() + yOffset, x1 = x0 + psWidget->width(), y1 = y0 + psWidget->height();
pie_UniTransBoxFill(x0, y0, x1, y1, pal_RGBA(12, 20, 32, 232));
iV_Box(x0, y0, x1, y1, pal_RGBA(75, 165, 235, 255));
iV_Box(x0 + 2, y0 + 2, x1 - 2, y1 - 2, pal_RGBA(35, 80, 125, 220));
iV_SetTextColour(pal_RGBA(155, 225, 255, 255));
iV_DrawText("SIMULATOR CONTROLS", x0 + 18, y0 + 15, font_regular);
};
widgAddForm(psWScreen, &sFormInit);
int sx = px + 8, sy0 = py + 22;
makeStyledButton(0, ID_USA_INGAME_SAVEEXIT, sx, sy0, bw, bh, "[ + SCAV INFANTRY ]", false);
makeStyledButton(0, ID_USA_INGAME_SAVEEXIT + 1, sx, sy0 + (bh + gap), bw, bh, "[ + SCAV VEHICLES ]", false);
makeStyledButton(0, ID_USA_INGAME_SAVEEXIT + 2, sx, sy0 + (bh + gap) * 2, bw, bh, "[ LAUNCH ATTACK ]", false);
makeStyledButton(0, ID_USA_INGAME_SAVEEXIT + 3, sx, sy0 + (bh + gap) * 3, bw, bh, "[ STOP & KILL SCAVS ]", false);
makeStyledButton(0, ID_USA_INGAME_SAVEEXIT + 4, sx, sy0 + (bh + gap) * 4, bw, bh, "[ END SIMULATION ]", false);
            if (WIDGET* b0 = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT))
                static_cast<W_BUTTON*>(b0)->addOnClickHandler([](W_BUTTON&) { spawnSimScavBatch(false); });
            if (WIDGET* b1 = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT + 1))
                static_cast<W_BUTTON*>(b1)->addOnClickHandler([](W_BUTTON&) { spawnSimScavBatch(true); });
            if (WIDGET* b2 = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT + 2))
                static_cast<W_BUTTON*>(b2)->addOnClickHandler([](W_BUTTON&) {
                    simAttackActive = true;
                    for (DROID* d : apsDroidLists.at(1))
                        if (d && !d->died && !apsDroidLists.at(0).empty())
                            orderDroidObj(d, DORDER_ATTACK, apsDroidLists.at(0).front(), ModeImmediate);
                });
            if (WIDGET* b3 = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT + 3))
                static_cast<W_BUTTON*>(b3)->addOnClickHandler([](W_BUTTON&) {
                    simAttackActive = false;
                    std::vector<DROID*> killList;
                    for (DROID* d : apsDroidLists.at(1)) if (d && !d->died) killList.push_back(d);
                    for (DROID* d : killList) destroyDroid(d, graphicsTime);
                });
            if (WIDGET* b4 = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT + 4)) static_cast<W_BUTTON*>(b4)->addOnClickHandler([](W_BUTTON&) { PHYSFS_delete("tests/usa_sim.flag"); bUsaSimulatorMode = false; overworldDesignStatsLoaded = false; simArenaInitialized = false; inGameHudAttached = false; simAttackActive = false; extern bool bUsaEndSimRequest; extern bool bUsaReturnToEditorAfterSim; bUsaEndSimRequest = true; bUsaReturnToEditorAfterSim = true; }); inGameHudAttached = true;
        }
        if (simAttackActive && !apsDroidLists.at(0).empty())
        {
            DROID* target = apsDroidLists.at(0).front();
            for (DROID* d : apsDroidLists.at(1))
                if (d && !d->died && d->order.type != DORDER_ATTACK)
                    orderDroidObj(d, DORDER_ATTACK, target, ModeImmediate);
        }
        return;
    }
    // Combat Mode: Live 4:00 OpFor Awareness Countdown + [ ATTACK NOW ] Test Button
    if (!combatTimerStarted)
    {
        combatStartTime = std::chrono::steady_clock::now();
        usaApplyNativeBattleSetup();
        combatTimerStarted = true;
        opforTriggeredNow = false;
        lastShownSec = -1;
        PHYSFS_delete("challenges/usa_opfor_trigger.flag");
    }

    static bool cmdDropRequested = false, cmdDropUnloaded = false, cmdDropDeparted = false; static int cmdLandTicks = 0; static UDWORD lastCmdShipTick = 0;
    if (!combatTimerStarted) { cmdDropRequested = false; cmdDropUnloaded = false; cmdDropDeparted = false; cmdLandTicks = 0; }
    bool hasCmdAvatar = (PHYSFS_exists("campaign/command_avatar.json") || usaFindSuperHeavyByName("Command Avatar") != nullptr || !getUsaCampaignState().general.bodyId.empty());
    if (campState.activeSessionIsBaseMode)
    {
        const int bStatusW = 390;
        const int bStartX = std::max(10, (pie_GetVideoBufferWidth() - bStatusW) / 2);
        if (!inGameHudAttached || widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT) == nullptr)
        {
            makeStyledButton(0, ID_USA_INGAME_SAVEEXIT, bStartX, 10, bStatusW, 28, "BASE COMMAND // PRESS ESC TO SAVE & LEAVE", true);
            inGameHudAttached = true;
        }
        return;
    }

    const int timerW = 360;
    const int atkW = 165;
    const int forfeitW = 165;
    const int cmdW = hasCmdAvatar ? 225 : 0;
    const int gap = 10;
    const int totalW = timerW + gap + atkW + gap + forfeitW + (hasCmdAvatar ? (gap + cmdW) : 0);
    const int startX = std::max(10, (pie_GetVideoBufferWidth() - totalW) / 2);
    const int btnY = 10;
    const int btnH = 28;

    if (!inGameHudAttached || widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT) == nullptr)
    {
        makeStyledButton(0, ID_USA_INGAME_SAVEEXIT, startX, btnY, timerW, btnH, "STAGING HORDE IN 10:00", true);
        makeStyledButton(0, ID_USA_INGAME_SAVEEXIT + 1, startX + timerW + gap, btnY, atkW, btnH, "[ ATTACK NOW (F9) ]", false);
        makeStyledButton(0, ID_USA_INGAME_SAVEEXIT + 3, startX + timerW + atkW + gap * 2, btnY, forfeitW, btnH, "[ SURRENDER & WITHDRAW ]", false);

        WIDGET* atkBtn = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT + 1);
        if (atkBtn != nullptr)
        {
            static_cast<W_BUTTON*>(atkBtn)->addOnClickHandler([](W_BUTTON&) {
                triggerOpforAttackNow();
            });
        }
        if (WIDGET* ffBtn = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT + 3))
        {
            static_cast<W_BUTTON*>(ffBtn)->addOnClickHandler([](W_BUTTON&) {
                extern void usaExportSessionResults(bool playerWon);
                usaExportSessionResults(false);
                bUsaSessionActive = false;
                bUsaPrebattle = true;
                screenInitialized = false;
                changeTitleMode(TITLE);
            });
        }
        if (hasCmdAvatar)
        {
            makeStyledButton(0, ID_USA_INGAME_SAVEEXIT + 2, startX + timerW + atkW + forfeitW + gap * 3, btnY, cmdW, btnH, "[ CALL COMMAND AVATAR DROP ]", false);
            if (WIDGET* cBtn = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT + 2))
            {
                static_cast<W_BUTTON*>(cBtn)->addOnClickHandler([](W_BUTTON& b) {
                    if (cmdDropRequested) return;
                    cmdDropRequested = true;
                    b.setString("COMMAND TRANSPORT INBOUND...");
                    int tIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("TransporterBody"));
                    int pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8("V-Tol"));
                    if (tIdx >= 0 && pIdx >= 0) {
                        auto tt = std::make_unique<DROID_TEMPLATE>();
                        tt->name = WzString::fromUtf8("Command Avatar Transport");
                        tt->id = WzString::fromUtf8("CommandAvatarTrans_" + std::to_string(gameTime));
                        for (int k = 0; k < DROID_MAXCOMP; ++k) tt->asParts[k] = 0;
                        tt->asParts[COMP_BODY] = tIdx; tt->asParts[COMP_PROPULSION] = pIdx;
                        tt->droidType = DROID_TRANSPORTER;
                        int ex = (usaBeachheadLzX < mapWidth / 2) ? 3 : (mapWidth - 4);
                        int ey = (usaBeachheadLzY < mapHeight / 2) ? 3 : (mapHeight - 4);
                        int wx = world_coord(ex) + TILE_UNITS / 2, wy = world_coord(ey) + TILE_UNITS / 2;
                        if (DROID* ts = reallyBuildDroid(tt.get(), Position(wx, wy, map_Height(wx, wy) + 320), 0, false)) {
                            ts->droidType = DROID_TRANSPORTER;
                            addDroid(ts, apsDroidLists);
                        }
                    }
                });
            }
        }
        inGameHudAttached = true;
    }

    {
        DROID* cmdShip = nullptr;
        for (DROID* d : apsDroidLists.at(0)) { if (d && !d->died && std::string(d->aName) == "Command Avatar Transport") { cmdShip = d; break; } }
        if (cmdShip != nullptr && (gameTime - lastCmdShipTick >= 25))
        {
            lastCmdShipTick = gameTime;
            cmdShip->sMove.Status = MOVEINACTIVE; cmdShip->rot.pitch = 0;
            int targetWx = world_coord(usaBeachheadLzX) + TILE_UNITS / 2, targetWy = world_coord(usaBeachheadLzY) + TILE_UNITS / 2;
            int groundZ = map_Height(cmdShip->pos.x, cmdShip->pos.y);
            if (!cmdDropUnloaded)
            {
                double dx = targetWx - cmdShip->pos.x, dy = targetWy - cmdShip->pos.y, dist = std::hypot(dx, dy);
                if (dist > 48.0) { cmdShip->pos.x += int((dx / dist) * 16.0); cmdShip->pos.y += int((dy / dist) * 16.0); cmdShip->rot.direction = uint16_t(std::atan2(dx, dy) * 32768.0 / 3.14159265); int desZ = groundZ + std::max(24, int(dist * 0.25)); cmdShip->pos.z = (cmdShip->pos.z > desZ) ? std::max(desZ, cmdShip->pos.z - 14) : desZ; }
                else { cmdShip->pos.x = targetWx; cmdShip->pos.y = targetWy; cmdShip->pos.z = std::max(groundZ + 8, cmdShip->pos.z - 16); if (cmdShip->pos.z <= groundZ + 14) cmdLandTicks++; }
                if (cmdLandTicks >= 12)
                {
                    cmdDropUnloaded = true;
                    SuperHeavyBlueprint loadedAv;
                    extern bool usaLoadCommandAvatarBlueprint(SuperHeavyBlueprint& outAv);
                    const SuperHeavyBlueprint* avDrop = usaFindSuperHeavyByName("Command Avatar");
                    if (!avDrop && usaLoadCommandAvatarBlueprint(loadedAv)) { avDrop = &loadedAv; }
                    if (avDrop && !avDrop->propId.empty())
                    {
                        int bIdx = getCompFromID(COMP_BODY, WzString::fromUtf8("Body14SUP")), pIdx = getCompFromID(COMP_PROPULSION, WzString::fromUtf8(avDrop->propId)), br = getCompFromID(COMP_BRAIN, WzString::fromUtf8("CommandBrain01"));
                        if (bIdx >= 0 && pIdx >= 0) {
                            auto gt = std::make_unique<DROID_TEMPLATE>(); gt->name = WzString::fromUtf8("Command Avatar"); gt->id = WzString::fromUtf8("Command Avatar");
                            for (int k = 0; k < DROID_MAXCOMP; ++k) gt->asParts[k] = 0; gt->asParts[COMP_BODY] = bIdx; gt->asParts[COMP_PROPULSION] = pIdx; if (br >= 0) gt->asParts[COMP_BRAIN] = br;
                            int wc = 0; for (int t = 0; t < std::min<int>(MAX_WEAPONS, avDrop->numTurrets); ++t) { int wi = getCompFromID(COMP_WEAPON, WzString::fromUtf8(avDrop->turrets[t].weaponId)); if (wi >= 0) { *(gt->asWeaps + wc) = wi; wc++; } }
                            gt->numWeaps = wc; gt->droidType = DROID_COMMAND;
                            if (DROID* gd = reallyBuildDroid(gt.get(), Position(targetWx, targetWy, 0), 0, false)) { gd->body = UDWORD(gd->body * 1.35); gd->originalBody = UDWORD(gd->originalBody * 1.35); addDroid(gd, apsDroidLists); }
                        }
                    }
                    if (WIDGET* cBtn = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT + 2)) static_cast<W_BUTTON*>(cBtn)->setString("COMMAND AVATAR DEPLOYED");
                }
            }
            else if (!cmdDropDeparted)
            {
                int edgeWx = world_coord((usaBeachheadLzX < mapWidth / 2) ? 3 : (mapWidth - 4)) + TILE_UNITS / 2;
                int edgeWy = world_coord((usaBeachheadLzY < mapHeight / 2) ? 3 : (mapHeight - 4)) + TILE_UNITS / 2;
                double dx = edgeWx - cmdShip->pos.x, dy = edgeWy - cmdShip->pos.y, dist = std::hypot(dx, dy);
                if (cmdShip->pos.z < groundZ + 220 && dist > 120.0) { cmdShip->pos.z += 16; }
                else if (dist > 64.0) { cmdShip->pos.x += int((dx / dist) * 18.0); cmdShip->pos.y += int((dy / dist) * 18.0); cmdShip->rot.direction = uint16_t(std::atan2(dx, dy) * 32768.0 / 3.14159265); cmdShip->pos.z = groundZ + 260; }
                else { cmdDropDeparted = true; vanishDroid(cmdShip); }
            }
        }
    }
    if (keyPressed(KEY_F9))
    {
        triggerOpforAttackNow();
    }

    

    

    if (opforTriggeredNow)
    {
        bool isScav = ((getUsaCampaignState().activeTargetIndex >= 0 && isUsaScavFaction(getUsaCampaignState().states[getUsaCampaignState().activeTargetIndex].owner)) || loadBriefingJson().factionName.find("Scav") != std::string::npos);
        {
            static int lastPostProdSec = -1;
            int postSec = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - combatStartTime).count());
            if (postSec != lastPostProdSec && (postSec % 6 == 0))
            {
                lastPostProdSec = postSec;
                addPower(1, 2500);
                usaProduceOpforUnits(isScav);
            }
        }
        if (isScav)
        {
            auto rallyElapsed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - scavRallyStartTime).count();

    if (scavRallyPending)
            {
                dispatchOpforOrders(true);
                if (rallyElapsed >= 35)
                {
                    scavRallyPending = false;
                    scavRallyStartTime = std::chrono::steady_clock::now();
                    dispatchOpforOrders(false);
                    WIDGET* statusBtn = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT);
                    if (statusBtn != nullptr)
                    {
                        static_cast<W_BUTTON*>(statusBtn)->setString("OPFOR AWARE // MASS ASSAULT");
                    }
                }
            }
            else if (rallyElapsed >= 25)
            {
                scavRallyPending = true;
                scavRallyStartTime = std::chrono::steady_clock::now();
                WIDGET* statusBtn = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT);
                if (statusBtn != nullptr)
                {
                    static_cast<W_BUTTON*>(statusBtn)->setString("OPFOR MASSING NEXT WAVE // STAGING");
                }
            }
        }
        else
        {
            static int lastTechWaveSec = -1;
            int curSec = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - combatStartTime).count());
            if (curSec != lastTechWaveSec && (curSec % 8 == 0))
            {
                lastTechWaveSec = curSec;
                dispatchOpforOrders(false);
            }
        }
    }
    if (campState.activeSessionIsBaseMode) { return; } if (!opforTriggeredNow)
    {
        for (DROID* psEnemy : apsDroidLists.at(1))
        {
            if (psEnemy && !psEnemy->died && psEnemy->droidType != DROID_CONSTRUCT && psEnemy->order.type != DORDER_HOLD)
            {
                orderDroid(psEnemy, DORDER_HOLD, ModeImmediate);
            }
        }
    }

    if (campState.activeSessionIsBaseMode) { return; } if (!opforTriggeredNow)
    if (campState.activeSessionIsBaseMode) { return; } if (!opforTriggeredNow)
    {
        for (DROID* psEnemy : apsDroidLists.at(1))
        {
            if (!psEnemy || psEnemy->died || psEnemy->droidType == DROID_CONSTRUCT || psEnemy->isVtol()) continue;
            int ex = map_coord(psEnemy->pos.x), ey = map_coord(psEnemy->pos.y);
            bool nearFac = TileHasStructure(mapTile(ex, ey));
            for (STRUCTURE* fac : apsStructLists.at(1)) { if (fac && !fac->died && (fac->isFactory() || fac->pStructureType->id.toUtf8() == "A0BaBaFactory") && std::hypot(ex - map_coord(fac->pos.x), ey - map_coord(fac->pos.y)) <= 3.5) { nearFac = true; break; } }
            if (nearFac)
            {
                if (TileHasStructure(mapTile(ex, ey))) { for (int off = 2; off <= 5; ++off) if (ey + off < mapHeight - 5 && !TileHasStructure(mapTile(ex, ey + off)) && !fpathBlockingTile(ex, ey + off, (psEnemy->droidType == DROID_PERSON ? PROPULSION_TYPE_LEGGED : PROPULSION_TYPE_WHEELED))) { psEnemy->pos.x = world_coord(ex) + TILE_UNITS / 2; psEnemy->pos.y = world_coord(ey + off) + TILE_UNITS / 2; psEnemy->pos.z = map_Height(psEnemy->pos.x, psEnemy->pos.y); ey += off; break; } }
                if (psEnemy->order.type != DORDER_MOVE) { int rx = std::max(6, std::min(mapWidth - 7, ex + (static_cast<int>(psEnemy->id % 9) - 4))); int ry = std::max(6, std::min(mapHeight - 7, ey + 8)); if (!fpathBlockingTile(rx, ry, (psEnemy->droidType == DROID_PERSON ? PROPULSION_TYPE_LEGGED : PROPULSION_TYPE_WHEELED)) && !TileHasStructure(mapTile(rx, ry))) orderDroidLoc(psEnemy, DORDER_MOVE, world_coord(rx) + TILE_UNITS / 2, world_coord(ry) + TILE_UNITS / 2, ModeImmediate); }
            }
            else if (psEnemy->order.type == DORDER_NONE) { orderDroid(psEnemy, DORDER_HOLD, ModeImmediate); }
        }
    }
    if (campState.activeSessionIsBaseMode) { return; } if (!opforTriggeredNow)
    {
        int rem = 600 - static_cast<int>(gameTime / GAME_TICKS_PER_SEC);
        if (rem <= 0) { triggerOpforAttackNow(); }
        else if (rem != lastShownSec)
        {
            lastShownSec = rem;
            int activeFacs = 0;
            std::vector<int> hudOwners = { 1 };
            int hudScavP = static_cast<int>(scavengerPlayer());
            if (hudScavP >= 0 && hudScavP < static_cast<int>(apsStructLists.size()) && hudScavP != 1) hudOwners.push_back(hudScavP);
            for (int hP : hudOwners)
            for (STRUCTURE* psS : apsStructLists.at(hP))
            {
                if (psS && !psS->died && psS->status == SS_BUILT && (psS->isFactory() || psS->pStructureType->id.toUtf8() == "A0BaBaFactory"))
                {
                    activeFacs++;
                }
            }
            if (rem % 4 == 0)
            {
                bool scavMode = ((getUsaCampaignState().activeTargetIndex >= 0 && isUsaScavFaction(getUsaCampaignState().states[getUsaCampaignState().activeTargetIndex].owner)) || loadBriefingJson().factionName.find("Scav") != std::string::npos);
                addPower(1, 2500);
                usaProduceOpforUnits(scavMode);
            }
            std::string minStr = std::to_string(rem / 60);
            std::string secStr = (rem % 60 < 10 ? "0" : "") + std::to_string(rem % 60);
            std::string hudStr = "STAGING HORDE IN " + minStr + ":" + secStr + " | FACS: " + std::to_string(activeFacs) + " | ENEMIES: " + std::to_string(apsDroidLists.at(1).size());
            WIDGET* timerBtn = widgGetFromID(psWScreen, ID_USA_INGAME_SAVEEXIT);
            if (timerBtn != nullptr)
            {
                static_cast<W_BUTTON*>(timerBtn)->setString(hudStr.c_str());
            }
        }
    }
}


bool usaEnsureOverworldDesignAssets() { return usaEnsureOverworldDesignAssetsInternal(); }


