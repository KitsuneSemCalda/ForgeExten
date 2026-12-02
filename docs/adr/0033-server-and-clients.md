# 0033. A server that runs the world, and players that join it over ENet

- Date: 2026-12-02
- Status: approved for the library (the user chose ENet; the rest of the design is mine and reversible), implemented and tested over the loopback. The window of a client was not seen. Nothing was measured over a real network or with many players.
- Builds on [ADR 0027](0027-instances.md) to [ADR 0030](0030-bodies-and-contacts.md) (entities with ids, keys, bodies). Stage 3 of the plan for an action game with many players.

## Context

An action game with many players needs one world that all of them act on. The plan: the server runs the same `Game` as `run`, a client sends keys and draws what the server says. This is the first step: it must work end to end for a handful of players, with a protocol that cannot be broken by what arrives, and it must say what it does not do yet.

## Decision

- **Library.** ENet 1.3.18 (MIT, read in its release), from xrepo. It is behind the xmake option `net` (default on): `xmake f --net=n` builds without the module and without ENet, and `FORGEEXTEN_NET` is defined when it is on. The module lives in `include/net/`, `src/net/`, `tests/net/`.
- **Who joins as what.** The server needs the content to have `register.controls`; each player that joins gets one new entity of that type, made with `Game::spawn` at the position the type starts with, and loses it when the player leaves. A key from a player goes to that player's entity with `Game::press(key, down, entity)`.
- **Protocol** (`net/protocol.hpp`, little-endian, version 1). Reliable, channel 0: `hello` (version and a fingerprint of the content: names of components, fields, entities, machines, states, events and the controls), `welcome` (entity id and tick), `refuse` (wrong version, wrong content or full), `key`. Unreliable and sequenced, channel 1: `snapshot` (tick, and up to 64 pieces of 20 bytes: id, type, state and position). Every decoder checks the kind, the exact size and the range of every number, refuses a position that is not a finite number below a million, and leaves its output as it was when it refuses. Packets that are not ours are counted (`Server::malformed`) and nothing else.
- **What a player is told.** Every 3 ticks (20 Hz) each player gets the entities with a position within 60 meters of its own, the nearest 64 if there are more, itself always. The client keeps only the newest snapshot. No local world, no prediction.
- **Commands.** `ForgeExten serve [--port N] [--public] [--max-players N] [--ticks N] [packages]` (port 7777, this machine only unless `--public`) and `ForgeExten join <host[:port]> [--window] [--ticks N] [packages]`. The client loads the same packages as the server, which is how it knows the models and the camera range; the fingerprint refuses a different game. The window of a client draws the pieces and follows its own entity if the content has a camera; it has no hud.
- **Places.** The server reserves 8 peer places more than `max_players`, because ENet drops a connection it has no place for without a word: with the spare places the server can answer `full`.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| GameNetworkingSockets 1.6.0 (Valve) | Encryption and NAT, but it brings protobuf and OpenSSL into every build and the sanitizer run |
| yojimbo 1.2.5 | Secure connections, but made for about 100 players for each server, below the target of thousands |
| asio and a protocol of our own | Sockets only: connections, reliability, fragmentation and channels would all be written here |
| enet6 | The same library with IPv6; worth it when IPv6 is needed |
| A client with a local `Game` and prediction | The world is deterministic and fixed-step, so it can be done later; it is a project of its own and needs rollback of an ECS |
| Snapshots as deltas | Needs the last state acknowledged by each client; the spike measured 3.3 KB/s a player for deltas against 8.6 for full snapshots, so it is the first thing to do for scale |

## Limits

- **No encryption, login or protection against a flood.** `--public` opens the world to anyone who can reach the port. A peer that does not say hello is dropped after 5 seconds, and a malformed packet is only counted.
- **IPv4 only** (ENet 1.3.18).
- **Interest is a scan.** For each snapshot each player looks through every entity: the work is players times entities. Estimated, not measured: at about 3 ns a check, 1000 players and 6000 entities cost about 18 ms for each round, and 5000 players with 50 000 entities about 750 ms, so it does not scale. **Lifted by [ADR 0034](0034-interest-grid.md)**, which measured 178 ms for the scan at 5000 players and 26 ms for the grid.
- **Whole snapshots** (lifted by [ADR 0035](0035-deltas.md), which sends only what changed), 10 + 20 bytes for each piece, so a player with 50 things near gets about 1 KB at 20 Hz: 20 KB/s (the spike's 8.6 KB/s was for 16-byte pieces). 64 pieces (1290 bytes) fit one packet, so a bigger crowd is cut instead of fragmented.
- **One world, one thread, one process.** The network runs between ticks on the same thread. ENet allocates packets, which the rule of no allocation in the game loop does not cover (the `Game` loop itself does not allocate).
- A player is shown with the engine's position and state of its type: no names, no values (hud) and no model changes other than the state's shade.
- Players start where the type starts: all at the same place. Solid bodies push them apart, otherwise they stack.
- A client that loses a keyup (a lost connection) leaves its entity in the state it was in until it leaves.

## Tested

`tests/net/test_net.cpp`, server and clients in one process over 127.0.0.1: every message round-trips; wrong kinds, sizes, numbers and positions are refused and leave the output alone; 20 000 random buffers break no decoder; the fingerprint is equal for equal games; a server needs controls and a sane limit; a player joins, walks and is seen walking; a different game is refused with the reason; a full server answers `full`; leaving takes the entity; interest by distance with the player always in its own snapshot; a crowd of 200 is cut to 64 with the player kept; junk packets (empty, unknown kind, key before hello, hello on the wrong channel, big) are counted and change nothing. By hand, two processes: `serve` and `join` joined, were told 2 things and left cleanly.

## Revisit when

- the scan over players and entities shows up in a profile, or more than about 1000 players are tried: use the grid for interest and send deltas;
- the game must not trust the player's machine (encryption and login);
- latency is felt: prediction on the client;
- IPv6 or a bigger crowd in one packet is needed.

## Sources

Read on 2026-12-02.

- [ENet](https://github.com/lsalzman/enet), release 1.3.18 (MIT license, read in the release tarball; the headers installed with the xrepo package for the API).
- [Gaffer On Games: Snapshot Interpolation](https://gafferongames.com/post/snapshot_interpolation) and [Snapshot Compression](https://gafferongames.com/post/snapshot_compression/): what a snapshot costs and how to cut it.
- [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets) and [yojimbo](https://github.com/mas-bandwidth/yojimbo): the alternatives (from search results, their dependencies and player counts as those results describe them, not tried here).
