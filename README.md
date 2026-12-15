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

