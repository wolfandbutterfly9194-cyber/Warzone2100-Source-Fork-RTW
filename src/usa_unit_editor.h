#pragma once
#include <string>
#include <vector>
#include <cstdint>
struct SuperHeavyTurretSlot { std::string weaponId; float scale = 1.0f, snapX = 0.0f, snapY = 10.0f, snapZ = 0.0f, pitch = 0.0f, roll = 0.0f; int presetIndex = 0, nodeIndex = 0; };
struct ExtraHullSlot { std::string bodyId; float scaleX = 1.0f, scaleY = 1.0f, scaleZ = 1.0f, offX = 0.0f, offY = 0.0f, offZ = 0.0f, yaw = 0.0f; };
struct ExtraPropSlot { std::string propId; float scaleX = 1.0f, scaleY = 1.0f, scaleZ = 1.0f, offX = 0.0f, offY = 0.0f, offZ = 0.0f; };
struct SuperHeavyBlueprint {
    std::string name = "New Unit Class", bodyId = "", propId = "";
    int hullVariant = 0; // 0=Standard (1T), 1=Double-Wide (2T), 2=T-Frame (3T), 3=Siege Platform (4T)
    bool scaleUnlocked = false;
    float bodyScaleX = 1.0f, bodyScaleY = 1.0f, bodyScaleZ = 1.0f, bodyOffsetY = 0.0f, bodyOffsetZ = 0.0f;
    bool matchChassisScale = true;
    float propScaleX = 1.0f, propScaleY = 1.0f, propScaleZ = 1.0f, propOffsetY = 0.0f, propOffsetZ = 0.0f;
    int numTurrets = 0;
    SuperHeavyTurretSlot turrets[12];
    int numExtraHulls = 0;
    ExtraHullSlot extraHulls[4];
    int numExtraProps = 0;
    ExtraPropSlot extraProps[4];
};
void usaOpenUnitEditor(); void usaOpenCommandUnitEditor(); void usaOpenCommandLootEditor(); std::string usaCycleCommandAvatar(int delta, int* outIdx = nullptr, int* outTotal = nullptr); void usaCloseUnitEditor(); bool usaIsUnitEditorOpen();
void usaUpdateAndDrawUnitEditor(); bool usaHandleUnitEditorClick(int mx, int my, bool rightClick = false);
const std::vector<SuperHeavyBlueprint>& usaGetSuperHeavyBlueprints();
const SuperHeavyBlueprint* usaFindSuperHeavyByName(const std::string& name);
void usaSaveSuperHeavyBlueprints(); void usaLoadSuperHeavyBlueprints(); void usaRegisterSuperHeavyTemplatesForPlayer(int player);
extern bool bUsaSimulatorMode; extern std::string usaSimulatorClassName; void usaLaunchSimulatorArena();
bool usaLoadCommandAvatarBlueprint(SuperHeavyBlueprint& outAv);
