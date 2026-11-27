#include <physfs.h>
#include "usa_map_gen.h"
#include "usa_campaign_state.h"
#include "lib/framework/frame.h"
#include "lib/framework/input.h"
#include "lib/ivis_opengl/pieblitfunc.h"
#include "lib/ivis_opengl/piestate.h"
#include "lib/ivis_opengl/textdraw.h"
#include "map.h"
#include "radar.h"
#include "visibility.h"
#include "terrain.h"
#include "objmem.h"
#include "structure.h"
#include "droid.h"
#include "feature.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <queue>
#include <random>
#include <sstream>
#include <string>
#include <array>
#include <vector>

namespace
{
    struct MapAnchor { int kind = 0; int x = 32; int y = 32; int padRadius = 10; std::string label; };
    struct MapGenProject
    {
        std::string territoryCode = "OR", territoryName = "Oregon";
        int width = 128, height = 128, archetype = 0;
        uint32_t seed = 202611;
        MapBiomeType biome = MapBiomeType::ROCKIES_HIGHLANDS;
        FactionGenType factionGen = FactionGenType::SCAVGEN;
        std::vector<uint8_t> heights, surface;
        std::vector<MapAnchor> anchors;
    };    bool mapGenOpen = false, view3DMode = true;
    int selectedTerritoryIdx = 2, sizePreset = 1, lastRmbX = -1, lastRmbY = -1;
    bool optRivers = true, optLakes = false, optIslands = false, optMountains = true, optPlains = true, optHills = true;
    float camYaw = 0.68f, camPitch = 0.76f, camZoom = 1.0f;
    MapGenProject activeMap;
    std::string mapStatus = "SELECT OPTIONS & CLICK [ GENERATE MAP & SAVE ]";
    struct MgBtn { int id, x, y, w, h; };
    std::vector<MgBtn> mgBtns;

    MapBiomeType inferBiomeForState(const std::string& code)
    {
        if (code == "AZ" || code == "NM" || code == "NV" || code == "UT" || code == "TX" || code == "OK" || code == "CA") return MapBiomeType::ARIZONA_DESERT;
        if (code == "NY" || code == "NJ" || code == "PA" || code == "MA" || code == "CT" || code == "RI" || code == "MD" || code == "DE" || code == "IL" || code == "OH" || code == "MI" || code == "FL" || code == "GA" || code == "LA" || code == "VA" || code == "NC") return MapBiomeType::URBAN_METRO;
        return MapBiomeType::ROCKIES_HIGHLANDS;
    }
    float hash2D(int x, int y, uint32_t seed)
    {
        uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + seed * 1442695041u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return float((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
    }
    float smoothNoise(float x, float y, uint32_t seed)
    {
        int ix = int(std::floor(x)), iy = int(std::floor(y));
        float fx = x - ix, fy = y - iy;
        float u = fx * fx * (3.0f - 2.0f * fx), v = fy * fy * (3.0f - 2.0f * fy);
        float a = hash2D(ix, iy, seed), b = hash2D(ix + 1, iy, seed), c = hash2D(ix, iy + 1, seed), d = hash2D(ix + 1, iy + 1, seed);
        return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
    }
    float fbm(float x, float y, uint32_t seed)
    {
        float val = 0.0f, amp = 0.5f, freq = 1.0f;
        for (int o = 0; o < 4; ++o) { val += smoothNoise(x * freq, y * freq, seed + o * 101) * amp; freq *= 2.02f; amp *= 0.5f; }
        return val;
    }    void gradePad(MapGenProject& m, int cx, int cy, int rad, uint8_t targetH, bool paintPad)
    {
        for (int dy = -rad - 5; dy <= rad + 5; ++dy)
            for (int dx = -rad - 5; dx <= rad + 5; ++dx) {
                int tx = cx + dx, ty = cy + dy;
                if (tx < 2 || tx >= m.width - 2 || ty < 2 || ty >= m.height - 2) continue;
                float d = std::hypot(float(dx), float(dy));
                int idx = ty * m.width + tx;
                if (d <= float(rad)) { m.heights[idx] = targetH; if (paintPad) m.surface[idx] = 1; }
                else if (d <= float(rad + 5)) { float t = (d - float(rad)) / 5.0f; m.heights[idx] = uint8_t(targetH * (1.0f - t) + m.heights[idx] * t); }
            }
    }
    void stage1PlaceAnchors(MapGenProject& m)
    {
        m.anchors.clear();
        std::mt19937 rng(m.seed);
        m.archetype = int(rng() % 24);
        int W = m.width, H = m.height, margin = std::max(14, W / 8);
        float ang = float(rng() % 628) * 0.01f, rad = float(std::min(W, H)) * 0.33f;
        int citX = std::max(margin + 6, std::min(W - margin - 6, int(W * 0.5f + std::cos(ang) * rad)));
        int citY = std::max(margin + 6, std::min(H - margin - 6, int(H * 0.5f + std::sin(ang) * rad)));
        int lzX = (citX > W / 2) ? margin : (W - margin), lzY = (citY > H / 2) ? margin : (H - margin);
        int lzRad = std::max(11, W / 10), citRad = std::max(17, W / 6), opRad = std::max(10, W / 11);
        m.anchors.push_back({ 0, lzX, lzY, lzRad, "BEACHHEAD LZ" });
        m.anchors.push_back({ 1, citX, citY, citRad, (m.factionGen == FactionGenType::SCAVGEN) ? "SCAV CITADEL" : "TECH CITADEL" });
        int desiredOutposts = (W <= 96) ? 2 : ((W >= 160) ? 4 : 3);
        for (int i = 0; i < desiredOutposts; ++i) {
            int ox = W / 2, oy = H / 2;
            for (int t = 0; t < 60; ++t) {
                ox = margin + int(rng() % std::max(1, W - margin * 2)); oy = margin + int(rng() % std::max(1, H - margin * 2));
                bool cl = false; for (const auto& ex : m.anchors) if (std::hypot(float(ex.x - ox), float(ex.y - oy)) < float(W) * 0.22f) { cl = true; break; }
                if (!cl) break;
            }
            m.anchors.push_back({ 2, ox, oy, opRad, (m.factionGen == FactionGenType::SCAVGEN) ? "OUTPOST" : "BASTION" });
        }
        int targetOil = (W <= 96) ? 10 : ((W >= 160) ? 18 : 14), placedOil = 0, tries = 0;
        float minSep = float(W) * 0.14f;
        while (placedOil < targetOil && tries++ < 500) {
            int rx = margin + int(rng() % std::max(1, W - margin * 2)), ry = margin + int(rng() % std::max(1, H - margin * 2));
            bool tooClose = false;
            for (const auto& ex : m.anchors) if (std::hypot(float(ex.x - rx), float(ex.y - ry)) < (ex.kind <= 2 ? minSep : (minSep * 0.78f))) { tooClose = true; break; }
            if (!tooClose) { m.anchors.push_back({ 3, rx, ry, 4, "OIL" }); placedOil++; }
        }
    }    void routeSmartPassRoad(MapGenProject& m, int x0, int y0, int x1, int y1, int halfW)
    {
        int W = m.width, H = m.height, N = W * H;
        if (x0 < 2 || x0 >= W - 2 || y0 < 2 || y0 >= H - 2 || x1 < 2 || x1 >= W - 2 || y1 < 2 || y1 >= H - 2) return;
        std::vector<float> dist(N, 1e9f); std::vector<int> prev(N, -1);
        using Node = std::pair<float, int>;
        std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;
        int start = y0 * W + x0, goal = y1 * W + x1;
        dist[start] = 0.0f; pq.push({ 0.0f, start });
        const std::array<int, 8> dxs = { 1,-1,0,0, 1,1,-1,-1 }, dys = { 0,0,1,-1, 1,-1,1,-1 };
        while (!pq.empty()) {
            auto top = pq.top(); pq.pop(); float d = top.first; int u = top.second;
            if (u == goal) break; if (d > dist[u]) continue;
            int ux = u % W, uy = u / W;
            for (int k = 0; k < 8; ++k) {
                int nx = ux + dxs[k], ny = uy + dys[k];
                if (nx < 3 || nx >= W - 3 || ny < 3 || ny >= H - 3) continue;
                int v = ny * W + nx;
                float slope = std::abs(float(m.heights[v]) - float(m.heights[u]));
                float nd = d + ((k < 4 ? 1.0f : 1.414f) + slope * 0.45f + (m.surface[v] == 3 ? 22.0f : 0.0f)) * (m.surface[v] == 1 ? 0.55f : 1.0f);
                if (nd < dist[v]) { dist[v] = nd; prev[v] = u; pq.push({ nd, v }); }
            }
        }
        std::vector<int> path;
        for (int cur = goal; cur != -1; cur = prev[cur]) { path.push_back(cur); if (cur == start) break; }
        for (int idxC : path) {
            int cx = idxC % W, cy = idxC / W; uint8_t rh = std::max<uint8_t>(64, m.heights[idxC]);
            for (int dy = -halfW - 2; dy <= halfW + 2; ++dy)
                for (int dx = -halfW - 2; dx <= halfW + 2; ++dx) {
                    int tx = cx + dx, ty = cy + dy;
                    if (tx < 3 || tx >= W - 3 || ty < 3 || ty >= H - 3) continue;
                    float r = std::hypot(float(dx), float(dy)); int idx = ty * W + tx;
                    if (r <= float(halfW)) { m.surface[idx] = 1; m.heights[idx] = rh; }
                    else if (r <= float(halfW + 2) && m.surface[idx] != 3) { float bl = (r - float(halfW)) / 2.0f; m.heights[idx] = uint8_t(rh * (1.0f - bl) + m.heights[idx] * bl); }
                }
        }
    }    void stage2SculptAndDirect(MapGenProject& m)
    {
        int W = m.width, H = m.height;
        m.heights.assign(W * H, 72); m.surface.assign(W * H, 0);
        float freqScale = 0.015f + float((m.seed % 5)) * 0.0022f, rPhase = float((m.seed % 31)) * 0.2f;
        const std::array<const char*, 12> campMaps = {
            "wrf/cam1/cam1a/game.map", "wrf/cam1/sub1-1/game.map", "wrf/cam1/sub1-2/game.map", "wrf/cam1/sub1-3/game.map",
            "wrf/cam2/cam2start/game.map", "wrf/cam2/sub2-1/game.map", "wrf/cam2/sub2-5/game.map", "wrf/cam2/sub2-7/game.map",
            "wrf/cam3/cam3a/game.map", "wrf/cam3/cam3b/game.map", "wrf/cam3/sub3-1/game.map", "wrf/cam1/sub1-5/game.map"
        };
        std::vector<uint8_t> tplH; int tplW = 0, tplHgt = 0;
        if (PHYSFS_File* mf = PHYSFS_openRead(campMaps[m.seed % 12])) {
            PHYSFS_sint64 fl = PHYSFS_fileLength(mf);
            if (fl > 32) {
                std::vector<uint8_t> mapFileBytes(static_cast<size_t>(fl), 0);
                PHYSFS_readBytes(mf, mapFileBytes.data(), PHYSFS_uint64(fl));
                uint32_t mw = 0, mh = 0;
                std::memcpy(&mw, &mapFileBytes.at(8), 4); std::memcpy(&mh, &mapFileBytes.at(12), 4);
                if (mw >= 32 && mw <= 256 && mh >= 32 && mh <= 256 && fl >= 16 + mw * mh * 3) {
                    tplW = int(mw); tplHgt = int(mh); tplH.resize(tplW * tplHgt);
                    for (int i = 0; i < tplW * tplHgt; ++i) tplH[i] = mapFileBytes[16 + i * 3 + 2];
                }
            }
            PHYSFS_close(mf);
        }
        int rotMode = int((m.seed / 7) % 4);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                float n = fbm(x * freqScale, y * freqScale, m.seed);
                float ridge = std::abs(fbm(x * (freqScale * 0.7f) + 11.3f, y * (freqScale * 0.7f) - 7.1f, m.seed + 55) - 0.5f) * 2.0f;
                float camSample = n * 150.0f;
                if (!tplH.empty()) {
                    float u = float(x) / float(std::max(1, W - 1)), v = float(y) / float(std::max(1, H - 1));
                    if (rotMode == 1) { float tmp = u; u = 1.0f - v; v = tmp; }
                    else if (rotMode == 2) { u = 1.0f - u; v = 1.0f - v; }
                    else if (rotMode == 3) { float tmp = u; u = v; v = 1.0f - tmp; }
                    int sx = std::max(0, std::min(tplW - 1, int(u * (tplW - 1)))), sy = std::max(0, std::min(tplHgt - 1, int(v * (tplHgt - 1))));
                    camSample = float(tplH[sy * tplW + sx]);
                }
                float blend = camSample * 0.65f + (n * 140.0f + ridge * 45.0f) * 0.35f;
                float baseH = 72.0f; uint8_t surf = 0;
                if (optPlains && blend < 82.0f) baseH = 66.0f + (blend - 40.0f) * 0.22f;
                else if (optMountains && blend > 118.0f) { baseH = 132.0f + (blend - 110.0f) * 1.15f; surf = 2; }
                else if (optHills) baseH = 72.0f + (blend - 50.0f) * 0.65f;
                else if (optMountains) baseH = 92.0f + (blend - 50.0f) * 0.95f;
                else baseH = 68.0f + (blend - 50.0f) * 0.15f;
                int h = int(baseH);
                if (optLakes) {
                    int lx0 = int(W * (0.34f + 0.32f * float((m.seed % 7)) * 0.16f)), ly0 = int(H * (0.34f + 0.32f * float(((m.seed / 5) % 7)) * 0.16f));
                    float lRad = float(W) * 0.10f, warpL = fbm(x * 0.055f, y * 0.055f, m.seed + 19) * (lRad * 0.65f);
                    if (std::hypot(float(x - lx0), float(y - ly0)) < lRad * 0.68f + warpL) { h = 26; surf = 3; }
                }
                m.heights[y * W + x] = uint8_t(std::max(24, std::min(228, h)));
                m.surface[y * W + x] = surf;
            }        std::vector<uint8_t> smH = m.heights;
        for (int pass = 0; pass < 2; ++pass) {
            for (int y = 2; y < H - 2; ++y)
                for (int x = 2; x < W - 2; ++x) {
                    int sum = 0; for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) sum += m.heights[(y + dy) * W + (x + dx)];
                    smH[y * W + x] = uint8_t(sum / 9);
                }
            m.heights = smH;
        }
        for (size_t i = 0; i < m.heights.size(); ++i) {
            if (m.surface[i] == 3) m.heights[i] = 26;
            else { float rawH = float(m.heights[i]); m.heights[i] = uint8_t(std::max(52, std::min(176, int(52.0f + (rawH - 40.0f) * 0.72f)))); }
        }
        if (optIslands) {
            float cx = W * 0.5f, cy = H * 0.5f, baseR = std::min(cx, cy) * 0.54f;
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    float warp = (fbm(x * 0.055f, y * 0.055f, m.seed + 41) - 0.5f) * (baseR * 0.85f) + (fbm(x * 0.12f, y * 0.12f, m.seed + 83) - 0.5f) * (baseR * 0.30f);
                    float dMain = std::hypot(float(x) - cx, float(y) - cy) + warp;
                    float dLz = (m.anchors.size() > 0) ? (std::hypot(float(x - m.anchors.at(0).x), float(y - m.anchors.at(0).y)) + warp * 0.65f) : 999.0f;
                    float dCit = (m.anchors.size() > 1) ? (std::hypot(float(x - m.anchors.at(0).x), float(y - m.anchors.at(0).y)) + warp * 0.65f) : 999.0f;
                    if (!((dMain < baseR) || (dLz < float(m.anchors.at(0).padRadius + 7)) || (dCit < float(m.anchors.at(0).padRadius + 7)))) { m.heights[y * W + x] = 24; m.surface[y * W + x] = 3; }
                }
        }
        if (optRivers) {
            bool horiz = ((m.seed % 2) == 0); int span = horiz ? W : H;
            float basePos = (horiz ? H : W) * (0.38f + 0.24f * float((m.seed % 5)) * 0.25f), amp = float(span) * 0.13f;
            float halfRiver = (W <= 96) ? 3.2f : ((W >= 160) ? 4.8f : 4.0f);
            for (int step = 0; step < span; ++step) {
                float u = float(step) / float(std::max(1, span - 1));
                float meander = std::sin(u * 6.28318f * 1.5f + rPhase) * amp + std::cos(u * 6.28318f * 0.5f) * (amp * 0.35f);
                int rx = horiz ? step : int(basePos + meander), ry = horiz ? int(basePos + meander) : step;
                for (int dy = -int(halfRiver) - 2; dy <= int(halfRiver) + 2; ++dy)
                    for (int dx = -int(halfRiver) - 2; dx <= int(halfRiver) + 2; ++dx) {
                        int tx = rx + dx, ty = ry + dy;
                        if (tx < 0 || tx >= W || ty < 0 || ty >= H) continue;
                        float d = std::hypot(float(dx), float(dy)); int idx = ty * W + tx;
                        if (d <= halfRiver) { m.heights[idx] = 26; m.surface[idx] = 3; }
                        else if (d <= halfRiver + 2.0f && m.surface[idx] != 3 && m.heights[idx] > 66) m.heights[idx] = 64;
                    }
            }
        }
        for (auto& a : m.anchors) {
            if (a.kind <= 2) {
                for (int dy = -a.padRadius - 6; dy <= a.padRadius + 6; ++dy)
                    for (int dx = -a.padRadius - 6; dx <= a.padRadius + 6; ++dx) {
                        int tx = a.x + dx, ty = a.y + dy;
                        if (tx >= 1 && tx < W - 1 && ty >= 1 && ty < H - 1 && m.surface[ty * W + tx] == 3) m.surface[ty * W + tx] = 0;
                    }
                gradePad(m, a.x, a.y, a.padRadius + 6, (a.kind == 1) ? 112 : 68, false);
            } else if (a.kind == 3 && m.surface[a.y * W + a.x] == 3) {
                for (int r = 1; r <= 24; ++r) {
                    bool ok = false;
                    for (int dy = -r; dy <= r && !ok; ++dy) for (int dx = -r; dx <= r && !ok; ++dx) { int nx = a.x + dx, ny = a.y + dy; if (nx >= 8 && nx < W - 8 && ny >= 8 && ny < H - 8 && m.surface[ny * W + nx] == 0) { a.x = nx; a.y = ny; ok = true; } }
                    if (ok) break;
                }
            }
        }
        if (m.anchors.size() >= 3) { routeSmartPassRoad(m, m.anchors.at(0).x, m.anchors.at(0).y, m.anchors.at(2).x, m.anchors.at(2).y, 2); routeSmartPassRoad(m, m.anchors.at(2).x, m.anchors.at(2).y, m.anchors.at(1).x, m.anchors.at(1).y, 2); }
        else if (m.anchors.size() == 2) routeSmartPassRoad(m, m.anchors.at(0).x, m.anchors.at(0).y, m.anchors.at(1).x, m.anchors.at(1).y, 2);
        for (int pass = 0; pass < 8; ++pass) {
            auto cpy = m.heights;
            for (int y = 1; y < H - 1; ++y)
                for (int x = 1; x < W - 1; ++x) {
                    if (m.surface[y * W + x] == 3) { m.heights[y * W + x] = 26; continue; }
                    int maxStep = (m.surface[y * W + x] == 1) ? 11 : 22, cur = cpy[y * W + x];
                    for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) { int nb = cpy[(y + dy) * W + (x + dx)]; if (cur - nb > maxStep) cur = nb + maxStep; else if (nb - cur > maxStep) cur = nb - maxStep; }
                    m.heights[y * W + x] = uint8_t(std::max(56, cur));
                }
        }
    }    bool saveFixedTerritoryMap(const MapGenProject& m)
    {
        PHYSFS_mkdir("maps"); PHYSFS_mkdir("maps/usa_territories");
        std::string path = "maps/usa_territories/" + m.territoryCode + ".json";
        std::ostringstream out;
        out << "{\n  \"territoryCode\": \"" << m.territoryCode << "\",\n  \"width\": " << m.width << ",\n  \"height\": " << m.height
            << ",\n  \"seed\": " << m.seed << ",\n  \"biome\": " << int(m.biome) << ",\n  \"factionGen\": " << int(m.factionGen) << ",\n  \"anchors\": [\n";
        for (size_t i = 0; i < m.anchors.size(); ++i)
            out << "    { \"kind\": " << m.anchors[i].kind << ", \"x\": " << m.anchors[i].x << ", \"y\": " << m.anchors[i].y << ", \"padRadius\": " << m.anchors[i].padRadius << " }" << (i + 1 < m.anchors.size() ? ",\n" : "\n");
        out << "  ],\n  \"heights\": [";
        for (size_t i = 0; i < m.heights.size(); ++i) out << int(m.heights[i]) << (i + 1 < m.heights.size() ? "," : "");
        out << "],\n  \"surface\": [";
        for (size_t i = 0; i < m.surface.size(); ++i) out << int(m.surface[i]) << (i + 1 < m.surface.size() ? "," : "");
        out << "]\n}\n";
        std::string data = out.str();
        PHYSFS_File* f = PHYSFS_openWrite(path.c_str()); if (!f) return false;
        PHYSFS_writeBytes(f, data.data(), data.size()); PHYSFS_close(f);

        std::string stName = m.territoryCode;
        UsaCampaignState& camp = getUsaCampaignState();
        for (const auto& s : camp.states) if (s.code == m.territoryCode) { stName = s.name; break; }
        std::string cleanName; for (char ch : stName) if (ch != ' ') cleanName.push_back(ch);
        std::string mapBase = "multiplay/maps/Tc-" + cleanName;
        PHYSFS_mkdir("multiplay"); PHYSFS_mkdir("multiplay/maps"); PHYSFS_mkdir(mapBase.c_str());

        uint32_t mw = uint32_t(m.width), mh = uint32_t(m.height);
        uint32_t verBE = 10, mwBE = mw, mhBE = mh;
        std::vector<uint8_t> mapBin(16 + mw * mh * 3 + 8, 0);
        mapBin.at(0) = 'm'; mapBin.at(1) = 'a'; mapBin.at(2) = 'p'; mapBin.at(3) = ' ';
        std::memcpy(&mapBin.at(4), &verBE, 4); std::memcpy(&mapBin.at(8), &mwBE, 4); std::memcpy(&mapBin.at(12), &mhBE, 4);
        for (uint32_t y = 0; y < mh; ++y)
            for (uint32_t x = 0; x < mw; ++x) {
                size_t idx = y * mw + x;
                uint8_t h = (idx < m.heights.size()) ? m.heights.at(idx) : 84, s = (idx < m.surface.size()) ? m.surface.at(idx) : 0;
                uint16_t rawTex = (s == 3) ? 17 : ((s == 1) ? 22 : ((s == 2) ? 30 : (((x + y) % 2 == 0) ? 1 : 4)));
                uint16_t texBE = rawTex;
                uint8_t hByte = (s == 3) ? 12 : uint8_t(std::max(28, std::min(165, 24 + int(h) / 2)));
                size_t off = 16 + idx * 3;
                std::memcpy(&mapBin.at(off), &texBE, 2); mapBin.at(off + 2) = hByte;
            }
        uint32_t gwVerBE = 1, gwCountBE = 0;
        std::memcpy(&mapBin.at(16 + mw * mh * 3), &gwVerBE, 4); std::memcpy(&mapBin.at(16 + mw * mh * 3 + 4), &gwCountBE, 4);
        if (PHYSFS_File* mf = PHYSFS_openWrite((mapBase + "/game.map").c_str())) { PHYSFS_writeBytes(mf, mapBin.data(), mapBin.size()); PHYSFS_close(mf); }

        std::vector<uint8_t> ttpBin(12 + 64 * 2, 0);
        ttpBin.at(0) = 't'; ttpBin.at(1) = 't'; ttpBin.at(2) = 'y'; ttpBin.at(3) = 'p'; ttpBin.at(4) = 8; ttpBin.at(8) = 64;
        for (int ti = 0; ti < 64; ++ti) { uint16_t tt = (ti == 16 || ti == 17) ? 7 : ((ti == 3) ? 2 : ((ti == 4) ? 3 : ((ti == 1) ? 1 : 0))); std::memcpy(&ttpBin[12 + ti * 2], &tt, 2); }
        if (PHYSFS_File* tw = PHYSFS_openWrite((mapBase + "/ttypes.ttp").c_str())) { PHYSFS_writeBytes(tw, ttpBin.data(), ttpBin.size()); PHYSFS_close(tw); }

        std::ostringstream fj; fj << "{\n"; int fId = 1;
        for (const auto& a : m.anchors)
            if (a.kind == 3) { if (fId > 1) fj << ",\n"; fj << "  \"feature_" << fId++ << "\": { \"name\": \"OilResource\", \"position\": [" << (a.x * 128 + 64) << ", " << (a.y * 128 + 64) << ", 0], \"rotation\": [0, 0, 0] }"; }
        uint32_t tRng = m.seed ^ 0x9E37u;
        for (int ty = 6; ty < m.height - 6; ty += 2)
            for (int tx = 6; tx < m.width - 6; tx += 2) {
                tRng = tRng * 1664525u + 1013904223u;
                if ((tRng % 100) > 35 || m.surface[ty * m.width + tx] != 0 || m.heights[ty * m.width + tx] < 76) continue;
                bool nearA = false; for (const auto& a : m.anchors) if (std::hypot(tx - a.x, ty - a.y) < 12.0) { nearA = true; break; }
                if (nearA) continue;
                if (fId > 1) fj << ",\n";
                fj << "  \"feature_" << fId++ << "\": { \"name\": \"Tree1\", \"position\": [" << (tx * 128 + 64) << ", " << (ty * 128 + 64) << ", 0], \"rotation\": [0, 0, 0] }";
            }
        fj << "\n}\n";
        std::string fjs = fj.str();
        if (PHYSFS_File* ff = PHYSFS_openWrite((mapBase + "/feature.json").c_str())) { PHYSFS_writeBytes(ff, fjs.data(), fjs.size()); PHYSFS_close(ff); }
        if (PHYSFS_File* sf = PHYSFS_openWrite((mapBase + "/struct.json").c_str())) { PHYSFS_writeBytes(sf, "{}\n", 3); PHYSFS_close(sf); }
        if (PHYSFS_File* df = PHYSFS_openWrite((mapBase + "/droid.json").c_str())) { PHYSFS_writeBytes(df, "{}\n", 3); PHYSFS_close(df); } if (PHYSFS_File* tf = PHYSFS_openWrite((mapBase + "/templates.json").c_str())) { PHYSFS_writeBytes(tf, "{}\n", 3); PHYSFS_close(tf); }

        std::vector<uint8_t> gamBin(52, 0); if (PHYSFS_File* srcG = PHYSFS_openRead("wrf/cam1/cam1a.gam")) { PHYSFS_readBytes(srcG, gamBin.data(), 52); PHYSFS_close(srcG); }
        if (PHYSFS_File* gf = PHYSFS_openWrite((mapBase + ".gam").c_str())) { PHYSFS_writeBytes(gf, gamBin.data(), gamBin.size()); PHYSFS_close(gf); }
        const char* dsName = (int(m.biome) == 0) ? "MULTI_CAM_1" : ((int(m.biome) == 1) ? "MULTI_CAM_2" : "MULTI_CAM_3");
        std::string levTxt = "level   Tc-" + cleanName + "\nplayers 2\ntype    14\ndataset " + std::string(dsName) + "\ngame    \"multiplay/maps/Tc-" + cleanName + ".gam\"\n";
        if (PHYSFS_File* lf = PHYSFS_openWrite((mapBase + ".addon.lev").c_str())) { PHYSFS_writeBytes(lf, levTxt.data(), levTxt.size()); PHYSFS_close(lf); }
        return true;
    }    void runFullCoGeneration(MapGenProject& m)
    {
        int sz = (sizePreset == 0) ? 96 : ((sizePreset == 2) ? 160 : 128);
        m.width = sz; m.height = sz;
        stage1PlaceAnchors(m); stage2SculptAndDirect(m); saveFixedTerritoryMap(m);
    }

    bool loadFixedTerritoryMap(const std::string& code, MapGenProject& outM)
    {
        std::string path = "maps/usa_territories/" + code + ".json";
        if (!PHYSFS_exists(path.c_str())) return false;
        PHYSFS_File* f = PHYSFS_openRead(path.c_str()); if (!f) return false;
        PHYSFS_sint64 len = PHYSFS_fileLength(f); if (len <= 0) { PHYSFS_close(f); return false; }
        std::string buf(size_t(len), '\0'); PHYSFS_readBytes(f, &buf.at(0), PHYSFS_uint64(len)); PHYSFS_close(f);
        auto getNum = [&](const std::string& key, int defVal) -> int {
            size_t p = buf.find("\"" + key + "\""); if (p == std::string::npos) return defVal;
            size_t c = buf.find(':', p); return (c != std::string::npos) ? std::atoi(buf.c_str() + c + 1) : defVal;
        };
        outM.territoryCode = code;
        int fileW = std::max(32, getNum("width", 128)), fileH = std::max(32, getNum("height", 128));
        outM.seed = uint32_t(getNum("seed", 202611));
        outM.biome = MapBiomeType(std::max(0, std::min(2, getNum("biome", 0))));
        outM.factionGen = FactionGenType(std::max(0, std::min(1, getNum("factionGen", 0))));
        outM.anchors.clear();
        size_t ap = buf.find("\"anchors\""), aEnd = buf.find("],", ap);
        if (ap != std::string::npos && aEnd != std::string::npos) {
            size_t cur = ap;
            while ((cur = buf.find("\"kind\"", cur)) != std::string::npos && cur < aEnd) {
                MapAnchor a; a.kind = std::atoi(buf.c_str() + buf.find(':', cur) + 1);
                a.x = std::atoi(buf.c_str() + buf.find(':', buf.find("\"x\"", cur)) + 1);
                a.y = std::atoi(buf.c_str() + buf.find(':', buf.find("\"y\"", cur)) + 1);
                a.padRadius = std::atoi(buf.c_str() + buf.find(':', buf.find("\"padRadius\"", cur)) + 1);
                a.label = (a.kind == 0) ? "BEACHHEAD LZ" : ((a.kind == 1) ? "CITADEL" : ((a.kind == 2) ? "OUTPOST" : "OIL"));
                outM.anchors.push_back(a); cur += 8;
            }
        }
        auto parseBytes = [&](const std::string& key, std::vector<uint8_t>& vec) {
            vec.clear(); size_t p = buf.find("\"" + key + "\""); if (p == std::string::npos) return;
            size_t lb = buf.find('[', p), rb = buf.find(']', lb); if (lb == std::string::npos || rb == std::string::npos) return;
            const char* ptr = buf.c_str() + lb + 1; const char* endPtr = buf.c_str() + rb;
            while (ptr < endPtr) { while (ptr < endPtr && (*ptr == ' ' || *ptr == ',' || *ptr == '\n' || *ptr == '\r')) ptr++; if (ptr >= endPtr) break; char* np = nullptr; long v = std::strtol(ptr, &np, 10); if (np == ptr) break; vec.push_back(uint8_t(std::max(0L, std::min(255L, v)))); ptr = np; }
        };
        parseBytes("heights", outM.heights); parseBytes("surface", outM.surface);
        if (outM.heights.size() < 256) return false;
        outM.width = fileW; outM.height = fileH; return true;
    }    void syncTerritorySelection(int idx)
    {
        auto& camp = getUsaCampaignState();
        if (camp.states.empty()) camp.initDefault();
        selectedTerritoryIdx = (idx + int(camp.states.size())) % int(camp.states.size());
        const auto& st = camp.states[selectedTerritoryIdx];
        if (!loadFixedTerritoryMap(st.code, activeMap)) {
            activeMap.territoryCode = st.code; activeMap.territoryName = st.name; activeMap.biome = inferBiomeForState(st.code);
            activeMap.factionGen = isUsaScavFaction(st.owner) ? FactionGenType::SCAVGEN : FactionGenType::TECHGEN;
            uint32_t hSeed = 202600u; for (char c : st.code) hSeed = hSeed * 131u + uint32_t(c);
            activeMap.seed = hSeed; runFullCoGeneration(activeMap); mapStatus = "GENERATED & SAVED: Tc-" + st.name;
        } else { activeMap.territoryName = st.name; mapStatus = "LOADED SAVED TERRITORY: " + st.name; }
    }

    void drawMgBtn(int id, int x, int y, int w, int h, const std::string& lbl, PIELIGHT fill, PIELIGHT border)
    {
        mgBtns.push_back({ id, x, y, w, h });
        pie_UniTransBoxFill(x, y, x + w, y + h, fill); iV_Box(x, y, x + w, y + h, border);
        iV_SetTextColour(WZCOL_WHITE); int tw = iV_GetTextWidth(lbl.c_str(), font_regular);
        iV_DrawText(lbl.c_str(), x + std::max(6, (w - tw) / 2), y + (h / 2) + 4, font_regular);
    }
}

void usaOpenMapGen() { syncTerritorySelection(selectedTerritoryIdx); mapGenOpen = true; }
void usaCloseMapGen() { mapGenOpen = false; }
bool usaIsMapGenOpen() { return mapGenOpen; }

bool usaApplyTerritoryMapToLiveWorld(const std::string& territoryCode, int& outLzX, int& outLzY, std::vector<std::pair<int, int>>& outEnemyBases, FactionGenType& outGenType)
{
    MapGenProject proj;
    if (!loadFixedTerritoryMap(territoryCode, proj)) { proj.territoryCode = territoryCode; proj.biome = inferBiomeForState(territoryCode); uint32_t hSeed = 202600u; for (char c : territoryCode) hSeed = hSeed * 131u + uint32_t(c); proj.seed = hSeed; runFullCoGeneration(proj); }
    outGenType = proj.factionGen; outEnemyBases.clear();
    for (const auto& a : proj.anchors) {
        int tx = std::max(10, std::min(mapWidth - 11, (a.x * mapWidth) / std::max(1, proj.width)));
        int ty = std::max(10, std::min(mapHeight - 11, (a.y * mapHeight) / std::max(1, proj.height)));
        if (a.kind == 0) { outLzX = tx; outLzY = ty; }
        else if (a.kind == 1) outEnemyBases.insert(outEnemyBases.begin(), { tx, ty });
        else if (a.kind == 2) outEnemyBases.push_back({ tx, ty });
    }
    scrollMinX = 0; scrollMaxX = mapWidth;
    scrollMinY = 0; scrollMaxY = mapHeight;
    for (int y = 0; y < mapHeight; ++y)
        for (int x = 0; x < mapWidth; ++x)
            if (MAPTILE* psT = mapTile(x, y)) { psT->tileExploredBits |= (1U << selectedPlayer); psT->illumination = 255; }
    resizeRadar(); revealAll(selectedPlayer); initTerrain();
    return true;
}void usaUpdateAndDrawMapGen()
{
    if (!mapGenOpen) return;
    mgBtns.clear();
    int sw = pie_GetVideoBufferWidth(), sh = pie_GetVideoBufferHeight();
    pie_UniTransBoxFill(0, 0, sw, sh, pal_RGBA(6, 10, 18, 250));
    pie_UniTransBoxFill(0, 0, sw, 46, pal_RGBA(14, 26, 44, 255));
    iV_SetTextColour(pal_RGBA(120, 225, 255, 255));
    iV_DrawText("MAPGEN STUDIO - INTELLIGENT CO-GENERATIVE TERRITORY BUILDER", 18, 22, font_medium);
    iV_SetTextColour(pal_RGBA(255, 220, 120, 255));
    iV_DrawText(mapStatus.c_str(), 18, 39, font_regular);

    int lx = 18, ly = 56, lw = 330;
    pie_UniTransBoxFill(lx, ly, lx + lw, sh - 24, pal_RGBA(12, 20, 34, 245)); iV_Box(lx, ly, lx + lw, sh - 24, pal_RGBA(65, 155, 230, 240));
    iV_SetTextColour(pal_RGBA(130, 235, 255, 255)); iV_DrawText("1. TARGET US TERRITORY", lx + 12, ly + 22, font_regular);
    drawMgBtn(101, lx + 12, ly + 30, 44, 26, "<", pal_RGBA(26, 56, 92, 250), pal_RGBA(100, 195, 255, 255));
    drawMgBtn(102, lx + lw - 56, ly + 30, 44, 26, ">", pal_RGBA(26, 56, 92, 250), pal_RGBA(100, 195, 255, 255));
    drawMgBtn(103, lx + 62, ly + 30, lw - 124, 26, activeMap.territoryName + " (" + activeMap.territoryCode + ")", pal_RGBA(20, 44, 72, 250), pal_RGBA(110, 210, 255, 255));

    const std::array<const char*, 3> biomeNames = { "ARIZONA (DESERT/MESA)", "URBAN (METRO/RIVER)", "ROCKIES (ALPINE/PEAKS)" };
    iV_DrawText("2. TILESET BIOME & FACTION", lx + 12, ly + 72, font_regular);
    drawMgBtn(104, lx + 12, ly + 80, lw - 24, 24, biomeNames[int(activeMap.biome)], pal_RGBA(28, 62, 88, 250), pal_RGBA(110, 210, 255, 255));
    drawMgBtn(105, lx + 12, ly + 108, (lw - 30) / 2, 24, activeMap.factionGen == FactionGenType::SCAVGEN ? "SCAVGEN" : "TECHGEN", pal_RGBA(52, 42, 86, 250), pal_RGBA(185, 145, 255, 255));
    drawMgBtn(106, lx + 18 + (lw - 30) / 2, ly + 108, (lw - 30) / 2, 24, view3DMode ? "VIEW: 3D MESH" : "VIEW: TOP-DOWN", pal_RGBA(28, 68, 98, 250), pal_RGBA(110, 225, 255, 255));

    iV_SetTextColour(pal_RGBA(130, 235, 255, 255)); iV_DrawText("3. WATER FEATURES (SELECT ANY)", lx + 12, ly + 150, font_regular);
    int bw3 = (lw - 32) / 3;
    drawMgBtn(140, lx + 12, ly + 158, bw3, 24, optRivers ? "[X] RIVERS" : "[ ] RIVERS", optRivers ? pal_RGBA(24, 88, 138, 255) : pal_RGBA(20, 36, 58, 240), optRivers ? pal_RGBA(115, 230, 255, 255) : pal_RGBA(95, 145, 195, 220));
    drawMgBtn(141, lx + 16 + bw3, ly + 158, bw3, 24, optLakes ? "[X] LAKES" : "[ ] LAKES", optLakes ? pal_RGBA(24, 88, 138, 255) : pal_RGBA(20, 36, 58, 240), optLakes ? pal_RGBA(115, 230, 255, 255) : pal_RGBA(95, 145, 195, 220));
    drawMgBtn(145, lx + 20 + bw3 * 2, ly + 158, bw3, 24, optIslands ? "[X] ISLANDS" : "[ ] ISLANDS", optIslands ? pal_RGBA(24, 88, 138, 255) : pal_RGBA(20, 36, 58, 240), optIslands ? pal_RGBA(115, 230, 255, 255) : pal_RGBA(95, 145, 195, 220));

    iV_SetTextColour(pal_RGBA(130, 235, 255, 255)); iV_DrawText("4. TERRAIN RELIEF (ALL 3 SELECTABLE)", lx + 12, ly + 200, font_regular);
    drawMgBtn(142, lx + 12, ly + 208, bw3, 24, optMountains ? "[X] MTNS" : "[ ] MTNS", optMountains ? pal_RGBA(48, 86, 54, 255) : pal_RGBA(20, 36, 58, 240), optMountains ? pal_RGBA(145, 245, 160, 255) : pal_RGBA(95, 145, 195, 220));
    drawMgBtn(143, lx + 16 + bw3, ly + 208, bw3, 24, optPlains ? "[X] PLAINS" : "[ ] PLAINS", optPlains ? pal_RGBA(48, 86, 54, 255) : pal_RGBA(20, 36, 58, 240), optPlains ? pal_RGBA(145, 245, 160, 255) : pal_RGBA(95, 145, 195, 220));
    drawMgBtn(144, lx + 20 + bw3 * 2, ly + 208, bw3, 24, optHills ? "[X] HILLS" : "[ ] HILLS", optHills ? pal_RGBA(48, 86, 54, 255) : pal_RGBA(20, 36, 58, 240), optHills ? pal_RGBA(145, 245, 160, 255) : pal_RGBA(95, 145, 195, 220));

    iV_SetTextColour(pal_RGBA(130, 235, 255, 255)); iV_DrawText("5. MAP SCALE & SEED", lx + 12, ly + 250, font_regular);
    const std::array<const char*, 3> szLabels = { "SMALL 96", "MED 128", "LARGE 160" };
    for (int s = 0; s < 3; ++s) drawMgBtn(120 + s, lx + 12 + s * (bw3 + 4), ly + 258, bw3, 24, szLabels[s], sizePreset == s ? pal_RGBA(28, 104, 138, 255) : pal_RGBA(20, 36, 58, 240), sizePreset == s ? pal_RGBA(110, 240, 255, 255) : pal_RGBA(70, 140, 205, 220));
    drawMgBtn(112, lx + 12, ly + 292, lw - 24, 28, "[ NEW SEED & REBUILD ]", pal_RGBA(26, 68, 108, 255), pal_RGBA(110, 215, 255, 255));
    drawMgBtn(110, lx + 12, sh - 96, lw - 24, 30, "[ GENERATE MAP & SAVE ]", pal_RGBA(24, 114, 74, 255), pal_RGBA(105, 255, 185, 255));
    drawMgBtn(302, lx + 12, sh - 60, lw - 24, 28, "RETURN TO EDITOR SUITE", pal_RGBA(110, 32, 32, 250), pal_RGBA(255, 115, 115, 255));    int vx = lx + lw + 18, vy = ly, vw = sw - vx - 20, vh = sh - vy - 24;
    pie_UniTransBoxFill(vx, vy, vx + vw, vy + vh, pal_RGBA(8, 13, 22, 252)); iV_Box(vx, vy, vx + vw, vy + vh, pal_RGBA(80, 185, 255, 255));
    if (mouseDown(MOUSE_RMB)) {
        if (lastRmbX >= 0) { camYaw += float(mouseX() - lastRmbX) * 0.008f; camPitch = std::max(0.28f, std::min(1.25f, camPitch + float(mouseY() - lastRmbY) * 0.006f)); }
        lastRmbX = mouseX(); lastRmbY = mouseY();
    } else { lastRmbX = -1; lastRmbY = -1; }

    if (activeMap.heights.size() == size_t(activeMap.width * activeMap.height)) {
        static std::array<std::array<GFX*, 4>, 3> texGfx{};
        static bool texInit = false;
        if (!texInit) {
            texInit = true;
            const std::array<const char*, 3> sets = { "tertilesc1hw-128", "tertilesc2hw-128", "tertilesc3hw-128" };
            const std::array<std::array<const char*, 4>, 3> files = {{
                { "tile-01.png", "tile-03.png", "tile-00.png", "tile-16.png" },
                { "tile-01.png", "tile-03.png", "tile-00.png", "tile-16.png" },
                { "tile-36.png", "tile-01.png", "tile-00.png", "tile-16.png" }
            }};
            for (int b = 0; b < 3; ++b)
                for (int t = 0; t < 4; ++t) {
                    std::string tp = (t == 3) ? std::string("texpages/page-80-water-1.png") : (std::string("texpages/") + sets[b] + "/" + files[b][t]);
                    if (PHYSFS_exists(tp.c_str())) { texGfx[b][t] = new GFX(GFX_TEXTURE, 3); texGfx[b][t]->loadTexture(tp.c_str(), gfx_api::texture_type::game_texture); }
                }
        }
        int bIdx = std::max(0, std::min(2, int(activeMap.biome)));
        std::array<std::vector<glm::vec3>, 4> verts; std::array<std::vector<glm::vec2>, 4> uvs;
        int W = activeMap.width, H = activeMap.height;
        auto hAt = [&](int gx, int gy) -> float { return (float(activeMap.heights[std::max(0, std::min(H - 1, gy)) * W + std::max(0, std::min(W - 1, gx))]) - 64.0f) * 0.045f; };
        for (int y = 0; y < H - 1; ++y)
            for (int x = 0; x < W - 1; ++x) {
                uint8_t s = activeMap.surface[y * W + x], h = activeMap.heights[y * W + x];
                int bucket = (s == 3) ? 3 : ((s == 1) ? 1 : ((s == 2 || h > 158) ? 2 : 0));
                float x0 = float(x) - W * 0.5f, x1 = x0 + 1.0f, z0 = float(y) - H * 0.5f, z1 = z0 + 1.0f;
                glm::vec3 p00(x0, hAt(x, y), z0), p10(x1, hAt(x + 1, y), z0), p11(x1, hAt(x + 1, y + 1), z1), p01(x0, hAt(x, y + 1), z1);
                verts[bucket].push_back(p00); verts[bucket].push_back(p10); verts[bucket].push_back(p11);
                verts[bucket].push_back(p00); verts[bucket].push_back(p11); verts[bucket].push_back(p01);
                uvs[bucket].push_back({0.0f, 0.0f}); uvs[bucket].push_back({1.0f, 0.0f}); uvs[bucket].push_back({1.0f, 1.0f});
                uvs[bucket].push_back({0.0f, 0.0f}); uvs[bucket].push_back({1.0f, 1.0f}); uvs[bucket].push_back({0.0f, 1.0f});
            }
        float vpAspect = float(std::max(1, vw)) / float(std::max(1, vh));
        glm::mat4 proj = glm::perspective(glm::radians(42.0f), vpAspect, 1.0f, 800.0f);
        float dist = float(std::max(W, H)) * (0.98f / std::max(0.35f, camZoom)), pitch = view3DMode ? camPitch : 1.48f;
        glm::vec3 eye(std::sin(camYaw) * std::cos(pitch) * dist, std::sin(pitch) * dist, std::cos(camYaw) * std::cos(pitch) * dist);
        glm::mat4 view = glm::lookAt(eye, glm::vec3(0.0f, 1.5f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        float ndcCx = ((vx + vw * 0.5f) / float(std::max(1, sw))) * 2.0f - 1.0f, ndcCy = 1.0f - ((vy + vh * 0.5f) / float(std::max(1, sh))) * 2.0f;
        glm::mat4 vpShift = glm::translate(glm::mat4(1.0f), glm::vec3(ndcCx, ndcCy, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(float(vw) / float(std::max(1, sw)), float(vh) / float(std::max(1, sh)), 1.0f));
        glm::mat4 mvp = vpShift * proj * view;
        for (int b = 0; b < 4; ++b)
            if (texGfx[bIdx][b] && !verts[b].empty()) {
                texGfx[bIdx][b]->buffers(int(verts[b].size()), verts[b].data(), uvs[b].data());
                gfx_api::SkyboxPSO::get().bind();
                gfx_api::SkyboxPSO::get().bind_constants({ mvp, glm::vec4(1.0f), glm::vec4(0.0f), 0 });
                texGfx[bIdx][b]->draw<gfx_api::SkyboxPSO>(mvp);
            }
        auto projPt = [&](float gx, float gy, float gz) -> std::pair<int, int> {
            glm::vec4 clip = mvp * glm::vec4(gx - W * 0.5f, (gz - 64.0f) * 0.045f, gy - H * 0.5f, 1.0f);
            if (clip.w <= 0.01f) return { -999, -999 };
            return { int(((clip.x / clip.w) + 1.0f) * 0.5f * sw), int((1.0f - (clip.y / clip.w)) * 0.5f * sh) };
        };
        for (const auto& a : activeMap.anchors) {
            float bz = float(activeMap.heights[std::max(0, std::min(H - 1, a.y)) * W + std::max(0, std::min(W - 1, a.x))]);
            auto pB = projPt(float(a.x), float(a.y), bz), pT = projPt(float(a.x), float(a.y), bz + (a.kind == 1 ? 26.0f : (a.kind <= 2 ? 16.0f : 10.0f)));
            if (pB.first < vx + 8 || pB.first > vx + vw - 8 || pB.second < vy + 8 || pB.second > vy + vh - 8) continue;
            PIELIGHT ac = (a.kind == 0) ? pal_RGBA(70, 185, 255, 255) : ((a.kind == 1) ? pal_RGBA(255, 75, 75, 255) : ((a.kind == 2) ? pal_RGBA(255, 165, 55, 255) : pal_RGBA(255, 230, 70, 255)));
            int rPix = std::max(5, a.padRadius);
            iV_Box(pB.first - rPix, pB.second - rPix / 2, pB.first + rPix, pB.second + rPix / 2, ac);
            iV_SetTextColour(ac); iV_DrawText(a.label.c_str(), pT.first - rPix, pT.second - 4, font_regular);
        }
    }
}bool usaHandleMapGenClick(int mx, int my, bool rightClick)
{
    if (!mapGenOpen) return false;
    if (rightClick) return true;
    for (const auto& b : mgBtns)
        if (mx >= b.x && mx <= b.x + b.w && my >= b.y && my <= b.y + b.h) {
            if (b.id == 101) { syncTerritorySelection(selectedTerritoryIdx - 1); return true; }
            if (b.id == 102) { syncTerritorySelection(selectedTerritoryIdx + 1); return true; }
            if (b.id == 104) { activeMap.biome = MapBiomeType((int(activeMap.biome) + 1) % 3); saveFixedTerritoryMap(activeMap); return true; }
            if (b.id == 105) { activeMap.factionGen = (activeMap.factionGen == FactionGenType::SCAVGEN) ? FactionGenType::TECHGEN : FactionGenType::SCAVGEN; runFullCoGeneration(activeMap); return true; }
            if (b.id == 106) { view3DMode = !view3DMode; return true; }
            if (b.id == 140) { optRivers = !optRivers; return true; }
            if (b.id == 141) { optLakes = !optLakes; return true; }
            if (b.id == 142) { optMountains = !optMountains; return true; }
            if (b.id == 143) { optPlains = !optPlains; return true; }
            if (b.id == 144) { optHills = !optHills; return true; }
            if (b.id == 145) { optIslands = !optIslands; return true; }
            if (b.id >= 120 && b.id <= 122) { sizePreset = b.id - 120; runFullCoGeneration(activeMap); mapStatus = std::string("SCALE: ") + ((sizePreset == 0) ? "96x96" : ((sizePreset == 2) ? "160x160" : "128x128")) + " GENERATED & SAVED!"; return true; }
            if (b.id == 110) { runFullCoGeneration(activeMap); mapStatus = "GENERATED & SAVED: Tc-" + activeMap.territoryName + " (SEED " + std::to_string(activeMap.seed) + ")"; return true; }
            if (b.id == 112) { activeMap.seed = (activeMap.seed ^ 0x9E3779B9u) * 2246822519u + uint32_t(std::chrono::steady_clock::now().time_since_epoch().count() & 0xFFFFu) + 1013904223u; runFullCoGeneration(activeMap); mapStatus = "NEW SEED #" + std::to_string(activeMap.seed) + " BUILT & SAVED!"; return true; }
            if (b.id == 302) { usaCloseMapGen(); return true; }
        }
    return true;
}