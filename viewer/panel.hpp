// The info panel: a second window beside the replay, run by the viewer as "viewer --panel <file>". It follows playback
// from "t <ms>" lines on stdin and moves the replay by printing "seek <ms>".
#pragma once
#include "link.hpp"
#include "match.hpp"
#include "raylib.h"

const Color kColors[] = {{51, 140, 237, 255}, {235, 120, 50, 255}};  // first and second player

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
    fcntl(0, F_SETFL, O_NONBLOCK);
    std::string buf;
    bool open = true;
    double t = 0;
    int tab = 0;
    float scroll = 0;
    const char* tabs[] = {"Stats", "Heatmaps", "Aim", "Game sense"};
    while (open && !WindowShouldClose()) {
        for (auto& l : readLines(0, buf, open)) if (l.starts_with("t ")) t = std::atof(l.c_str() + 2);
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
                std::string what = e.who == e.other || e.who >= MAX_CLIENTS ? nameOf(m, e.other) + " died"
                                                                           : nameOf(m, e.who) + " killed " + nameOf(m, e.other);
                DrawText(TextFormat("%s %2d:%02d   %s  (%s)", &e == last ? ">" : " ", s / 60, s % 60, what.c_str(),
                    lookup(kWeapons, e.what).c_str()), 24, y + 2, 20, k < 2 && e.who != e.other ? kColors[k] : LIGHTGRAY);
            }
        } else DrawText(tab == 1 ? "Heatmaps come in the next step." : "Not built yet.", 20, y, 20, GRAY);

        DrawRectangle(0, 0, GetScreenWidth(), 44, {32, 35, 44, 255});
        for (int i = 0; i < 4; i++) {
            Rectangle r{10.f + 150 * i, 7, 140, 30};
            bool hot = CheckCollisionPointRec(mouse, r);
            if (hot && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) tab = i, scroll = 0;
            DrawRectangleRec(r, tab == i ? Color{64, 70, 86, 255} : hot ? Color{48, 52, 64, 255} : Color{32, 35, 44, 255});
            DrawText(tabs[i], r.x + (140 - MeasureText(tabs[i], 20)) / 2, 12, 20, tab == i ? RAYWHITE : LIGHTGRAY);
        }
        EndDrawing();
    }
    CloseWindow();
    return 0;
}
