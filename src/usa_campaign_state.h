#pragma once

#include <cstdint>
#include <string>
#include <vector>

enum class UsaFaction
{
    THE_PROJECT = 0,
    NEW_PARADIGM,
    THE_COLLECTIVE,
    NEXUS_REMNANT,
    SCAV_SYNDICATE,
    SCAV_PACIFIC,
    SCAV_ROCKIES,
    SCAV_DESERT,
    SCAV_BADLANDS,
    SCAV_HEARTLAND,
    SCAV_LAKES,
    SCAV_OHIO,
    SCAV_GULF,
    SCAV_PIEDMONT,
    SCAV_ATLANTIC,
    SCAV_NEW_ENGLAND,
    SCAV_NORTHWOODS
};

struct UsaVec2 { float x = 0.0f; float y = 0.0f; };
struct UsaColor { uint8_t r = 255; uint8_t g = 255; uint8_t b = 255; uint8_t a = 255; };

struct SavedEntity
{
    int owner = 0;
    std::string kind;
    std::string id;
    std::string name;
    int x = 0;
    int y = 0;
    std::string body;
    std::string prop;
    std::string weapon;
};

struct Territory
{
    std::string code;
    std::string name;
    UsaFaction owner = UsaFaction::THE_PROJECT;
    int powerIncome = 100;
    std::string wzMap;
    std::vector<UsaVec2> polygon;
    UsaVec2 labelPos;
    std::vector<std::string> neighbors;
    std::vector<SavedEntity> savedEntities;
};
struct TechUpgrade { std::string id; std::string label; int cost = 0; bool unlocked = false; std::string wzResearchId; };
struct ComponentDef { std::string id; std::string name; int cost = 0; int hpBonus = 0; int firepower = 0; std::string roleHint; };
struct DesignedBlueprint { std::string name; std::string bodyId; std::string propId; std::string weaponId; int unitCost = 0; int count = 0; };

struct GeneralPartOption
{
    std::string id;
    std::string name;
    int statBonus = 10;
};

struct GeneralUpgradeNode
{
    std::string id;
    std::string label;
    int level = 0;
    int maxLevel = 5;
    int baseCost = 200;
};

enum class AvatarWeaponRarity : int { COMMON = 0, UNCOMMON = 1, RARE = 2, EPIC = 3, LEGENDARY = 4 };
enum class AvatarWeaponAffix : int { NONE = 0, HIGH_EXPLOSIVE = 1, INCENDIARY = 2, ELECTRICAL = 3, DOUBLE_SHOT = 4 };

struct AvatarWeaponItem
{
    int uid = 0;
    std::string weaponId;
    std::string displayName;
    int category = 0; // 0=MG, 1=Cannon, 2=Rocket, 3=Missile, 4=Energy/Laser, 5=Flamer/Mortar
    AvatarWeaponRarity rarity = AvatarWeaponRarity::COMMON;
    AvatarWeaponAffix affix = AvatarWeaponAffix::NONE;
    int bonusDamagePct = 0;
    int bonusRofPct = 0;
    int bonusArmorPenPct = 0;
    int bonusRangePct = 0;
    int bonusRotPct = 0;
};

struct UsaGeneralVariant
{
    std::string name;
    std::string bodyId;
    std::string propId;
    std::string weapon1Id;
    std::string weapon2Id;
};

struct UsaGeneralState
{
    std::string name = "Supreme Commander (Dragon HQ)";
    std::string bodyId = "";
    std::string propId = "";
    std::string weapon1Id = "";
    std::string weapon2Id = "";
    std::vector<GeneralPartOption> bodyOptions;
    std::vector<GeneralPartOption> propOptions;
    std::vector<GeneralPartOption> weap1Options;
    std::vector<GeneralPartOption> weap2Options;
    std::vector<GeneralUpgradeNode> upgrades;
    std::vector<UsaGeneralVariant> variants;
    int heroLevel = 1, heroXp = 0, statPoints = 0;
    int ptsHp = 0, ptsArmor = 0, ptsDamage = 0, ptsRange = 0, ptsRof = 0, ptsSpeed = 0;
    int nextItemUid = 1;
    std::vector<AvatarWeaponItem> weaponInventory;
    int equippedSlotUid[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    std::string equippedMainGunId = "";
};

struct UsaCampaignState
{
    std::string playerFactionName = "The Project";
    int playerColorIndex = 0;
    bool campaignConfigured = false;
    bool invadedThisTurn = false;
    int turn = 1;
    int power = 1200;
    int techScrap = 0;
    int lastOpTechScrapGained = 0;
    int lastOpPowerGained = 0;
    bool lastBattleWon = true;
    bool lastBattleWasTacOps = false;
    std::string lastBattleTitle;
    std::string lastBattleSubtitle;
    int selectedIndex = 2; // CA
    int activeTargetIndex = -1;
    bool activeSessionIsBaseMode = false;
    bool activeSessionIsDefense = false;

    std::vector<Territory> states;
    std::vector<TechUpgrade> techs;
    std::vector<ComponentDef> bodies;
    std::vector<ComponentDef> props;
    std::vector<ComponentDef> weapons;
    std::vector<DesignedBlueprint> squad;
    std::vector<DesignedBlueprint> invasionLoadout;

    UsaGeneralState general;

    void initDefault();
    bool saveToPhysfs() const;
    bool loadFromPhysfs();
};

UsaCampaignState& getUsaCampaignState();
UsaColor getUsaFactionColor(UsaFaction f, bool isSelected = false);
std::string getUsaFactionName(UsaFaction f);
bool isUsaScavFaction(UsaFaction f);
bool usaPointInPolygon(const UsaVec2& p, const std::vector<UsaVec2>& poly);
int usaGetHeroXpForNextLevel(int level);
void usaAwardHeroKillXp(int victimMaxHp, bool isStructure);
bool usaIsHeroSalvoActive(uint32_t nowMs);
float usaGetHeroSalvoRemainingSec(uint32_t nowMs);
float usaGetHeroSalvoCooldownSec(uint32_t nowMs);
void usaActivateHeroSalvo(uint32_t nowMs);
float usaGetHeroRepairCooldownSec(uint32_t nowMs);
void usaTriggerHeroRepairCooldown(uint32_t nowMs);
extern bool bUsaTacOpsMode; extern bool gUsaShowTacOpsCompletionScreen;
extern int usaTacOpsTier;
void usaGrantTacOpsCompletionDrop(int tier);
void usaClearTacOpsSessionDrops();
const std::vector<AvatarWeaponItem>& usaGetTacOpsSessionDrops();
const AvatarWeaponItem* usaGetEquippedAvatarSlotItem(int slotIdx);
int usaGetAvatarTurretCapacity();
AvatarWeaponItem usaRollTacOpsWeaponDrop(int victimMaxHp, bool isStructure);
void usaTryDropTacOpsLoot(int victimMaxHp, bool isStructure);
std::string usaGetLastLootToast(uint32_t nowMs);
const char* usaGetRarityName(AvatarWeaponRarity r);
const char* usaGetAffixName(AvatarWeaponAffix a);
int usaGetHeroXpForNextLevel(int level);
void usaAwardHeroKillXp(int victimMaxHp, bool isStructure);
bool usaIsHeroSalvoActive(uint32_t nowMs);
float usaGetHeroSalvoRemainingSec(uint32_t nowMs);
float usaGetHeroSalvoCooldownSec(uint32_t nowMs);
void usaActivateHeroSalvo(uint32_t nowMs);
float usaGetHeroRepairCooldownSec(uint32_t nowMs);
void usaTriggerHeroRepairCooldown(uint32_t nowMs);
