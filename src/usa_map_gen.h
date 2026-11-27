#pragma once
#include <string>
#include <vector>

enum class MapBiomeType { ARIZONA_DESERT = 0, URBAN_METRO = 1, ROCKIES_HIGHLANDS = 2 };
enum class FactionGenType { SCAVGEN = 0, TECHGEN = 1 };

void usaOpenMapGen();
void usaCloseMapGen();
bool usaIsMapGenOpen();
void usaUpdateAndDrawMapGen();
bool usaHandleMapGenClick(int mx, int my, bool rightClick = false);
bool usaApplyTerritoryMapToLiveWorld(const std::string& territoryCode, int& outLzX, int& outLzY, std::vector<std::pair<int, int>>& outEnemyBases, FactionGenType& outGenType);