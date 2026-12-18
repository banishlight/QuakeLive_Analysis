// qlparse: reads a Quake Live duel demo (or a .qlm of merged demos) and writes match statistics and events as JSON.
// Usage: qlparse <demo.dm_73|.dm_90|.dm_91|match.qlm> [out.json]
#include "match.hpp"
#include <nlohmann/json.hpp>
#include <sstream>

using json = nlohmann::ordered_json;

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Stats, frags, deaths, suicides, damage_dealt, damage_taken, hits, frags_by_weapon, pickups)

json pos(const Pos& p) { return p ? json{std::lround((*p)[0]), std::lround((*p)[1]), std::lround((*p)[2])} : json(); }

// The server's own totals, as JSON.
json serverJson(const std::string& cmd) {
    json out = json::object();
    for (auto& [c, f] : serverStats(cmd)) {
        json s = {{"score", f[0]}, {"kills", f[3]}, {"deaths", f[4]}, {"accuracy", f[5]}, {"damage_dealt", f[7]},
                  {"impressives", f[8]}, {"excellents", f[9]}, {"red_armor", f[12]}, {"yellow_armor", f[14]},
                  {"green_armor", f[16]}, {"mega_health", f[18]}, {"weapons", json::object()}};
        for (int w = 0, i = 20; w < 14; w++, i += 5)
            if (f[i + 1]) s["weapons"][kWeaponNames[w]] = {{"hits", f[i]}, {"shots", f[i + 1]}, {"damage", f[i + 3]}, {"kills", f[i + 4]}};
        out[std::to_string(c)] = s;
    }
    return out;
}

int main(int argc, char** argv) {
    if (argc < 2) return std::cerr << "usage: qlparse <demo|match.qlm> [out.json]\n", 1;
    std::string path = argv[1];
    Match m;
    try { m = loadMatch(path); } catch (const std::exception& e) { return std::cerr << e.what() << "\n", 1; }
    if (m.cs[0].empty()) return std::cerr << "no gamestate: demo is damaged\n", 1;
    if (info(m.cs[0], "g_gametype") != "1") return std::cerr << "not a duel demo (g_gametype " << info(m.cs[0], "g_gametype") << ")\n", 1;

    std::map<int, Stats> stats = totals(m);
    json frags = json::array(), damage = json::array(), pickups = json::array(), positions = json::object();
    for (auto& e : m.events) {
        if (e.kind == Event::Kill) {
            frags.push_back({{"t", e.t}, {"killer", e.who}, {"victim", e.other}, {"weapon", lookup(kWeapons, e.what)},
                {"pos", pos(e.pos)}, {"killer_pos", pos(e.whoPos)}});
        }
        if (e.kind == Event::Pickup) {
            pickups.push_back({{"t", e.t}, {"client", e.who}, {"item", lookup(kItems, e.what)}, {"pos", pos(e.pos)}});
        }
        if (e.kind != Event::Damage) continue;
        json d = {{"t", e.t}, {"attacker", e.who}, {"target", e.other}, {"amount", e.amount < 0 ? json() : json(e.amount)}};
        if (e.hits) d["hits"] = e.hits;
        d["pos"] = pos(e.pos), d["attacker_pos"] = pos(e.whoPos);
        damage.push_back(d);
    }
    for (auto& [c, samples] : m.positions)
        for (auto& [t, x, y, z] : samples) positions[std::to_string(c)].push_back({t, std::lround(x), std::lround(y), std::lround(z)});

    json players = json::array(), official = serverJson(m.scores);
    for (auto& [c, n] : m.names) {
        json p = {{"client", c}, {"name", n}};
        p.update(json(stats[c]));
        if (official.contains(std::to_string(c))) p["server_stats"] = official[std::to_string(c)];
        players.push_back(p);
    }
    json out = {
        {"demo", {{"file", path}, {"protocol", m.protocol}, {"map", info(m.cs[0], "mapname")},
                  {"server", stripColors(info(m.cs[0], "sv_hostname"))}, {"pov", m.followed}, {"duration", m.duration}}},
        {"players", players}, {"frags", frags}, {"damage", damage}, {"pickups", pickups}, {"positions", positions}};
    std::string text = out.dump(1, '\t', false, json::error_handler_t::replace) + "\n";
    if (argc > 2) std::ofstream(argv[2]) << text;
    else std::cout << text;
}
