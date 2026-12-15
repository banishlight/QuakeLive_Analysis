# QuakeLive_Analysis
The goal of this project is to design an AI that can coach players on how to improve at playing Quake Live.  I want the AI to analyze the player's gameplay from a number of different perspectives.
- Mechanics
    - Aim
        - Tracking
        - Flick
        - Projectile
    - Movement
        - Bunnyhopping
        - Circle jumps
        - Rocket jumps
        - Plasma boosts
- Game Sense
    - Timings
    - Enemy movement prediction
    - Positioning
    - Weapon selection
    - Pathing

The goal is to then have this tool hook into the game and show the key moments to the player and show the feedback to the player in game.


## Usage
Needs a C++20 compiler and [nlohmann/json](https://github.com/nlohmann/json) (`pacman -S nlohmann-json`).
```
cd parser && make
./qlparse match.dm_91 match.json   # match stats as JSON (to stdout without an output file)
./heatmap match.json match.svg     # top-down map of where each player took damage and died
```
Reads duel demos from protocols 73, 90 and 91.

| Key | Contents |
| ---- | ---- |
| `demo` | file, protocol, map, server, `pov` (the client whose view was recorded), duration |
| `players` | per duelist: frags, deaths, suicides, damage dealt/taken, hits, frags by weapon, pickups. Protocol 90+ demos also carry `server_stats`, the server's own totals including per-weapon hits, shots and damage |
| `frags` | `t`, killer, victim, weapon, `pos` (victim), killer's position |
| `damage` | `t`, attacker, target, amount, `pos` (target), attacker's position |
| `pickups` | `t`, client, item, `pos` |
| `positions` | per client, `[t, x, y, z]` four times a second |

`t` is the match clock in seconds, positions are in map units, and client 1022 is the world (falling, lava).

A demo only shows what the recording player's client was sent, so:
- The opponent's position and pickups are only known while the `pov` player could see them.
- How much damage the `pov` player dealt is only known in protocol 91 demos recorded by a spectator. Otherwise `amount` is `null` and `hits` says how many times they hit.
- Damage counts health and armor removed, without overkill. The server's own totals (`server_stats`) can differ slightly.


## Parsing
The parser is heavily influenced by [this library written in Scala](https://github.com/vincasmiliunas/Quake-Live-Demo-Parser), however after having issues building the project due to its age (uses old Java version etc) I decided to rewrite in C++ in something that is a little more stable.  It seems simpler and more productive to learn how it works and rewrite it rather than fighting with old libraries and maven.

Majority of this is directly from the Uber Tools parsing explanation:
```
Quake demos are sequences of message bundles (let's call them
 packets) that the server sends to the client. It is, in 
 essence, a dump of the client's incoming network stream.
```
The packets are formatted like so:
```
[packet header] [packet data] [packet header] [packet data] ... [EoS packet header]
```
When all the bits of the header are set to 1(int -1), you have received the end of stream header packet.

3 types of headers:

| Header Type | Frequency | Description |
| ---- | ---- | ---- |
| Gamestate | Only sent when a map is loaded (or reloaded) | Baseline Entities + config settings |
| Snapshot | Sent continuously | Delta-encoded entity states + player states |
| Command | Sent irregularly | A command encoded as strings |

