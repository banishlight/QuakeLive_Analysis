// qlparse: reads a Quake Live duel demo and writes match statistics as JSON.
// Usage: qlparse <demo.dm_73|.dm_90|.dm_91> [out.json]
#include "demo.hpp"
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <sstream>

using json = nlohmann::ordered_json;

// Quake Live numbering (protocol 73+), see UberDemoTools look_up_tables.cpp.
enum { ET_PLAYER = 1, ET_EVENTS = 13, EV_ITEM_PICKUP = 15, EV_OBITUARY = 58, EV_EVENT_BITS = 0x300, PM_SPECTATOR = 2,
       STAT_HEALTH = 0, STAT_ARMOR = 4, PERS_HITS = 1, PERS_SPAWN_COUNT = 4, PERS_ATTACKER = 6,
       CS_PLAYERS = 529, MAX_CLIENTS = 64 };

const std::vector<std::string> kWeapons = {"unknown", "shotgun", "gauntlet", "machinegun", "grenade",
    "grenade_splash", "rocket", "rocket_splash", "plasma", "plasma_splash", "railgun", "lightning", "bfg",
    "bfg_splash", "water", "slime", "lava", "crush", "telefrag", "falling", "suicide", "target_laser",
    "trigger_hurt", "nailgun", "chaingun", "proximity_mine", "kamikaze", "juiced", "grapple", "switch_teams",
    "thaw", "lightning_discharge", "hmg", "railgun_headshot"};

const std::vector<std::string> kItems = {"none", "armor_shard", "yellow_armor", "red_armor", "green_armor",
    "health_5", "health_25", "health_50", "mega_health", "gauntlet", "shotgun", "machinegun", "grenade_launcher",
    "rocket_launcher", "lightning_gun", "railgun", "plasma_gun", "bfg", "grappling_hook", "ammo_shells",
    "ammo_bullets", "ammo_grenades", "ammo_cells", "ammo_lightning", "ammo_rockets", "ammo_slugs", "ammo_bfg",
    "teleporter", "medkit", "quad", "battle_suit", "haste", "invisibility", "regeneration", "flight", "red_flag",
    "blue_flag", "kamikaze", "portal", "invulnerability", "ammo_nails", "ammo_mines", "ammo_belt", "scout",
    "guard", "doubler", "ammo_regen", "neutral_flag", "red_cube", "blue_cube", "nailgun", "proximity_launcher",
    "chaingun", "spawn_armor", "heavy_machinegun", "ammo_hmg", "ammo_pack", "key_silver", "key_gold", "key_master"};

struct Stats {
    int frags = 0, deaths = 0, suicides = 0, damage_dealt = 0, damage_taken = 0, hits = 0;
    std::map<std::string, int> frags_by_weapon, pickups;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Stats, frags, deaths, suicides, damage_dealt, damage_taken, hits, frags_by_weapon, pickups)

std::string lookup(const std::vector<std::string>& table, int i) { return i >= 0 && i < (int)table.size() ? table[i] : "unknown"; }

// Value for key in an info string such as "\mapname\toxicity\g_gametype\1".
std::string info(const std::string& s, const std::string& key) {
    std::stringstream ss(s.starts_with('\\') ? s.substr(1) : s);
    for (std::string k, v; std::getline(ss, k, '\\') && std::getline(ss, v, '\\');) if (k == key) return v;
    return "";
}

std::string stripColors(std::string s) {  // "^1Red^7Name" -> "RedName"
    for (size_t i; (i = s.find('^')) != std::string::npos && i + 1 < s.size();) s.erase(i, 2);
    return s;
}

json pos(const float* p) { return {std::lround(p[0]), std::lround(p[1]), std::lround(p[2])}; }

// Health plus armor lost between snapshots, not counting overkill. Above 100 both tick down by 1 a second,
// which is not damage.
int loss(int health0, int armor0, int health1, int armor1) {
    int d = std::max(health0, 0) + armor0 - std::max(health1, 0) - armor1;
    return d > 2 || (health0 <= 100 && armor0 <= 100) ? std::max(d, 0) : 0;
}

// The server's own totals from the last "scores_duel <count> [<client> <90 values>]..." command (protocol 90+).
json serverStats(const std::string& cmd) {
    const char* weapons[] = {"gauntlet", "machinegun", "shotgun", "grenade_launcher", "rocket_launcher", "lightning_gun",
        "railgun", "plasma_gun", "bfg", "grappling_hook", "nailgun", "proximity_launcher", "chaingun", "heavy_machinegun"};
    std::istringstream in(cmd);
    std::vector<std::string> v;
    for (std::string x; in >> x;) v.push_back(x);
    json out = json::object();
    if (v.size() < 2 || v.size() != 2 + std::stoul(v[1]) * 91) return out;
    for (size_t p = 2; p < v.size(); p += 91) {
        auto f = [&](int i) { return std::stoi(v[p + 1 + i]); };
        json s = {{"score", f(0)}, {"kills", f(3)}, {"deaths", f(4)}, {"accuracy", f(5)}, {"damage_dealt", f(7)},
                  {"impressives", f(8)}, {"excellents", f(9)}, {"red_armor", f(12)}, {"yellow_armor", f(14)},
                  {"green_armor", f(16)}, {"mega_health", f(18)}, {"weapons", json::object()}};
        for (int w = 0, i = 20; w < 14; w++, i += 5)  // hits, shots, accuracy, damage, kills
            if (f(i + 1)) s["weapons"][weapons[w]] = {{"hits", f(i)}, {"shots", f(i + 1)}, {"damage", f(i + 3)}, {"kills", f(i + 4)}};
        out[v[p]] = s;
    }
    return out;
}

int main(int argc, char** argv) {
    if (argc < 2) return std::cerr << "usage: qlparse <demo> [out.json]\n", 1;
    std::string path = argv[1];
    int protocol = std::atoi(path.substr(path.rfind('_') + 1).c_str());
    std::ifstream in(path, std::ios::binary);
    if (!in || (protocol != 73 && protocol != 90 && protocol != 91))
        return std::cerr << "need a readable .dm_73, .dm_90 or .dm_91 file\n", 1;

    Demo demo(protocol);
    json frags = json::array(), damage = json::array(), pickups = json::array(), positions = json::object();
    std::map<int, std::string> names;  // duelists by client number
    std::map<int, Stats> stats;
    std::map<int, int> lastEvent;      // last event value seen on each player entity
    Snapshot prev;
    int nextSample = 0, followed = -1;
    bool wasActive = false;
    double duration = 0;

    demo.onSnapshot = [&](const Snapshot& s) {
        auto& cs = demo.cs;
        const Player &ps = s.ps, &old = prev.ps;
        double t = (s.serverTime - std::atoi(cs[13].c_str())) / 1000.0;  // seconds since match start
        bool active = info(cs[0], "g_gameState").empty()  // 2008 beta has no game state: the match is the first timelimit
            ? t <= 60 * std::atof(info(cs[0], "timelimit").c_str())
            : info(cs[0], "g_gameState") == "IN_PROGRESS" && cs[14] != "1";  // match on, not intermission
        // Compare with the previous snapshot only if it shows the same player, in the same life, during the match.
        bool continuing = active && wasActive && old.clientNum == ps.clientNum &&
                          old.persistant[PERS_SPAWN_COUNT] == ps.persistant[PERS_SPAWN_COUNT];

        // Where everyone is: the followed player comes from the player state, the rest from entities.
        int pov = ps.clientNum;
        std::map<int, const float*> at = {{pov, ps.origin}};
        for (auto& [n, e] : s.ents) if (e.eType == ET_PLAYER && n < MAX_CLIENTS) at[n] = e.pos.base;
        auto posOf = [&](int c) { return at.count(c) ? pos(at[c]) : json(); };
        int opponent = -1;
        for (int c = 0; c < MAX_CLIENTS; c++)
            if (cs.count(CS_PLAYERS + c) && info(cs[CS_PLAYERS + c], "t") == "0") {  // team 0 = in the duel
                if (active) names[c] = stripColors(info(cs[CS_PLAYERS + c], "n"));
                if (c != pov) opponent = c;
            }
        auto pickup = [&](int c, int item, const float* p) {
            if (!active) return;
            pickups.push_back({{"t", t}, {"client", c}, {"item", lookup(kItems, item)}, {"pos", pos(p)}});
            stats[c].pickups[lookup(kItems, item)]++;
        };

        for (auto& [n, e] : s.ents) {
            bool fresh = !prev.ents.count(n) || std::memcmp(&prev.ents.at(n), &e, sizeof e);
            if (active && fresh && e.eType == ET_EVENTS + EV_OBITUARY) {
                int killer = e.otherEntityNum2, victim = e.otherEntityNum;
                std::string weapon = lookup(kWeapons, e.eventParm);
                frags.push_back({{"t", t}, {"killer", killer}, {"victim", victim}, {"weapon", weapon},
                    {"pos", pos(e.pos.base)}, {"killer_pos", posOf(killer)}});
                if (killer == victim || killer >= MAX_CLIENTS) stats[victim].suicides++;  // self or world
                else stats[victim].deaths++, stats[killer].frags++, stats[killer].frags_by_weapon[weapon]++;
            }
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
            continuing && amount > 0 && (ps.pm_type != PM_SPECTATOR || old.pm_type == PM_SPECTATOR)) {  // leaving is not damage
            int attacker = ps.persistant[PERS_ATTACKER];
            damage.push_back({{"t", t}, {"attacker", attacker}, {"target", pov}, {"amount", amount},
                {"pos", posOf(pov)}, {"attacker_pos", posOf(attacker)}});
            if (attacker != pov && attacker < MAX_CLIENTS)
                stats[pov].damage_taken += amount, stats[attacker].damage_dealt += amount;
        }

        // Damage the followed player dealt: their hit counter says when. Only protocol 91 demos recorded
        // by a spectator carry the opponent's health and armor, so only there do we know how much.
        if (int hits = ps.persistant[PERS_HITS] - old.persistant[PERS_HITS]; continuing && hits > 0) {
            json amount;
            if (protocol >= 91 && demo.clientNum != pov && s.ents.count(opponent) && prev.ents.count(opponent)) {
                const Entity &a = prev.ents.at(opponent), &b = s.ents.at(opponent);
                amount = loss(int16_t(a.health), a.armor, int16_t(b.health), b.armor);
                stats[pov].damage_dealt += amount.get<int>(), stats[opponent].damage_taken += amount.get<int>();
            }
            damage.push_back({{"t", t}, {"attacker", pov}, {"target", opponent}, {"amount", amount}, {"hits", hits},
                {"pos", posOf(opponent)}, {"attacker_pos", posOf(pov)}});
            stats[pov].hits += hits;
        }

        if (active && s.serverTime >= nextSample) {  // positions four times a second
            nextSample = s.serverTime + 250;
            for (auto& [c, p] : at)
                if (names.count(c)) positions[std::to_string(c)].push_back({t, std::lround(p[0]), std::lround(p[1]), std::lround(p[2])});
        }
        if (active) duration = t, followed = pov;
        wasActive = active;
        prev = s;
    };
    std::string scores;
    demo.onCommand = [&](const std::string& c) { if (c.starts_with("scores_duel ")) scores = c; };

    try {
        demo.parse(in);
    } catch (const std::exception& e) {
        std::cerr << "warning: stopped early: " << e.what() << "\n";
    }
    if (demo.cs[0].empty()) return std::cerr << "no gamestate: demo is damaged\n", 1;
    if (info(demo.cs[0], "g_gametype") != "1") return std::cerr << "not a duel demo (g_gametype " << info(demo.cs[0], "g_gametype") << ")\n", 1;

    json players = json::array(), official = serverStats(scores);
    for (auto& [c, n] : names) {
        json p = {{"client", c}, {"name", n}};
        p.update(json(stats[c]));
        if (official.contains(std::to_string(c))) p["server_stats"] = official[std::to_string(c)];
        players.push_back(p);
    }
    json out = {
        {"demo", {{"file", path}, {"protocol", protocol}, {"map", info(demo.cs[0], "mapname")},
                  {"server", stripColors(info(demo.cs[0], "sv_hostname"))}, {"pov", followed}, {"duration", duration}}},
        {"players", players}, {"frags", frags}, {"damage", damage}, {"pickups", pickups}, {"positions", positions}};
    std::string text = out.dump(1, '\t', false, json::error_handler_t::replace) + "\n";
    if (argc > 2) std::ofstream(argv[2]) << text;
    else std::cout << text;
}
