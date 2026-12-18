// Quake Live demo reader (.dm_73, .dm_90, .dm_91).
// Mirrors ioq3 code/qcommon/msg.c and code/client/cl_parse.c; QL field tables from UberDemoTools.
#pragma once
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <istream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

struct Trajectory { int32_t type, time, duration; float base[3], delta[3]; int32_t gravity; };

struct Entity {
    int32_t number, eType, eFlags;
    Trajectory pos, apos;
    int32_t time, time2;
    float origin[3], origin2[3], angles[3], angles2[3];
    int32_t otherEntityNum, otherEntityNum2, groundEntityNum, constantLight, loopSound, modelindex, modelindex2,
        clientNum, frame, solid, event, eventParm, powerups, weapon, legsAnim, torsoAnim, generic1,
        jumpTime, doubleJumped, health, armor, location;
};

struct Player {
    int32_t commandTime, pm_type, bobCycle, pm_flags, pm_time;
    float origin[3], velocity[3];
    int32_t weaponTime, gravity, speed, delta_angles[3], groundEntityNum, legsTimer, legsAnim, torsoTimer,
        torsoAnim, movementDir;
    float grapplePoint[3];
    int32_t eFlags, eventSequence, events[2], eventParms[2], externalEvent, externalEventParm, clientNum, weapon,
        weaponstate;
    float viewangles[3];
    int32_t viewheight, damageEvent, damageYaw, damagePitch, damageCount, generic1, loopSound, jumppad_ent;
    int32_t stats[16], persistant[16], ammo[16], powerups[16];
    int32_t weaponPrimary, jumpTime, doubleJumped, crouchTime, crouchSlideTime, location, fov,
        forwardmove, rightmove, upmove;
};

struct Snapshot { int32_t serverTime = 0, messageNum = -1; Player ps{}; std::map<int, Entity> ents; };

// A delta-encoded field: byte offset into the state, bit count (0 = float, negative = signed),
// and the protocol range it is sent in.
struct Field { size_t off; int bits, minProto = 0, maxProto = 999; };
#define E(m, ...) Field{offsetof(Entity, m), __VA_ARGS__}
#define P(m, ...) Field{offsetof(Player, m), __VA_ARGS__}

inline const Field kEntityFields[] = {
    E(pos.time, 32), E(pos.base[0], 0), E(pos.base[1], 0), E(pos.delta[0], 0), E(pos.delta[1], 0),
    E(pos.base[2], 0), E(apos.base[1], 0), E(pos.delta[2], 0), E(apos.base[0], 0), E(pos.gravity, 32),
    E(event, 10), E(angles2[1], 0), E(eType, 8), E(torsoAnim, 8), E(eventParm, 8), E(legsAnim, 8),
    E(groundEntityNum, 10), E(pos.type, 8), E(eFlags, 19), E(otherEntityNum, 10), E(weapon, 8),
    E(clientNum, 8), E(angles[1], 0), E(pos.duration, 32), E(apos.type, 8), E(origin[0], 0), E(origin[1], 0),
    E(origin[2], 0), E(solid, 24), E(powerups, 16), E(modelindex, 8), E(otherEntityNum2, 10), E(loopSound, 8),
    E(generic1, 8), E(origin2[2], 0), E(origin2[0], 0), E(origin2[1], 0), E(modelindex2, 8), E(angles[0], 0),
    E(time, 32), E(apos.time, 32), E(apos.duration, 32), E(apos.base[2], 0), E(apos.delta[0], 0),
    E(apos.delta[1], 0), E(apos.delta[2], 0), E(apos.gravity, 32), E(time2, 32), E(angles[2], 0),
    E(angles2[0], 0), E(angles2[2], 0), E(constantLight, 32), E(frame, 16),
    E(jumpTime, 32, 90), E(doubleJumped, 1, 90), E(health, 16, 91), E(armor, 16, 91), E(location, 8, 91),
};

inline const Field kPlayerFields[] = {
    P(commandTime, 32), P(origin[0], 0), P(origin[1], 0), P(bobCycle, 8), P(velocity[0], 0), P(velocity[1], 0),
    P(viewangles[1], 0), P(viewangles[0], 0), P(weaponTime, -16), P(origin[2], 0), P(velocity[2], 0),
    P(legsTimer, 8), P(pm_time, -16), P(eventSequence, 16), P(torsoAnim, 8), P(movementDir, 4), P(events[0], 8),
    P(legsAnim, 8), P(events[1], 8), P(pm_flags, 16, 0, 73), P(pm_flags, 24, 90), P(groundEntityNum, 10),
    P(weaponstate, 4), P(eFlags, 16), P(externalEvent, 10), P(gravity, 16), P(speed, 16), P(delta_angles[1], 16),
    P(externalEventParm, 8), P(viewheight, -8), P(damageEvent, 8), P(damageYaw, 8), P(damagePitch, 8),
    P(damageCount, 8), P(generic1, 8), P(pm_type, 8), P(delta_angles[0], 16), P(delta_angles[2], 16),
    P(torsoTimer, 12), P(eventParms[0], 8), P(eventParms[1], 8), P(clientNum, 8), P(weapon, 5),
    P(weaponPrimary, 8, 91), P(viewangles[2], 0), P(grapplePoint[0], 0), P(grapplePoint[1], 0),
    P(grapplePoint[2], 0), P(jumppad_ent, 10), P(loopSound, 16), P(jumpTime, 32, 90), P(doubleJumped, 1, 90),
    P(crouchTime, 32, 91), P(crouchSlideTime, 32, 91), P(location, 8, 91), P(fov, 8, 91),
    P(forwardmove, 8, 91), P(rightmove, 8, 91), P(upmove, 8, 91),
};
#undef E
#undef P

// id's fixed Huffman tree as (code << 4 | length); codes are sent least significant bit first.
inline const uint16_t kHuffEncode[256] = {
    34, 437, 1159, 1735, 2584, 280, 263, 1014, 341, 839, 1687, 183, 311, 726, 920, 2761,
    599, 1417, 7945, 8073, 7642, 16186, 8890, 12858, 3913, 6362, 2746, 13882, 7866, 1080, 1273, 3400,
    886, 3386, 1097, 11482, 15450, 16282, 12506, 15578, 2377, 6858, 826, 330, 10010, 12042, 8009, 1928,
    631, 3128, 3832, 6521, 1336, 2840, 217, 5657, 121, 3865, 6553, 6426, 4666, 3017, 5193, 7994,
    3320, 1287, 1991, 71, 536, 1304, 2057, 1801, 5081, 1594, 11642, 14106, 6617, 10938, 7290, 13114,
    4809, 2522, 5818, 14010, 7482, 5914, 7738, 9018, 3450, 11450, 5897, 2697, 3193, 4185, 3769, 3464,
    3897, 968, 6841, 6393, 2425, 775, 1048, 5369, 454, 648, 3033, 3145, 2440, 2297, 200, 2872,
    2136, 2248, 1144, 1944, 1431, 1031, 376, 408, 1208, 3608, 2616, 1848, 1784, 1671, 135, 1623,
    502, 663, 1223, 2007, 248, 2104, 24, 2168, 1656, 3704, 1400, 1864, 7353, 7241, 2073, 1241,
    4889, 5690, 6153, 15738, 698, 5210, 1722, 986, 12986, 3994, 3642, 9306, 4794, 794, 16058, 7066,
    4425, 8090, 4922, 714, 11738, 7194, 12762, 7450, 5001, 1562, 11834, 13402, 9914, 3290, 3258, 5338,
    905, 15386, 9178, 15306, 3162, 15050, 15930, 10650, 15674, 8522, 8250, 7114, 10714, 14362, 9786, 2266,
    1352, 4153, 1496, 518, 151, 15482, 12410, 2952, 7961, 8906, 1114, 58, 4570, 7258, 13530, 474,
    9, 15258, 3546, 6170, 4314, 2970, 7386, 14666, 7130, 6474, 14554, 5514, 15322, 3098, 15834, 3978,
    3353, 2329, 2458, 12170, 570, 1818, 11578, 14618, 1175, 8986, 4218, 9754, 8762, 392, 8282, 11290,
    7546, 3850, 11354, 12298, 15642, 14986, 8666, 20491, 90, 13706, 12186, 6794, 11162, 10458, 759, 582,
};

// Indexed by the next 11 stream bits: (length << 8 | symbol).
inline const std::array<uint16_t, 2048> kHuffDecode = [] {
    std::array<uint16_t, 2048> t{};
    for (int s = 0; s < 256; s++)
        for (int len = kHuffEncode[s] & 15, v = kHuffEncode[s] >> 4; v < 2048; v += 1 << len) t[v] = len << 8 | s;
    return t;
}();

struct Msg {
    std::vector<uint8_t> d;  // message bytes plus 8 bytes of zero padding
    size_t bit = 0;

    bool atEnd() const { return (bit >> 3) + 1 >= d.size() - 8; }

    int32_t bits(int n) {
        if ((bit >> 3) > d.size() - 8) throw std::runtime_error("read past end of message");
        bool sign = n < 0;
        n = std::abs(n);
        uint32_t v = 0;
        int raw = n & 7;  // the odd bits are sent uncompressed, whole bytes are Huffman coded
        for (int i = 0; i < raw; i++, bit++) v |= uint32_t(d[bit >> 3] >> (bit & 7) & 1) << i;
        for (int i = raw; i < n; i += 8) {
            uint32_t w;
            std::memcpy(&w, &d[bit >> 3], 4);
            uint16_t e = kHuffDecode[(w >> (bit & 7)) & 0x7FF];
            v |= uint32_t(e & 0xFF) << i;
            bit += e >> 8;
        }
        return sign && n < 32 ? int32_t(v << (32 - n)) >> (32 - n) : int32_t(v);
    }

    int32_t field(int n) {  // floats are sent as 13-bit integers when they are whole numbers
        if (n) return bits(n);
        return bits(1) ? bits(32) : std::bit_cast<int32_t>(float(bits(13) - 4096));
    }

    std::string str() {
        std::string s;
        for (int c; (c = bits(8)) != 0;) s += char(c);
        return s;
    }
};

class Demo {
public:
    int protocol;
    int clientNum = -1;              // the recording client
    std::map<int, std::string> cs;   // config strings
    std::function<void()> onGamestate;
    std::function<void(const std::string&)> onCommand;
    std::function<void(const Snapshot&)> onSnapshot;

    explicit Demo(int protocol) : protocol(protocol) {
        for (auto& f : kEntityFields) if (protocol >= f.minProto && protocol <= f.maxProto) entFields.push_back(f);
        for (auto& f : kPlayerFields) if (protocol >= f.minProto && protocol <= f.maxProto) plrFields.push_back(f);
    }

    void parse(std::istream& in) {
        for (int32_t hdr[2]; in.read((char*)hdr, 8) && hdr[1] != -1;) {  // [sequence][length][data]
            Msg m{std::vector<uint8_t>(hdr[1] + 8)};
            in.read((char*)m.d.data(), hdr[1]);
            m.bits(32);  // reliable acknowledge
            for (int c; !m.atEnd() && (c = m.bits(8)) != SVC_EOF;) {
                if (c == SVC_COMMAND) command(m);
                else if (c == SVC_GAMESTATE) gamestate(m);
                else if (c == SVC_SNAPSHOT) snapshot(m, hdr[0]);
                else if (c != SVC_NOP) throw std::runtime_error("unknown server message " + std::to_string(c));
            }
        }
    }

private:
    enum { SVC_NOP = 1, SVC_GAMESTATE, SVC_CONFIGSTRING, SVC_BASELINE, SVC_COMMAND, SVC_DOWNLOAD, SVC_SNAPSHOT, SVC_EOF };
    std::vector<Field> entFields, plrFields;
    std::map<int, Entity> baselines;
    std::array<Snapshot, 32> snaps;  // recent snapshots by message number, for delta decoding
    int cmdSeq = 0;
    std::string bigCs;

    static void set(void* state, size_t off, int32_t v) { std::memcpy((char*)state + off, &v, 4); }

    bool readEntity(Msg& m, const Entity& from, Entity& to, int num) {  // false = entity removed
        if (m.bits(1)) return false;
        to = from;
        to.number = num;
        if (!m.bits(1)) return true;
        size_t n = m.bits(8);
        if (n > entFields.size()) throw std::runtime_error("bad entity field count");
        for (size_t i = 0; i < n; i++)
            if (m.bits(1)) set(&to, entFields[i].off, m.bits(1) ? m.field(entFields[i].bits) : 0);
        return true;
    }

    void readPlayer(Msg& m, const Player& from, Player& to) {
        to = from;
        size_t n = m.bits(8);
        if (n > plrFields.size()) throw std::runtime_error("bad player field count");
        for (size_t i = 0; i < n; i++) if (m.bits(1)) set(&to, plrFields[i].off, m.field(plrFields[i].bits));
        if (!m.bits(1)) return;
        int32_t* arrays[] = {to.stats, to.persistant, to.ammo, to.powerups};
        for (int a = 0; a < 4; a++)
            if (m.bits(1))
                for (int mask = m.bits(16), i = 0; i < 16; i++)
                    if (mask >> i & 1) arrays[a][i] = m.bits(a == 3 ? 32 : -16);
    }

    void gamestate(Msg& m) {
        cmdSeq = m.bits(32);
        std::map<int, std::string> next;  // kept only if the whole gamestate reads cleanly
        baselines.clear();
        snaps = {};
        for (int c; (c = m.bits(8)) != SVC_EOF;) {
            if (c == SVC_CONFIGSTRING) { int i = m.bits(16); next[i] = m.str(); }
            else if (c == SVC_BASELINE) { int n = m.bits(10); readEntity(m, Entity{}, baselines[n], n); }
            else throw std::runtime_error("bad gamestate");
        }
        clientNum = m.bits(32);
        m.bits(32);  // checksum feed
        cs = std::move(next);
        if (onGamestate) onGamestate();
    }

    void command(Msg& m) {
        int seq = m.bits(32);
        std::string s = m.str();
        if (seq <= cmdSeq) return;  // already seen
        cmdSeq = seq;
        // "cs <index> "<value>"" sets a config string; long ones arrive in pieces as bcs0, bcs1..., bcs2.
        size_t a = s.find('"'), b = s.rfind('"');
        std::string name = s.substr(0, s.find(' ')), value = a < b ? s.substr(a + 1, b - a - 1) : "";
        int idx = name.size() < s.size() ? std::atoi(s.c_str() + name.size()) : 0;
        if (name == "cs") cs[idx] = value;
        else if (name == "bcs0") bigCs = value;
        else if (name == "bcs1") bigCs += value;
        else if (name == "bcs2") cs[idx] = bigCs + value;
        if (onCommand) onCommand(s);
    }

    void snapshot(Msg& m, int messageNum) {
        Snapshot s{m.bits(32), messageNum, {}, {}};
        int delta = m.bits(8);
        m.bits(8);  // snap flags
        const Snapshot* old = delta ? &snaps[(messageNum - delta) & 31] : nullptr;
        bool valid = !old || old->messageNum == messageNum - delta;
        if (!valid) old = nullptr;
        for (int n = m.bits(8); n--;) m.bits(8);  // area mask
        readPlayer(m, old ? old->ps : Player{}, s.ps);

        // Entities arrive sorted by number; any not mentioned are unchanged from the old snapshot.
        static const std::map<int, Entity> none;
        auto& prev = old ? old->ents : none;
        auto it = prev.begin();
        for (int n; (n = m.bits(10)) != 1023;) {
            for (; it != prev.end() && it->first < n; ++it) s.ents.insert(*it);
            const Entity& from = it != prev.end() && it->first == n ? (it++)->second : baselines[n];
            if (Entity e; readEntity(m, from, e, n)) s.ents[n] = e;
        }
        s.ents.insert(it, prev.end());
        if (!valid) return;  // delta from a snapshot we never got
        snaps[messageNum & 31] = s;
        if (onSnapshot) onSnapshot(s);
    }
};

// Quake Live numbering (protocol 73+), see UberDemoTools look_up_tables.cpp.
enum { ET_PLAYER = 1, ET_ITEM, ET_MISSILE, ET_EVENTS = 13, EF_DEAD = 1, EV_ITEM_PICKUP = 15, EV_OBITUARY = 58, EV_EVENT_BITS = 0x300, PM_SPECTATOR = 2,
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

inline std::string lookup(const std::vector<std::string>& table, int i) { return i >= 0 && i < (int)table.size() ? table[i] : "unknown"; }

// Value for key in an info string such as "\mapname\toxicity\g_gametype\1".
inline std::string info(const std::string& s, const std::string& key) {
    std::stringstream ss(s.starts_with('\\') ? s.substr(1) : s);
    for (std::string k, v; std::getline(ss, k, '\\') && std::getline(ss, v, '\\');) if (k == key) return v;
    return "";
}

inline std::string stripColors(std::string s) {  // "^1Red^7Name" -> "RedName"
    for (size_t i; (i = s.find('^')) != std::string::npos && i + 1 < s.size();) s.erase(i, 2);
    return s;
}
