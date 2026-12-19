// Quake 3 / Quake Live map geometry (IBSP 46/47), lit by its lightmaps. Layout from ioq3 code/qcommon/qfiles.h.
#pragma once
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <tuple>
#include <vector>

struct BspShader { char name[64]; int32_t surfaceFlags, contents; };
struct BspVert { float xyz[3], st[2], lm[2], normal[3]; uint8_t color[4]; };  // the first 10 floats interpolate
struct BspSurf { int32_t shader, fog, type, firstVert, numVerts, firstIndex, numIndexes, lightmap, lm[4]; float lmOrigin[3], lmVecs[9]; int32_t patchW, patchH; };

inline Vector3 toRl(const float* p) { return {p[0], p[2], -p[1]}; }  // Quake is z-up, raylib y-up

// Draws the map lit by its lightmap texture, leaving out everything above a cut height (to see into lower floors),
// in colour or in gray (to keep coloured marks readable on top).
const char* kMapVs = R"(#version 330
in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor; uniform mat4 mvp; out vec2 uv; out vec4 color; out float height;
void main() { uv = vertexTexCoord; color = vertexColor; height = vertexPosition.y; gl_Position = mvp * vec4(vertexPosition, 1.0); })";
const char* kMapFs = R"(#version 330
in vec2 uv; in vec4 color; in float height; uniform sampler2D texture0; uniform float cut, gray; out vec4 o;
void main() { if (height > cut) discard; o = texture(texture0, uv) * color; o.rgb = mix(o.rgb, vec3(dot(o.rgb, vec3(0.3, 0.59, 0.11)) * 0.8), gray); })";

struct World {
    Model model[2];  // solid surfaces, and see-through ones (grates, glass, water) that shots pass
    int cutLoc, grayLoc;
    std::vector<std::tuple<BoundingBox, int, int>> parts;  // each solid surface's bounds and vertex range, so rays skip most of the map

    void draw(float cut, float gray = 0) const {
        SetShaderValue(model[0].materials[0].shader, cutLoc, &cut, SHADER_UNIFORM_FLOAT);
        SetShaderValue(model[0].materials[0].shader, grayLoc, &gray, SHADER_UNIFORM_FLOAT);
        DrawModel(model[0], {}, 1, WHITE);
        rlDisableDepthMask(), rlDisableBackfaceCulling();  // see-through surfaces over the solid ones, from both sides
        DrawModel(model[1], {}, 1, WHITE);
        rlEnableDepthMask(), rlEnableBackfaceCulling();
    }

    RayCollision trace(Ray r) const {  // where a ray first meets the map
        RayCollision best{};
        best.distance = FLT_MAX;
        auto* v = (const Vector3*)model[0].meshes[0].vertices;
        for (auto& [box, first, end] : parts)
            if (GetRayCollisionBox(r, box).hit)
                for (int i = first; i < end; i += 3)
                    if (auto h = GetRayCollisionTriangle(r, v[i], v[i + 1], v[i + 2]); h.hit && h.distance < best.distance) best = h;
        return best;
    }
};

// Light gray walls, floors a little brighter, liquids tinted; surfaces without a lightmap carry light in their vertices.
inline Color shade(const BspVert& v, int contents, bool vertexLit) {
    float light = vertexLit ? 0.2f + 0.8f * std::min(1.f, (v.color[0] + v.color[1] + v.color[2]) * 4 / 765.f) : 1;
    float face = 0.7f + 0.3f * fabsf(v.normal[0] * 0.3f + v.normal[1] * 0.5f + v.normal[2] * 0.81f);
    Color base = contents & 8 ? Color{240, 110, 40, 255} : contents & 16 ? Color{110, 220, 70, 255}
               : contents & 32 ? Color{80, 130, 230, 255} : Color{215, 215, 222, 255};  // lava, slime, water
    auto f = [&](unsigned char c) { return (unsigned char)(c * light * face); };
    return {f(base.r), f(base.g), f(base.b), 255};
}

// Curved surfaces are grids of 3x3 quadratic Bezier patches; cut each into n x n quads.
inline std::vector<BspVert> tessellate(const BspVert* cp, int w, int h, int n = 5) {
    auto bez = [](const BspVert& a, const BspVert& b, const BspVert& c, float t) {
        float wa = (1 - t) * (1 - t), wb = 2 * t * (1 - t), wc = t * t;
        BspVert r = a;
        for (int i = 0; i < 10; i++) (&r.xyz[0])[i] = wa * (&a.xyz[0])[i] + wb * (&b.xyz[0])[i] + wc * (&c.xyz[0])[i];
        for (int i = 0; i < 4; i++) r.color[i] = wa * a.color[i] + wb * b.color[i] + wc * c.color[i];
        return r;
    };
    std::vector<BspVert> tris;
    for (int py = 0; py + 2 < h; py += 2)
        for (int px = 0; px + 2 < w; px += 2) {
            std::vector<BspVert> g((n + 1) * (n + 1));
            for (int i = 0; i <= n; i++) {
                const BspVert* c = cp + py * w + px;
                BspVert col[3];
                for (int r = 0; r < 3; r++) col[r] = bez(c[r * w], c[r * w + 1], c[r * w + 2], float(i) / n);
                for (int j = 0; j <= n; j++) g[i * (n + 1) + j] = bez(col[0], col[1], col[2], float(j) / n);
            }
            for (int i = 0; i < n; i++)
                for (int j = 0; j < n; j++)
                    for (int k : {0, n + 1, n + 2, 0, n + 2, 1}) tris.push_back(g[i * (n + 1) + j + k]);
        }
    return tris;
}

// Every visible surface as unindexed triangles (a map can pass raylib's 16-bit index limit).
inline World loadBsp(const std::string& file) {
    auto lump = [&]<class T>(int i, std::vector<T>& out) {
        int32_t at, len;
        std::memcpy(&at, file.data() + 8 + i * 8, 4), std::memcpy(&len, file.data() + 12 + i * 8, 4);
        out.resize(len / sizeof(T));
        std::memcpy((void*)out.data(), file.data() + at, out.size() * sizeof(T));
    };
    std::vector<BspShader> shaders; std::vector<BspVert> verts; std::vector<int32_t> idx; std::vector<BspSurf> surfs; std::vector<uint8_t> lm;
    lump(1, shaders), lump(10, verts), lump(11, idx), lump(13, surfs), lump(14, lm);

    // Lightmaps are 128x128; pack them into one texture, with a white tile last for vertex-lit surfaces.
    int count = lm.size() / (128 * 128 * 3), cols = std::ceil(std::sqrt(count + 1));
    Image atlas = GenImageColor(cols * 128, cols * 128, WHITE);
    for (int i = 0; i < count * 128 * 128; i++) {
        const uint8_t* c = &lm[i * 3];
        float top = std::max({c[0] * 4.f, c[1] * 4.f, c[2] * 4.f, 255.f}) / 255;  // 4x as Quake's overbright, keeping hue
        auto lit = [&](int k) { return (uint8_t)(50 + c[k] * 4 / top * 205 / 255); };  // plus some ambient, to see dark corners
        int tile = i / (128 * 128), p = i % (128 * 128);
        ImageDrawPixel(&atlas, tile % cols * 128 + p % 128, tile / cols * 128 + p / 128, {lit(0), lit(1), lit(2), 255});
    }

    World w{};
    std::vector<BspVert> group[2]; std::vector<Color> groupColors[2];  // solid, see-through
    for (auto& s : surfs) {
        auto& sh = shaders[s.shader];
        bool clear = sh.surfaceFlags & 0x4000 || sh.contents & 0x20000000;  // nonsolid or translucent
        if (sh.surfaceFlags & (0x4 | 0x80) || s.type == 4) continue;  // sky, nodraw, flares
        if (sh.surfaceFlags & 0x400 && clear) continue;  // unlit see-through effects: beams, flames, glows, rain, fog
        auto &tris = group[clear];
        auto &colors = groupColors[clear];
        int first = tris.size(), tile = s.lightmap >= 0 && s.lightmap < count ? s.lightmap : count;
        if (s.type == 2) for (auto& v : tessellate(&verts[s.firstVert], s.patchW, s.patchH)) tris.push_back(v);
        else for (int i = 0; i < s.numIndexes; i++) tris.push_back(verts[s.firstVert + idx[s.firstIndex + i]]);
        BoundingBox box{{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
        for (size_t i = first; i < tris.size(); i += 3) {  // raylib draws only the side a triangle winds counter-clockwise
            Vector3 a = toRl(tris[i].xyz), b = toRl(tris[i + 1].xyz), c = toRl(tris[i + 2].xyz);
            if (Vector3DotProduct(Vector3CrossProduct(b - a, c - a), toRl(tris[i].normal)) < 0) std::swap(tris[i + 1], tris[i + 2]);
        }
        for (size_t i = first; i < tris.size(); i++) {
            auto& v = tris[i];
            if (tile == count) v.lm[0] = v.lm[1] = 0.5f;
            v.lm[0] = (tile % cols + v.lm[0]) / cols, v.lm[1] = (tile / cols + v.lm[1]) / cols;
            colors.push_back(shade(v, sh.contents, tile == count));
            if (clear) colors.back().a = 110;
            box.min = Vector3Min(box.min, toRl(v.xyz)), box.max = Vector3Max(box.max, toRl(v.xyz));
        }
        if (!clear) w.parts.push_back({box, first, (int)tris.size()});
    }

    Texture lightmaps = LoadTextureFromImage(atlas);
    SetTextureFilter(lightmaps, TEXTURE_FILTER_BILINEAR);
    Shader shader = LoadShaderFromMemory(kMapVs, kMapFs);
    w.cutLoc = GetShaderLocation(shader, "cut"), w.grayLoc = GetShaderLocation(shader, "gray");
    for (int g = 0; g < 2; g++) {
        auto &tris = group[g];
        auto &colors = groupColors[g];
        Mesh m{};
        m.vertexCount = tris.size(), m.triangleCount = tris.size() / 3;
        m.vertices = (float*)MemAlloc(tris.size() * 12 + 12), m.texcoords = (float*)MemAlloc(tris.size() * 8 + 8);
        m.colors = (unsigned char*)MemAlloc(tris.size() * 4 + 4);
        for (size_t i = 0; i < tris.size(); i++) {
            Vector3 p = toRl(tris[i].xyz);
            std::memcpy(m.vertices + i * 3, &p, 12), std::memcpy(m.texcoords + i * 2, tris[i].lm, 8), std::memcpy(m.colors + i * 4, &colors[i], 4);
        }
        UploadMesh(&m, false);
        w.model[g] = LoadModelFromMesh(m);
        w.model[g].materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = lightmaps;
        w.model[g].materials[0].shader = shader;
    }
    UnloadImage(atlas);
    return w;
}

// Early Quake Live builds used id's internal map names.
const std::map<std::string, std::string> kMapAliases = {{"qzdm6", "campgrounds"}, {"qzdm13", "lostworld"},
    {"qztourney4", "verticalvengeance"}, {"qztourney6", "almostlost"}, {"qztourney7", "furiousheights"},
    {"qztourney9", "houseofdecay"}, {"ztntourney1", "bloodrun"}, {"qzca2", "trinity"},
    {"campgroundsintel", "campgrounds"}, {"bloodrunintel", "bloodrun"}, {"bloodrunblue", "bloodrun"}};

inline std::string trim(std::string s) { s.erase(0, s.find_first_not_of(" \t")); s.erase(s.find_last_not_of(" \t") + 1); return s; }

// "key = value" lines from ~/.config/qlanalysis.cfg, written with defaults on first run.
inline std::map<std::string, std::string> config() {
    std::string home = getenv("HOME"), path = home + "/.config/qlanalysis.cfg";
    if (!std::ifstream(path)) std::ofstream(path) << "quake_live = " << home << "/.local/share/Steam/steamapps/common/Quake Live\n";
    std::map<std::string, std::string> cfg;
    std::ifstream in(path);
    for (std::string l; std::getline(in, l);)
        if (size_t eq = l.find('='); eq != l.npos && l[0] != '#') cfg[trim(l.substr(0, eq))] = trim(l.substr(eq + 1));
    return cfg;
}

inline std::string unzip(const std::string& zip, const std::string& member) {  // one file out of a .pk3
    auto quote = [](std::string s) { for (size_t i = 0; (i = s.find('\'', i)) != s.npos; i += 4) s.replace(i, 1, "'\\''"); return "'" + s + "'"; };
    FILE* p = popen(("unzip -p " + quote(zip) + " " + quote(member)).c_str(), "r");
    std::string out;
    char buf[1 << 16];
    for (size_t n; (n = fread(buf, 1, sizeof buf, p)) > 0;) out.append(buf, n);
    pclose(p);
    return out;
}


// The map a match was played on, under the name Quake Live ships it as, and its .bsp (empty if not found).
inline std::pair<std::string, std::string> mapOf(const std::string& mapname) {
    std::string map = mapname;
    std::transform(map.begin(), map.end(), map.begin(), ::tolower);
    if (kMapAliases.count(map)) map = kMapAliases.at(map);
    return {map, unzip(config()["quake_live"] + "/baseq3/pak00.pk3", "maps/" + map + ".bsp")};
}
