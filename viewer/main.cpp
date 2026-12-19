// viewer: plays a Quake Live duel demo inside its map, as the base for drawing analysis on top.
// Usage: viewer <demo.dm_73|.dm_90|.dm_91|match.qlm>. The Quake Live folder is set in ~/.config/qlanalysis.cfg.
#include "bsp.hpp"
#include "match.hpp"
#include "panel.hpp"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <iostream>

struct Pose { Vector3 origin; float pitch, yaw; };
struct Seen { Pose pose; const Player* ps; bool dead; };  // ps: the player's full state, when this frame has it

Vector3 at(const Trajectory& tr, double t) {  // where a missile is at time t (ms)
    float dt = tr.type == 2 || tr.type == 5 ? (t - tr.time) / 1000 : 0, p[3];  // TR_LINEAR, TR_GRAVITY
    for (int i = 0; i < 3; i++) p[i] = tr.base[i] + tr.delta[i] * dt;
    if (tr.type == 5) p[2] -= 0.5f * (tr.gravity ? tr.gravity : 800) * dt * dt;
    return toRl(p);
}

Pose lerp(Pose p, Pose q, float a) {
    if (Vector3Distance(p.origin, q.origin) > 200) return a < 0.5f ? p : q;  // teleported or respawned
    auto angle = [&](float x, float y) { return x + (fmodf(y - x + 540.f, 360.f) - 180.f) * a; };
    return {Vector3Lerp(p.origin, q.origin, a), angle(p.pitch, q.pitch), angle(p.yaw, q.yaw)};
}

Vector3 forward(Pose p) {
    float pitch = p.pitch * DEG2RAD, yaw = p.yaw * DEG2RAD, q[3] = {cosf(pitch) * cosf(yaw), cosf(pitch) * sinf(yaw), -sinf(pitch)};
    return toRl(q);
}

// Client c in frame f: from their own state if the frame has it, else as another player saw them.
std::optional<Seen> find(const Frame& f, int c) {
    if (auto it = f.ps.find(c); it != f.ps.end())
        return Seen{{toRl(it->second.origin), it->second.viewangles[0], it->second.viewangles[1]}, &it->second, it->second.stats[STAT_HEALTH] <= 0};
    for (auto& e : f.ents)
        if (e.type == ET_PLAYER && e.num == c) return Seen{{toRl(e.pos.base), e.pitch, e.yaw}, nullptr, (e.flags & EF_DEAD) != 0};
    return {};
}

// A player is their bounding capsule plus a line from the eyes to where the crosshair meets the map.
void drawPlayer(Pose p, Color c, bool dead, const World& world) {
    DrawCapsule(p.origin + Vector3{0, -9, 0}, p.origin + Vector3{0, 17, 0}, 15, 4, 8, dead ? Fade(GRAY, 0.5f) : c);
    if (dead) return;
    Vector3 eye = p.origin + Vector3{0, 26, 0}, dir = forward(p);
    RayCollision hit = world.trace({eye, dir});
    Vector3 end = hit.hit ? hit.point : eye + dir * 4000;
    DrawLine3D(eye, end, c);
    DrawSphere(end, 4, c);
}

void freeFly(Camera3D& cam, float dt) {  // hold right mouse to look, WASD to move, Q/E down/up, shift faster
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) DisableCursor();
    if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT)) EnableCursor();
    float v = dt * (IsKeyDown(KEY_LEFT_SHIFT) ? 2000 : 600);
    Vector2 look = IsMouseButtonDown(MOUSE_BUTTON_RIGHT) ? GetMouseDelta() * 0.15f : Vector2{};
    UpdateCameraPro(&cam, {(IsKeyDown(KEY_W) - IsKeyDown(KEY_S)) * v, (IsKeyDown(KEY_D) - IsKeyDown(KEY_A)) * v,
        (IsKeyDown(KEY_E) - IsKeyDown(KEY_Q)) * v}, {look.x, look.y, 0}, 0);
}

int main(int argc, char** argv) {
    if (argc < 2) return std::cerr << "usage: viewer <demo.dm_73|.dm_90|.dm_91|match.qlm>\n", 1;
    if (argc > 2 && std::string(argv[1]) == "--panel") return runPanel(argv[2]);
    std::string path = argv[1];
    Match match;
    try { match = loadMatch(path); } catch (const std::exception& e) { return std::cerr << e.what() << "\n", 1; }
    auto& frames = match.frames;
    std::vector<int> players = duelists(match);
    if (frames.size() < 2 || players.empty()) return std::cerr << "no players in " << path << "\n", 1;

    auto [map, bsp] = mapOf(info(match.cs[0], "mapname"));
    if (bsp.size() < 144) return std::cerr << "map " << map << " not found: check quake_live in ~/.config/qlanalysis.cfg\n", 1;

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT);
    InitWindow(1600, 900, ("QL viewer - " + path.substr(path.rfind('/') + 1)).c_str());
    rlSetClipPlanes(2, 30000);  // maps are a few thousand units across
    World world = loadBsp(bsp);

    auto colorOf = [&](int c) { auto it = std::find(players.begin(), players.end(), c); return it == players.end() ? LIGHTGRAY : kColors[it - players.begin()]; };
    std::vector<int> kills;  // when each kill happened, to jump between
    for (auto& e : match.events) if (e.kind == Event::Kill) kills.push_back(e.time);

    double t0 = frames.front().time, t1 = frames.back().time, t = t0, speed = 1;
    bool playing = true, scrubbing = false;
    int mode = 0, follow = 0;  // camera mode, and which player it follows
    Pose me{};
    const char* modes[] = {"eyes", "chase", "free", "top"};
    Camera3D cam{}, chase{};
    Child panel;  // the info window
    while (!WindowShouldClose()) {
        int W = GetScreenWidth(), H = GetScreenHeight();
        float dt = GetFrameTime();
        if (IsKeyPressed(KEY_SPACE)) playing = !playing;
        t += 5000 * (IsKeyPressed(KEY_RIGHT) - IsKeyPressed(KEY_LEFT));
        speed *= IsKeyPressed(KEY_UP) ? 2 : IsKeyPressed(KEY_DOWN) ? 0.5 : 1;
        if (IsKeyPressed(KEY_RIGHT_BRACKET))  // 3 s before the next or previous kill
            for (int k : kills) if (k - 3000 > t + 100) { t = k - 3000; break; }
        if (IsKeyPressed(KEY_LEFT_BRACKET))
            for (auto k = kills.rbegin(); k != kills.rend(); ++k) if (*k - 3000 < t - 100) { t = *k - 3000; break; }
        if (IsKeyPressed(KEY_I)) panel.running() ? panel.stop() : panel.start({"--panel", path});
        if (panel.running()) for (auto& l : panel.receive()) if (l.starts_with("seek ")) t = std::atof(l.c_str() + 5);
        if (IsKeyPressed(KEY_TAB)) follow = (follow + 1) % players.size();
        for (int k = 0; k < 4; k++) if (IsKeyPressed(KEY_ONE + k)) { mode = k; if (k == 2) cam = chase; }
        Vector2 mouse = GetMousePosition();
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && mouse.y > H - 24) scrubbing = true;
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) scrubbing = false;
        if (scrubbing) t = t0 + (t1 - t0) * mouse.x / W;
        else if (playing) t += dt * 1000 * speed;
        t = Clamp(t, t0, t1);

        size_t i = std::upper_bound(frames.begin(), frames.end(), t, [](double t, const Frame& f) { return t < f.time; }) - frames.begin();
        const Frame &f0 = frames[i ? i - 1 : 0], &f1 = frames[std::min(i, frames.size() - 1)];
        float a = f1.time > f0.time ? (t - f0.time) / (f1.time - f0.time) : 0;
        std::vector<std::optional<Seen>> now;  // each player at time t, if the demos have them
        for (int c : players) {
            auto s0 = find(f0, c), s1 = find(f1, c);
            if (s0 && s1) s0->pose = lerp(s0->pose, s1->pose, a);
            now.push_back(s0);
        }
        if (panel.running()) {  // the time, and where each player is ("-" when out of view)
            std::string msg = TextFormat("t %d\n", (int)t);
            for (size_t p = 0; p < now.size(); p++)
                msg += now[p] ? TextFormat("p %d %.0f %.0f %.0f %.0f %d\n", (int)p, now[p]->pose.origin.x, now[p]->pose.origin.y,
                    now[p]->pose.origin.z, now[p]->pose.yaw, now[p]->dead) : TextFormat("p %d -\n", (int)p);
            msg.pop_back(), panel.send(msg);
        }
        if (now[follow]) me = now[follow]->pose;  // the camera stays where they were last seen
        const Player* ps = now[follow] ? now[follow]->ps : nullptr;
        Vector3 eye = me.origin + Vector3{0, ps ? (float)ps->viewheight : 26, 0}, dir = forward(me);
        Vector3 back = Vector3Normalize(Vector3{-dir.x, 0, -dir.z} * 180 + Vector3{0, 70, 0});  // behind and above, short of walls
        RayCollision wall = world.trace({eye, back});
        chase = {eye + back * (wall.hit ? std::min(wall.distance - 8, 193.f) : 193), eye, {0, 1, 0}, 75, CAMERA_PERSPECTIVE};
        float fov = ps && ps->fov >= 80 && ps->fov <= 140 ? ps->fov : 110;  // horizontal at 4:3, as Quake measures it
        if (mode == 0) cam = {eye, eye + dir, {0, 1, 0}, 2 * atanf(tanf(fov * DEG2RAD / 2) * 0.75f) * RAD2DEG, CAMERA_PERSPECTIVE};
        if (mode == 1) cam = chase;
        if (mode == 2) freeFly(cam, dt);
        if (mode == 3) cam = {me.origin + Vector3{0, 4000, 0}, me.origin, {0, 0, -1}, 2500, CAMERA_ORTHOGRAPHIC};

        BeginDrawing();
        ClearBackground({24, 26, 32, 255});
        BeginMode3D(cam);
        world.draw(mode == 3 ? me.origin.y + 64 : 1e9);  // the top view cuts above the head
        for (size_t p = 0; p < players.size(); p++)
            if (now[p] && (mode != 0 || (int)p != follow)) drawPlayer(now[p]->pose, kColors[p], now[p]->dead, world);
        for (auto& e : f0.ents) {
            if (e.type == ET_MISSILE)  // rocket, plasma, grenade
                DrawSphere(at(e.pos, t), 6, e.weapon == 5 ? ORANGE : e.weapon == 8 ? SKYBLUE : e.weapon == 4 ? LIME : WHITE);
            if (e.type == ET_ITEM) {
                auto style = kItemStyle.find(lookup(kItems, e.item));
                DrawCube(toRl(e.pos.base), 14, 14, 14, style != kItemStyle.end() ? style->second.first : DARKGRAY);
            }
        }
        EndMode3D();

        auto label = [&](Vector3 p, const char* text, Color c) {  // text over a point in front of the camera
            if (Vector3DotProduct(p - cam.position, cam.target - cam.position) <= 0 && mode != 3) return;
            Vector2 s = GetWorldToScreen(p, cam);
            DrawText(text, s.x - MeasureText(text, 16) / 2, s.y - 24, 16, c);
        };
        for (auto& e : f0.ents)
            if (auto style = kItemStyle.find(lookup(kItems, e.item)); e.type == ET_ITEM && style != kItemStyle.end())
                label(toRl(e.pos.base), style->second.second, style->second.first);
        int clock = std::max(0.0, t - f0.start) / 1000;
        DrawText(TextFormat("%s   %s%d:%02d   x%g   %s camera", map.c_str(), f0.warmup ? "warmup " : "", clock / 60, clock % 60,
            speed, modes[mode]), 12, 10, 20, RAYWHITE);
        for (size_t p = 0; p < players.size(); p++) {
            const char* state = !now[p] ? "   (not in view)" : now[p]->ps ? TextFormat("   %d health  %d armor",
                now[p]->ps->stats[STAT_HEALTH], now[p]->ps->stats[STAT_ARMOR]) : "";
            DrawText(TextFormat("%s%s%s", nameOf(match, players[p]).c_str(), state, (int)p == follow ? "   [camera]" : ""), 12, 36 + 24 * p, 20, kColors[p]);
            if (now[p]) label(now[p]->pose.origin + Vector3{0, 40, 0}, nameOf(match, players[p]).c_str(), RAYWHITE);
        }
        DrawText("space play/pause   left/right 5 s   [ ] kills   i info   up/down speed   tab switch player   1 eyes  2 chase  3 free (right mouse + WASD/QE)  4 top",
            12, H - 46, 16, GRAY);
        DrawRectangle(0, H - 24, W, 24, {44, 48, 58, 255});
        auto x = [&](double time) { return float(W * (time - t0) / (t1 - t0)); };
        DrawRectangle(0, H - 24, x(t), 24, {72, 78, 92, 255});
        std::string tip;
        for (auto& e : match.events) {  // kills along the top in the killer's colour, RA/MH/Quad along the bottom in the item's
            if (e.kind == Event::Kill) DrawRectangle(x(e.time) - 1, H - 24, 3, 13, e.who == e.other ? LIGHTGRAY : colorOf(e.who));
            else if (major(e)) DrawRectangle(x(e.time) - 1, H - 10, 2, 10, kItemStyle.at(lookup(kItems, e.what)).first);
            else continue;
            if (mouse.y > H - 24 && fabsf(mouse.x - x(e.time)) <= 3) tip = describe(match, e);
        }
        DrawRectangle(x(t) - 1, H - 28, 2, 28, RAYWHITE);
        if (!tip.empty()) {
            float w = MeasureText(tip.c_str(), 20) + 16, left = Clamp(mouse.x - w / 2, 0, W - w);
            DrawRectangle(left, H - 62, w, 30, {20, 22, 28, 235});
            DrawText(tip.c_str(), left + 8, H - 57, 20, RAYWHITE);
        }
        DrawFPS(W - 90, 10);
        EndDrawing();
    }
    panel.stop();
    CloseWindow();
}
