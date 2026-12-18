// A duel as its demos recorded it, on the server's clock: snapshots for replaying, and the events found in them for
// statistics, markers and analysis. Demos of one game by each player merge into one record that holds both players'
// full state. A .qlm file names the demos of one game, one "demo = <path>" line each.
#pragma once
#include "demo.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <set>
#include <utility>

using Pos = std::optional<std::array<float, 3>>;  // empty when the demo doesn't show where

struct Ent { int num, type, item, weapon, flags; Trajectory pos; float pitch, yaw; };  // a player, item or missile as seen
struct Frame {
    int time, start;           // server time, and when the match (or warmup) began
    bool warmup;
    std::map<int, Player> ps;  // full state of each player who recorded or was followed, by client
    std::vector<Ent> ents;
};

// Kill: who killed other with weapon what, at pos. Damage: who hurt other at pos by amount (-1: unknown); hits counts
// the attacker's hits, 0 when the amount came from the target's own state. Pickup: who took item what at pos.
struct Event { enum Kind { Kill, Damage, Pickup } kind; int time = 0; double t = 0; int who, other, what, amount, hits; Pos pos, whoPos; };

struct Match {
    std::map<int, std::string> cs, names;      // config strings, and the duelists by client
    std::vector<Frame> frames;
    std::vector<Event> events;                 // during the match only, in time order
    std::map<int, std::vector<std::array<double, 4>>> positions;  // each duelist four times a second: t, x, y, z
    int protocol = 0, followed = -1;           // whose state the demo held last
    double duration = 0;                       // seconds of match recorded
    std::string scores;                        // the server's last "scores_duel" command
    std::map<int, std::map<int, std::array<int, 2>>> fire;  // shots and hits by client and weapon, for players whose state we have
};

// Weapons in Quake Live's order (weapon number - 1), as the server's totals list them.
const std::vector<std::string> kWeaponNames = {"gauntlet", "machinegun", "shotgun", "grenade_launcher", "rocket_launcher",
    "lightning_gun", "railgun", "plasma_gun", "bfg", "grappling_hook", "nailgun", "proximity_launcher", "chaingun", "heavy_machinegun"};

// The server's own totals from "scores_duel <count> [<client> <90 values>]..." (protocol 90+): 90 values by client.
// Values 20 on are 5 per weapon of kWeaponNames: hits, shots, accuracy, damage, kills.
inline std::map<int, std::vector<int>> serverStats(const std::string& cmd) {
    std::istringstream in(cmd);
    std::vector<std::string> v;
    for (std::string x; in >> x;) v.push_back(x);
    std::map<int, std::vector<int>> out;
    if (v.size() < 2 || v.size() != 2 + std::stoul(v[1]) * 91) return out;
    for (size_t p = 2; p < v.size(); p += 91)
        for (int i = 0; i < 90; i++) out[std::stoi(v[p])].push_back(std::stoi(v[p + 1 + i]));
    return out;
}

struct Stats {
    int frags = 0, deaths = 0, suicides = 0, damage_dealt = 0, damage_taken = 0, hits = 0;
    std::map<std::string, int> frags_by_weapon, pickups;
};

inline std::map<int, Stats> totals(const Match& m) {  // by client
    std::map<int, Stats> s;
    for (auto& e : m.events) {
        if (e.kind == Event::Kill && (e.who == e.other || e.who >= MAX_CLIENTS)) s[e.other].suicides++;  // self or world
        else if (e.kind == Event::Kill) s[e.other].deaths++, s[e.who].frags++, s[e.who].frags_by_weapon[lookup(kWeapons, e.what)]++;
        if (e.kind == Event::Pickup) s[e.who].pickups[lookup(kItems, e.what)]++;
        if (e.kind != Event::Damage) continue;
        s[e.who].hits += e.hits;
        if (e.amount >= 0 && e.who != e.other && e.who < MAX_CLIENTS) s[e.other].damage_taken += e.amount, s[e.who].damage_dealt += e.amount;
    }
    return s;
}

inline std::set<int> fullState(const Match& m) {  // players whose own state the record holds
    std::set<int> full;
    for (auto& f : m.frames) for (auto& [c, p] : f.ps) full.insert(c);
    return full;
}

inline std::vector<int> duelists(const Match& m) {  // the two clients in the most frames, most first
    std::map<int, int> count;
    for (auto& f : m.frames) {
        for (auto& [c, p] : f.ps) count[c]++;
        for (auto& e : f.ents) if (e.type == ET_PLAYER) count[e.num]++;
    }
    std::vector<int> players;
    for (auto& [c, n] : count) players.push_back(c);
    std::sort(players.begin(), players.end(), [&](int x, int y) { return count[x] > count[y]; });
    players.resize(std::min<size_t>(players.size(), 2));
    return players;
}

inline std::string nameOf(const Match& m, int c) {
    auto it = m.cs.find(CS_PLAYERS + c);
    return it == m.cs.end() ? "" : stripColors(info(it->second, "n"));
}

// Health plus armor lost between snapshots, not counting overkill. Above 100 both tick down by 1 a second, which is not damage.
inline int loss(int health0, int armor0, int health1, int armor1) {
    int d = std::max(health0, 0) + armor0 - std::max(health1, 0) - armor1;
    return d > 2 || (health0 <= 100 && armor0 <= 100) ? std::max(d, 0) : 0;
}

inline Match loadDemo(const std::string& path) {
    int protocol = std::atoi(path.substr(path.rfind('_') + 1).c_str());
    std::ifstream in(path, std::ios::binary);
    if (!in || (protocol != 73 && protocol != 90 && protocol != 91)) throw std::runtime_error("cannot read " + path);
    Demo demo(protocol);
    Match m;
    m.protocol = protocol;
    Snapshot prev;
    std::map<int, int> lastEvent;  // last event value seen on each player entity
    int nextSample = 0;
    bool wasActive = false;

    demo.onSnapshot = [&](const Snapshot& s) {
        auto& cs = demo.cs;
        const Player &ps = s.ps, &old = prev.ps;
        double t = (s.serverTime - std::atoi(cs[13].c_str())) / 1000.0;  // seconds since match start
        std::string state = info(cs[0], "g_gameState");
        bool active = state.empty() ? t <= 60 * std::atof(info(cs[0], "timelimit").c_str())  // 2008 beta: the first timelimit
                                    : state == "IN_PROGRESS" && cs[14] != "1";               // match on, not intermission
        // Compare with the previous snapshot only if it shows the same player, in the same life, during the match.
        bool continuing = active && wasActive && old.clientNum == ps.clientNum &&
                          old.persistant[PERS_SPAWN_COUNT] == ps.persistant[PERS_SPAWN_COUNT];

        // Where everyone is: the followed player comes from the player state, the rest from entities.
        int pov = ps.clientNum, opponent = -1;
        std::map<int, const float*> at = {{pov, ps.origin}};
        for (auto& [n, e] : s.ents) if (e.eType == ET_PLAYER && n < MAX_CLIENTS) at[n] = e.pos.base;
        auto P = [](const float* p) -> Pos { return std::array{p[0], p[1], p[2]}; };
        auto where = [&](int c) { return at.count(c) ? P(at[c]) : Pos{}; };
        for (int c = 0; c < MAX_CLIENTS; c++)
            if (cs.count(CS_PLAYERS + c) && info(cs[CS_PLAYERS + c], "t") == "0") {  // team 0 = in the duel
                if (active) m.names[c] = stripColors(info(cs[CS_PLAYERS + c], "n"));
                if (c != pov) opponent = c;
            }
        auto add = [&](Event e) { e.time = s.serverTime, e.t = t; m.events.push_back(e); };
        auto pickup = [&](int c, int item, const float* p) { if (active) add({Event::Pickup, 0, 0, c, -1, item, 0, 0, P(p), {}}); };

        for (auto& [n, e] : s.ents) {
            bool fresh = !prev.ents.count(n) || std::memcmp(&prev.ents.at(n), &e, sizeof e);
            if (active && fresh && e.eType == ET_EVENTS + EV_OBITUARY)
                add({Event::Kill, 0, 0, e.otherEntityNum2, e.otherEntityNum, e.eventParm, 0, 0, P(e.pos.base), where(e.otherEntityNum2)});
            if (e.eType == ET_PLAYER && n < MAX_CLIENTS && std::exchange(lastEvent[n], e.event) != e.event &&
                (e.event & ~EV_EVENT_BITS) == EV_ITEM_PICKUP)
                pickup(n, e.eventParm, e.pos.base);
        }
        // The followed player's own pickups: predicted events when they recorded the demo, external when spectated.
        for (int i = std::max(old.eventSequence, ps.eventSequence - 2); continuing && i < ps.eventSequence; i++)
            if ((ps.events[i & 1] & ~EV_EVENT_BITS) == EV_ITEM_PICKUP) pickup(pov, ps.eventParms[i & 1], ps.origin);
        if (continuing && ps.externalEvent != old.externalEvent && (ps.externalEvent & ~EV_EVENT_BITS) == EV_ITEM_PICKUP)
            pickup(pov, ps.externalEventParm, ps.origin);

        // Damage the followed player took, and who caused it.
        if (int amount = loss(old.stats[STAT_HEALTH], old.stats[STAT_ARMOR], ps.stats[STAT_HEALTH], ps.stats[STAT_ARMOR]);
            continuing && amount > 0 && (ps.pm_type != PM_SPECTATOR || old.pm_type == PM_SPECTATOR))  // leaving is not damage
            add({Event::Damage, 0, 0, ps.persistant[PERS_ATTACKER], pov, 0, amount, 0, where(pov), where(ps.persistant[PERS_ATTACKER])});

        // Damage the followed player dealt: their hit counter says when. Only protocol 91 demos recorded by a spectator
        // carry the opponent's health and armor, so only there do we know how much.
        int hits = ps.persistant[PERS_HITS] - old.persistant[PERS_HITS], w = ps.weapon;
        if (continuing && w > 0 && w < 16 && ps.pm_type != PM_SPECTATOR) {  // shots by ammo spent, hits on the weapon in hand
            if (old.weapon == w && old.ammo[w] > ps.ammo[w]) m.fire[pov][w][0] += old.ammo[w] - ps.ammo[w];
            m.fire[pov][w][1] += std::max(hits, 0);
        }
        if (continuing && hits > 0) {
            int amount = -1;
            if (protocol >= 91 && demo.clientNum != pov && s.ents.count(opponent) && prev.ents.count(opponent)) {
                const Entity &a = prev.ents.at(opponent), &b = s.ents.at(opponent);
                amount = loss(int16_t(a.health), a.armor, int16_t(b.health), b.armor);
            }
            add({Event::Damage, 0, 0, pov, opponent, 0, amount, hits, where(opponent), where(pov)});
        }

        if (active && s.serverTime >= nextSample) {  // positions four times a second
            nextSample = s.serverTime + 250;
            for (auto& [c, p] : at) if (m.names.count(c)) m.positions[c].push_back({t, p[0], p[1], p[2]});
        }
        if (active) m.duration = t, m.followed = pov;
        wasActive = active;
        prev = s;

        if (!m.frames.empty() && s.serverTime <= m.frames.back().time) return;  // replay frames
        Frame f{s.serverTime, std::atoi(cs[13].c_str()), state == "PRE_GAME" || state == "COUNT_DOWN", {}, {}};
        if (ps.pm_type != PM_SPECTATOR) f.ps[pov] = ps;  // a free-flying spectator is nobody
        for (auto& [n, e] : s.ents)
            if (e.eType == ET_PLAYER || e.eType == ET_ITEM || e.eType == ET_MISSILE)
                f.ents.push_back({n, e.eType, e.modelindex, e.weapon, e.eFlags, e.pos, e.apos.base[0], e.apos.base[1]});
        m.frames.push_back(std::move(f));
    };
    demo.onCommand = [&](const std::string& c) { if (c.starts_with("scores_duel ")) m.scores = c; };
    try { demo.parse(in); } catch (const std::exception& e) { std::cerr << path << ": stopped early: " << e.what() << "\n"; }
    m.cs = demo.cs;
    return m;
}

// The latest snapshot at time t, if it is under 200 ms old.
inline const Frame* latest(const std::vector<Frame>& v, int t) {
    auto it = std::upper_bound(v.begin(), v.end(), t, [](int t, const Frame& f) { return t < f.time; });
    return it != v.begin() && t - (it - 1)->time < 200 ? &*(it - 1) : nullptr;
}

// Two records of the same game on one clock. A player's own state wins over how the other demo saw them.
inline Match merge(Match a, Match b) {
    if (a.frames.empty() || b.frames.empty()) throw std::runtime_error("a demo has no snapshots");
    int from = std::max(a.frames.front().time, b.frames.front().time), to = std::min(a.frames.back().time, b.frames.back().time);
    const Frame *x = latest(a.frames, (from + to) / 2), *y = latest(b.frames, (from + to) / 2);
    if (info(a.cs[0], "mapname") != info(b.cs[0], "mapname") || from >= to || !x || !y || x->start != y->start)
        throw std::runtime_error("demos are not of the same game");
    std::vector<int> times;
    for (auto* m : {&a, &b}) for (auto& f : m->frames) times.push_back(f.time);
    std::sort(times.begin(), times.end());
    times.erase(std::unique(times.begin(), times.end()), times.end());
    Match out = a;
    out.frames.clear();
    for (int t : times) {
        const Frame *fa = latest(a.frames, t), *fb = latest(b.frames, t);
        if (!fa && !fb) continue;
        Frame f = fa ? *fa : *fb;
        f.time = t;
        if (fa && fb) {
            f.ps.insert(fb->ps.begin(), fb->ps.end());
            for (auto& e : fb->ents)
                if (std::none_of(f.ents.begin(), f.ents.end(), [&](const Ent& o) { return o.num == e.num; })) f.ents.push_back(e);
        }
        std::erase_if(f.ents, [&](const Ent& e) { return e.type == ET_PLAYER && f.ps.count(e.num); });
        out.frames.push_back(std::move(f));
    }

    // Events both demos saw count once. Damage now measured from its target's own state no longer needs the attacker's guess.
    auto window = [](const Event& e) { return e.kind == Event::Pickup ? 500 : 100; };  // ms; demos see pickups a little apart
    auto same = [&](const Event& e, const Event& o) {
        return e.kind == o.kind && e.who == o.who && e.other == o.other && e.what == o.what && e.hits == o.hits &&
               (e.kind != Event::Damage || e.hits || e.amount == o.amount) && std::abs(e.time - o.time) <= window(e);
    };
    std::vector<bool> matched(a.events.size());  // each event of a stands for at most one of b
    for (auto& e : b.events) {
        auto it = std::lower_bound(a.events.begin(), a.events.end(), e.time - window(e), [](const Event& o, int t) { return o.time < t; });
        for (; it != a.events.end() && it->time <= e.time + window(e); ++it)
            if (!matched[it - a.events.begin()] && same(e, *it)) break;
        if (it == a.events.end() || it->time > e.time + window(e)) out.events.push_back(e);
        else matched[it - a.events.begin()] = true;
    }
    std::stable_sort(out.events.begin(), out.events.end(), [](const Event& e, const Event& o) { return e.time < o.time; });
    std::set<int> full = fullState(out);
    for (auto& [c, f] : b.fire) if (!out.fire.count(c)) out.fire[c] = f;
    for (auto& e : out.events) if (e.kind == Event::Damage && e.hits && full.count(e.other)) e.amount = -1;
    for (auto& [c, p] : b.positions) if (p.size() > out.positions[c].size()) out.positions[c] = p;
    out.names.insert(b.names.begin(), b.names.end());
    out.duration = std::max(a.duration, b.duration);
    if (out.scores.empty()) out.scores = b.scores;
    return out;
}

// A demo, or a .qlm naming demos of one game (paths relative to it), merged.
inline Match loadMatch(const std::string& path) {
    if (!path.ends_with(".qlm")) return loadDemo(path);
    std::ifstream in(path);
    std::optional<Match> m;
    for (std::string l; std::getline(in, l);)
        if (l.starts_with("demo = ")) {
            Match d = loadDemo((std::filesystem::path(path).parent_path() / l.substr(7)).string());
            m = m ? merge(std::move(*m), std::move(d)) : std::move(d);
        }
    if (!m) throw std::runtime_error(path + " names no demos");
    return std::move(*m);
}
