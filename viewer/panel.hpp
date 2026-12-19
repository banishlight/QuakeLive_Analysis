// The info panel: a second window beside the replay, run by the viewer as "viewer --panel <file>". It follows playback
// from "t <ms>" and "p <player> <x y z yaw dead>" lines on stdin and moves the replay by printing "seek <ms>".
#pragma once
#include "bsp.hpp"
#include "link.hpp"
#include "match.hpp"
#include "raylib.h"

const Color kColors[] = {{51, 140, 237, 255}, {235, 120, 50, 255}};  // first and second player
const std::map<std::string, std::pair<Color, const char*>> kItemStyle = {{"red_armor", {{230, 60, 50, 255}, "RA"}},
    {"yellow_armor", {{240, 200, 40, 255}, "YA"}}, {"green_armor", {{90, 200, 80, 255}, "GA"}},
    {"mega_health", {{60, 140, 240, 255}, "MH"}}, {"quad", {{150, 90, 240, 255}, "Quad"}}, {"rocket_launcher", {RAYWHITE, "RL"}},
    {"lightning_gun", {RAYWHITE, "LG"}}, {"railgun", {RAYWHITE, "RG"}}, {"plasma_gun", {RAYWHITE, "PG"}},
    {"grenade_launcher", {RAYWHITE, "GL"}}, {"shotgun", {RAYWHITE, "SG"}}};

inline bool major(int item) { auto n = lookup(kItems, item); return n == "red_armor" || n == "mega_health" || n == "quad"; }
inline bool major(const Event& e) { return e.kind == Event::Pickup && major(e.what); }

inline std::string describe(const Match& m, const Event& e) {  // one line for a kill or pickup
    if (e.kind == Event::Pickup) return nameOf(m, e.who) + " took " + kItemStyle.at(lookup(kItems, e.what)).second;
    if (e.who == e.other || e.who >= MAX_CLIENTS) return nameOf(m, e.other) + " died (" + lookup(kWeapons, e.what) + ")";
    return nameOf(m, e.who) + " killed " + nameOf(m, e.other) + " with " + lookup(kWeapons, e.what);
}

inline bool button(Rectangle r, const char* text, bool on) {  // drawn, and true when clicked
    bool hot = CheckCollisionPointRec(GetMousePosition(), r);
    DrawRectangleRec(r, on ? Color{64, 70, 86, 255} : hot ? Color{48, 52, 64, 255} : Color{40, 43, 54, 255});
    DrawText(text, r.x + (r.width - MeasureText(text, 18)) / 2, r.y + (r.height - 18) / 2, 18, on ? RAYWHITE : LIGHTGRAY);
    return hot && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

// Points spread into a smooth density over the box's x/z extent: faint yellow where few, solid red where most.
inline Color heatColor(float v) { return ColorAlpha(ColorLerp({255, 225, 80, 255}, {220, 30, 30, 255}, v), 0.9f * sqrtf(v)); }

inline Texture heatmap(const std::vector<Vector3>& pts, BoundingBox box, float cell = 24) {
    int w = (box.max.x - box.min.x) / cell + 1, h = (box.max.z - box.min.z) / cell + 1;
    std::vector<float> g(w * h);
    for (auto& p : pts)
        for (int dy = -5; dy <= 5; dy++)
            for (int dx = -5; dx <= 5; dx++)
                if (int x = (p.x - box.min.x) / cell + dx, y = (p.z - box.min.z) / cell + dy; x >= 0 && y >= 0 && x < w && y < h)
                    g[y * w + x] += expf(-(dx * dx + dy * dy) / 8.f);
    float top = *std::max_element(g.begin(), g.end());
    Image img = GenImageColor(w, h, BLANK);
    for (int i = 0; i < w * h; i++)
        if (float v = g[i] / top; v > 0.01f) ImageDrawPixel(&img, i % w, i / w, heatColor(v));
    Texture tex = LoadTextureFromImage(img);
    SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
    UnloadImage(img);
    return tex;
}

// The Map tab: the level from above with north up, cut at a height to see lower floors, under kill, death and item
// markers, a heatmap, and the players where they are now.
struct MapTab {
    const Match& m;
    std::vector<int> players;
    std::set<int> full = fullState(m);
    World world;
    bool ok, show[4] = {true, true, true, true}, dragging = false;  // shown: kills, deaths, items, players
    BoundingBox box;
    float cut;  // height above which the map and events are left out
    int heat = 0, who = 0, points = 0;  // heatmap layer; whose events: both, first, second
    Texture tex{};
    struct Spot { int item; Vector3 pos; std::vector<const Event*> taken; };
    std::vector<Spot> spots;  // where each RA, MH and Quad spawns, and every pickup of it
    std::tuple<int, int, float> made{-1, 0, 0};  // what the heatmap texture shows

    MapTab(const Match& m, const std::vector<int>& players, const std::string& mapname) : m(m), players(players) {
        auto [name, bsp] = mapOf(mapname);
        if (!(ok = bsp.size() >= 144)) return;
        world = loadBsp(bsp);
        box = GetModelBoundingBox(world.model[0]);
        cut = box.max.y;
        for (auto& f : m.frames)
            for (auto& e : f.ents)
                if (e.type == ET_ITEM && major(e.item) && std::none_of(spots.begin(), spots.end(), [&](auto& s) { return s.item == e.item && Vector3Distance(s.pos, toRl(e.pos.base)) < 1; }))
                    spots.push_back({e.item, toRl(e.pos.base), {}});
        for (auto& e : m.events) {  // a pickup belongs to the nearest spawn of its item, or starts one if none is near
            if (!major(e)) continue;
            Spot* best = nullptr;
            for (auto& s : spots)
                if (s.item == e.what && Vector3Distance(s.pos, toRl(e.pos->data())) < (best ? Vector3Distance(best->pos, toRl(e.pos->data())) : 200)) best = &s;
            (best ? best : &spots.emplace_back(Spot{e.what, toRl(e.pos->data()), {}}))->taken.push_back(&e);
        }
    }

    void draw(double t, const std::array<std::optional<std::array<float, 5>>, 2>& live) {
        if (!ok) return (void)DrawText("Map not found: check quake_live in ~/.config/qlanalysis.cfg", 20, 64, 18, GRAY);
        int W = GetScreenWidth(), H = GetScreenHeight(), top = 196;
        Vector2 mouse = GetMousePosition();
        auto mine = [&](int c) { return who == 0 || players[who - 1] == c; };
        auto visible = [&](const Pos& p) { return p && (*p)[2] - 24 <= cut; };  // feet below the cut
        auto colorOf = [&](int c) { auto i = std::find(players.begin(), players.end(), c) - players.begin(); return i < 2 ? kColors[i] : LIGHTGRAY; };

        if (mouse.y > top) cut = Clamp(cut + GetMouseWheelMove() * 48, box.min.y, box.max.y);
        Rectangle bar{80, 160, W - 100.f, 30};
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, bar)) dragging = true;
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) dragging = false;
        if (dragging) cut = Lerp(box.min.y, box.max.y, Clamp((mouse.x - bar.x) / bar.width, 0, 1));

        if (std::tuple{heat, who, cut} != made) {
            made = {heat, who, cut};
            UnloadTexture(tex), tex = {};
            std::vector<Vector3> pts;
            auto add = [&](const Pos& p) { if (visible(p)) pts.push_back(toRl(p->data())); };
            for (int c : players) {
                if (!mine(c)) continue;
                if (auto it = m.positions.find(c); heat == 1 && it != m.positions.end())
                    for (auto& q : it->second) add(std::array{(float)q[1], (float)q[2], (float)q[3]});
                for (auto& e : m.events)  // kills where the killer stood, deaths where they fell, hits where they were hit
                    add(heat == 2 && e.kind == Event::Kill && e.who == c && e.other != c ? e.whoPos
                      : heat == 3 && e.kind == Event::Kill && e.other == c ? e.pos
                      : heat == 4 && e.kind == Event::Damage && e.other == c && (e.hits == 0) == (bool)full.count(c) ? e.pos : Pos{});
            }
            points = pts.size();
            if (heat && points) tex = heatmap(pts, box);
        }

        // Fit the map into the area under the toolbar.
        float s = std::max((box.max.x - box.min.x) / W, (box.max.z - box.min.z) / (H - top)) * 1.05f;
        Vector3 c = (box.min + box.max) / 2;
        c.z -= top / 2.f * s;
        Camera3D cam{{c.x, box.max.y + 100, c.z}, {c.x, box.min.y - 100, c.z}, {0, 0, -1}, H * s, CAMERA_ORTHOGRAPHIC};
        BeginMode3D(cam);
        world.draw(cut, 1);
        EndMode3D();
        auto screen = [&](const float* quake) { return GetWorldToScreen(toRl(quake), cam); };
        if (tex.id) {
            Vector2 a = GetWorldToScreen(box.min, cam), b = GetWorldToScreen(box.min + Vector3{tex.width * 24.f, 0, tex.height * 24.f}, cam);
            DrawTexturePro(tex, {0, 0, (float)tex.width, (float)tex.height}, {a.x, a.y, b.x - a.x, b.y - a.y}, {}, 0, WHITE);
        }

        std::string tip;  // what the mouse is over, and where a click moves the replay
        int jump = 0;
        auto hit = [&](Vector2 q, const std::string& text, int time) { if (mouse.y > top && Vector2Distance(mouse, q) < 9) tip = text, jump = time - 3000; };
        auto about = [&](const Event& e) { int s = std::max(0, (int)e.t); return TextFormat("%d:%02d  %s", s / 60, s % 60, describe(m, e).c_str()); };
        for (auto& e : m.events) {
            if (show[0] && e.kind == Event::Kill && e.who != e.other && mine(e.who) && visible(e.whoPos)) {  // a dot where the killer stood
                Vector2 q = screen(e.whoPos->data());
                DrawCircleV(q, 7, BLACK), DrawCircleV(q, 5, colorOf(e.who)), hit(q, about(e), e.time);
            }
            if (show[1] && e.kind == Event::Kill && mine(e.other) && visible(e.pos)) {  // a cross where the victim fell
                Vector2 q = screen(e.pos->data());
                for (float w : {6.f, 3.f}) for (float d : {-1.f, 1.f})
                    DrawLineEx(q + Vector2{-6, -6 * d}, q + Vector2{6, 6 * d}, w, w > 3 ? BLACK : colorOf(e.other));
                hit(q, about(e), e.time);
            }
        }
        for (auto& s : spots) {  // the item and how often it was taken, underlined in each taker's colour by share
            if (!show[2] || s.pos.y - 24 > cut) continue;
            auto [col, name] = kItemStyle.at(lookup(kItems, s.item));
            std::vector<const Event*> taken;
            for (auto* e : s.taken) if (mine(e->who)) taken.push_back(e);
            const char* text = TextFormat("%s %d", name, (int)taken.size());
            Vector2 q = GetWorldToScreen(s.pos, cam);
            float w = MeasureText(text, 14) + 8, x = q.x - w / 2;
            DrawRectangleV({x, q.y - 9}, {w, 18}, {20, 22, 28, 255}), DrawText(text, x + 4, q.y - 7, 14, col);
            std::string who = name;
            for (size_t p = 0; p < players.size(); p++) {
                int n = std::count_if(taken.begin(), taken.end(), [&](auto* e) { return e->who == players[p]; });
                DrawRectangleV({x, q.y + 6}, {w * n / std::max<size_t>(taken.size(), 1), 3}, kColors[p]), x += w * n / std::max<size_t>(taken.size(), 1);
                if (mine(players[p])) who += TextFormat("   %s %d", nameOf(m, players[p]).c_str(), n);
            }
            auto next = std::find_if(taken.begin(), taken.end(), [&](auto* e) { return e->time - 3000 > t + 100; });
            if (!taken.empty()) hit(q, who + "   (click: next pickup)", (next == taken.end() ? taken[0] : *next)->time);
        }
        for (size_t p = 0; p < players.size(); p++)
            if (show[3] && live[p] && mine(players[p])) {  // a ring with a line the way they face; faded above the cut
                auto [x, y, z, yaw, dead] = *live[p];
                Vector2 q = GetWorldToScreen({x, y, z}, cam), d = GetWorldToScreen(Vector3{x, y, z} + Vector3{cosf(yaw * DEG2RAD), 0, -sinf(yaw * DEG2RAD)} * 90, cam);
                Color col = dead ? GRAY : y - 24 > cut ? Fade(kColors[p], 0.4f) : kColors[p];
                DrawLineEx(q, d, 3, col), DrawCircleV(q, 10, WHITE), DrawCircleV(q, 8, col);
                DrawText(nameOf(m, players[p]).c_str(), q.x + 13, q.y - 8, 18, RAYWHITE);
            }

        DrawRectangle(0, H - 52, W, 52, {24, 26, 32, 220});  // coverage and heatmap key along the bottom
        for (size_t p = 0, x = 12; p < players.size(); p++) {
            std::string line = nameOf(m, players[p]) + (full.count(players[p]) ? ": all positions" : ": only when near the recorder");
            DrawText(line.c_str(), x, H - 46, 16, kColors[p]), x += MeasureText(line.c_str(), 16) + 24;
        }
        if (heat) {
            for (int i = 0; i < 100; i++) DrawRectangle(12 + i, H - 22, 1, 12, heatColor(i / 99.f));
            DrawText(TextFormat("few to most    %d points", points), 120, H - 24, 16, LIGHTGRAY);
        } else DrawText("hover a marker for details, click to jump there", 12, H - 24, 16, GRAY);

        DrawRectangle(0, 44, W, top - 44, {32, 35, 44, 255});  // toolbar
        const char *shows[] = {"Kills", "Deaths", "Items", "Players"}, *heats[] = {"Off", "Time", "Kills", "Deaths", "Hits taken"};
        int y = 52;
        for (auto label : {"Show", "Heatmap", "Player", "Height"}) DrawText(label, 12, (y += 36) - 30, 16, GRAY);
        for (int i = 0; i < 4; i++) if (button({80.f + 112 * i, 52, 104, 30}, shows[i], show[i])) show[i] = !show[i];
        for (int i = 0; i < 5; i++) if (button({80.f + 112 * i, 88, 104, 30}, heats[i], heat == i)) heat = i;
        for (int i = 0; i <= (int)players.size(); i++) {
            if (button({80.f + 168 * i, 124, 160, 30}, i ? nameOf(m, players[i - 1]).c_str() : "Both", who == i)) who = i;
            if (i) DrawRectangle(80 + 168 * i, 151, 160, 3, kColors[i - 1]);
        }
        DrawRectangle(bar.x, bar.y + 13, bar.width, 4, {64, 70, 86, 255});
        DrawCircle(bar.x + bar.width * (cut - box.min.y) / (box.max.y - box.min.y), bar.y + 15, 8, RAYWHITE);

        if (!tip.empty()) {  // tooltip, and a click jumps the replay to 3 s before
            float w = MeasureText(tip.c_str(), 18) + 16, left = Clamp(mouse.x - w / 2, 0, W - w);
            DrawRectangle(left, mouse.y - 40, w, 28, {20, 22, 28, 235}), DrawText(tip.c_str(), left + 8, mouse.y - 35, 18, RAYWHITE);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) printf("seek %d\n", jump), fflush(stdout);
        }
    }
};

inline int runPanel(const std::string& path) {
    Match m;
    try { m = loadMatch(path); } catch (const std::exception& e) { return std::cerr << e.what() << "\n", 1; }
    auto players = duelists(m);
    auto stats = totals(m);
    auto server = serverStats(m.scores);
    auto full = fullState(m);
    auto other = [&](int c) { return players.size() > 1 && players[0] == c ? players[1] : players[0]; };
    // Damage a player took is known from their own state, or from a spectator's view of their health.
    auto takenKnown = [&](int c) {
        return full.count(c) || std::any_of(m.events.begin(), m.events.end(), [&](const Event& e) { return e.kind == Event::Damage && e.other == c && e.hits && e.amount >= 0; });
    };

    std::vector<std::array<std::string, 3>> rows;  // label, then each player's value
    auto row = [&](std::string label, auto value) {
        std::array<std::string, 3> r{label};
        for (size_t p = 0; p < players.size(); p++) r[p + 1] = value(players[p]);
        if (r[1] != "-" || r[2] != "-") rows.push_back(r);
    };
    auto num = [](int n) { return std::to_string(n); };
    row("Score", [&](int c) { return num(stats[c].frags - stats[c].suicides); });
    row("Kills", [&](int c) { return num(stats[c].frags); });
    row("Deaths", [&](int c) { return num(stats[c].deaths); });
    row("Suicides", [&](int c) { return num(stats[c].suicides); });
    row("Damage dealt", [&](int c) { return takenKnown(other(c)) ? num(stats[c].damage_dealt) : "unknown"; });
    row("Damage taken", [&](int c) { return takenKnown(c) ? num(stats[c].damage_taken) : "unknown"; });
    for (auto [item, label] : {std::pair{"red_armor", "Red armor"}, {"yellow_armor", "Yellow armor"}, {"green_armor", "Green armor"}, {"mega_health", "Mega health"}})
        row(label, [&](int c) { return num(stats[c].pickups[item]) + (full.count(c) ? "" : "+"); });  // + : only those seen
    rows.push_back({"Accuracy", "", ""});
    for (auto [w, label] : {std::pair{2, "Machinegun"}, {3, "Shotgun"}, {4, "Grenade launcher"}, {5, "Rocket launcher"},
                            {6, "Lightning gun"}, {7, "Railgun"}, {8, "Plasma gun"}, {14, "Heavy machinegun"}})
        row(label, [&](int c) -> std::string {
            auto pct = [](int h, int s) { return TextFormat("%d%%  (%d/%d)", (int)std::lround(100.0 * h / s), h, s); };
            if (server.count(c) && server[c][21 + (w - 1) * 5]) return pct(server[c][20 + (w - 1) * 5], server[c][21 + (w - 1) * 5]);
            if (auto& f = m.fire[c][w]; f[0]) return std::string("~") + pct(f[1], f[0]);
            return "-";
        });

    SetTraceLogLevel(LOG_WARNING);  // raylib logs to stdout, which is the viewer's pipe
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(640, 900, ("Info - " + path.substr(path.rfind('/') + 1)).c_str());
    rlSetClipPlanes(2, 30000);
    MapTab map(m, players, info(m.cs[0], "mapname"));
    std::array<std::optional<std::array<float, 5>>, 2> live;  // each player now, from the viewer
    fcntl(0, F_SETFL, O_NONBLOCK);
    std::string buf;
    bool open = true;
    double t = 0;
    int tab = 0;
    float scroll = 0;
    const char* tabs[] = {"Stats", "Map", "Aim", "Game sense"};
    while (open && !WindowShouldClose()) {
        for (auto& l : readLines(0, buf, open)) {
            std::array<float, 5> v;
            int i, n = sscanf(l.c_str(), "p %d %f %f %f %f %f", &i, &v[0], &v[1], &v[2], &v[3], &v[4]);
            if (l.starts_with("t ")) t = std::atof(l.c_str() + 2);
            if (n >= 1 && i >= 0 && i < 2) live[i] = n == 6 ? std::optional(v) : std::nullopt;
        }
        Vector2 mouse = GetMousePosition();
        bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && mouse.y > 44;
        scroll = std::min(0.f, scroll + GetMouseWheelMove() * 40);
        BeginDrawing();
        ClearBackground({24, 26, 32, 255});
        float y = 64 + scroll;
        if (tab == 0) {
            for (size_t p = 0; p < players.size(); p++) DrawText(nameOf(m, players[p]).c_str(), 240 + 190 * p, y, 20, kColors[p]);
            for (auto& r : rows) {
                y += 28;
                bool section = r[1].empty() && r[2].empty();
                DrawText(r[0].c_str(), section ? 20 : 30, y + (section ? 10 : 0), 20, section ? RAYWHITE : LIGHTGRAY);
                for (int p = 1; p < 3; p++) DrawText(r[p].c_str(), 240 + 190 * (p - 1), y, 20, RAYWHITE);
                if (section) y += 10;
            }
            DrawText("~ estimated from ammo spent   + only pickups the demo saw", 30, y += 34, 16, GRAY);
            DrawText("Kills (click to jump there)", 20, y += 40, 20, RAYWHITE);
            const Event* last = nullptr;  // the latest kill at the replay's time
            for (auto& e : m.events) if (e.kind == Event::Kill && e.time <= t) last = &e;
            for (auto& e : m.events) {
                if (e.kind != Event::Kill) continue;
                Rectangle line{20, y += 26, 600, 24};
                if (CheckCollisionPointRec(mouse, line)) {
                    DrawRectangleRec(line, {44, 48, 58, 255});
                    if (click) printf("seek %d\n", e.time - 3000), fflush(stdout);
                }
                int s = std::max(0, (int)e.t), k = std::find(players.begin(), players.end(), e.who) - players.begin();
                DrawText(TextFormat("%s %2d:%02d   %s", &e == last ? ">" : " ", s / 60, s % 60, describe(m, e).c_str()),
                    24, y + 2, 20, k < 2 && e.who != e.other ? kColors[k] : LIGHTGRAY);
            }
        } else if (tab == 1) map.draw(t, live);
        else DrawText("Not built yet.", 20, y, 20, GRAY);

        DrawRectangle(0, 0, GetScreenWidth(), 44, {32, 35, 44, 255});
        for (int i = 0; i < 4; i++) if (button({10.f + 150 * i, 7, 140, 30}, tabs[i], tab == i)) tab = i, scroll = 0;
        EndDrawing();
    }
    CloseWindow();
    return 0;
}
