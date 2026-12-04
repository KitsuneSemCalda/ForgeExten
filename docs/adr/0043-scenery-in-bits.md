# 0043. Scenery as bits

- Date: 2026-12-03
- Status: the user chose B and then A. B is implemented ([ADR 0044](0044-a-grid-for-fixed-bodies.md)). The user approved the design of A; its first stage, A1 (content, runtime, save), is implemented, tested and measured. A2 (drawing) and A3 (network) are implemented and tested.
- Part of [ADR 0041](0041-continuous-floors.md).

## Context

The user proposed bit operations as the map of what is in the world, in place of keeping thousands of entities in memory. Most of the 100 million entities of ADR 0041 act, so this does not shrink that target. It is about scenery: trees, rocks and walls, which today can only be entities.

## Measured

i5-1135G7, release, one run of each (best of 3 times 20 ticks). A square of 4472 m; the rocks are solid fixed bodies in the middle of 2 m cells, spawned in random order.

| movers | rock entities | memory of the world | ms per tick |
| ---: | ---: | ---: | ---: |
| 10 000 | 0 | 3 MB | 0.8 |
| 10 000 | 1 000 000 | 133 MB | 240 |
| 100 000 | 0 | 17 MB | 9.8 |
| 100 000 | 1 000 000 | 154 MB | 246 |

Prototype of the same million rocks as one bit for each cell: **610 KB**; testing 10 000 movers against it took 0.28 ms and 100 000 took 2.95 ms. It agreed with a search over every rock for 50 movers.

The prototype only finds overlaps. It does not push, tell contacts, or run inside the engine.

A fixed body costs every tick because `resolve_bodies` puts every body in the grid again and checks fixed against fixed.

## Options

| Option | Memory | Tick | Changes |
| --- | --- | --- | --- |
| A. Layers of scenery, one bit for each cell | about 1 bit a cell | only what movers look at | Lua API, save, protocol, drawing |
| B. Keep entities; put fixed bodies in a grid of their own, rebuilt only when one changes | as today | much less (not measured) | engine only |
| C. Do nothing | as today | 240 ms for a million rocks | none |

**Proposed: B first, then A.** B helps every game that exists with no change to its content. A is what makes a floor's scenery fit: at 2 m cells, 10 000 km² is 2.5 billion cells, about 312 MB for each layer.

## A, in outline

- A **scenery type** has a look, a radius and a cell size, and no machine and no fields.
- Where it is comes from the scene: filled by density and seed, so every process and client makes the same bits, and only what changed is saved and sent.
- A piece of scenery that is touched or aimed at **becomes** an entity of a type the content names; its bit is cleared. It can go back to a bit when the content says so.
- One piece for each cell of a layer, at its middle, with an offset taken from the cell's number so that it does not look like a grid.
- Rules and events that reach every entity do not reach scenery.

## A1, as built

Approved by the user: `register.scenery`, a piece turns only when a contact asks for it, and `settle` gives it back.

Two things differ from the outline below:

- A piece that turns does not push in that tick. A push would part the two, and the contact would never be told.
- The save format keeps its version: the part for scenery is written only by content that has scenery, so older saves still load. The fingerprint covers the types and layers.

Also: `becomes` needs a body at least as large as the piece; only moving bodies meet scenery; an entity the host destroys leaves its cell empty; an entity handed to another zone forgets its cell; saving reads every cell of every layer.

Measured (same machine and load as above, one run), a million pieces on 2 m cells:

| movers | without scenery | with scenery | with entities, after ADR 0044 |
| ---: | ---: | ---: | ---: |
| 10 000 | 0.8 ms, 3 MB | 1.2 ms, 4 MB | 15.3 ms, 145 MB |
| 100 000 | 10.3 ms, 20 MB | 14.3 ms, 21 MB | 50.9 ms, 175 MB |

A save took 18 and 29 ms, nearly all of it for the movers' own bytes.

Tested in `tests/runtime/test_scenery.cpp`: same seed same layer, each piece inside its cell, pushing, turning, settling and destroying, a save restored and cut at every length, and the boot errors. Not tested: scenery with zones or, at that stage, a server.

## A2, as built

`render::append_scenery` adds to what the window draws the pieces within twice the camera's range in x and z, or, without a camera, from the start of each layer, which then widens the frame. A piece is its model, or a cube as wide as the piece. At most 65 536 pieces and 4 194 304 cells looked at, each frame; past that the rest is left out, by rows, which would show as a cut edge. Without a window nothing changes.

Seen once in an offscreen picture of a 40 m layer. Not checked: a real window, a layer much larger than the view (whether twice the range covers all that is on screen), the time a frame takes with tens of thousands of pieces.

## A3, as built

Protocol version 3, two reliable messages from the server: `layer` (scene and index: it is in the world) and `chunk` (scene, index, chunk and 1024 bits, 137 bytes). A layer is cut in chunks of 32 by 32 cells. Each chunk counts the changes of its cells; one that never changed is never sent. At each turn of a player the server sends at most 8 chunks near it (within the interest radius) whose count it was not told, after looking at no more than 4096. The client makes the layers from its own content and draws them.

At this stage a whole chunk was sent for one changed cell; see "Only the changed cells" below. The server remembers 256 changed chunks per player, reserved at boot (about 3 KB a place). More than 256 changed chunks near one player would be sent over and over, 8 a turn: many layers or very small cells could get there.

Tested in `tests/net/test_scenery_net.cpp` over loopback: the messages and every truncation, chunks at the edge of a layer, a client near, one that joins later, and one that walks to a far change. Not tested: a real network, zones.

### Measured under load

`xmake run load PLAYERS 27500 [off|still|cut]` ([ADR 0042](0042-load-generator.md)): i5-1135G7, release, loopback, two runs of each. `still` has a layer of trees (2 m cells, one in five) that nothing touches. In `cut` every player has a body, the 500 or 1000 that walk fell the trees they meet, and each tree grows back after about 2 s. Mean milliseconds of the 16.7 ms tick:

| players | mode | tick | send | all | ticks/s | chunks sent a second | their payload |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1000 | off | 3.4 | 4.1 to 4.8 | 8.1 to 8.8 | 60 | 0 | 0 |
| 1000 | still | 4.3 to 4.4 | 4.2 | 9.1 to 9.2 | 60 | 0 | 0 |
| 1000 | cut | 4.8 to 5.1 | 5.3 to 5.4 | 10.8 to 11.2 | 60 | 21 000 | 2.9 MB/s |
| 2000 | off | 3.2 | 8.0 | 12.8 | 60 | 0 | 0 |
| 2000 | cut | 5.3 to 5.4 | 12.7 to 12.8 | 20.6 to 20.9 | 48 | 61 000 | 8.3 MB/s |

- A layer that does not change costs the server about 1 ms of looking, by 28 500 moving bodies, and no traffic.
- **Whole chunks were expensive when cells change often.** With 1000 players there were about 400 changes of cells a second and 21 000 chunks sent: their payload (2.9 MB/s) is more than that of all snapshots (2.1 MB/s). Headers and the acknowledgements of reliable packets are not counted.
- **2000 players no longer fit** with this much felling: 48 ticks a second. The first reading, that sending the chunks was the cause, was wrong: see below.

`cut` also adds a body to every player and the entities of the felled trees, so its whole difference is not the telling of chunks; how much is was not separated. The load is heavy on purpose: half of the players felling trees without stopping.

## Only the changed cells

The user chose this over two others, after a prototype of each in a copy (2000 players, mode `cut`, two runs; bytes of all that ENet sent, on loopback):

| variant | all traffic | ticks/s |
| --- | ---: | ---: |
| whole chunk, as above | 14.5 MB/s | 42 to 45 |
| a chunk to a player at most once a second | 7.2 MB/s | 55 to 57 |
| only the changed cells | 6.9 MB/s | 53 to 54 |
| no chunk sent, but still read | 5.3 MB/s | 44 to 48 |

Not sending did not give the ticks back; not reading did. The cost was `read_chunk`, which tested the 1024 cells one at a time, more than the sending.

**Decision (implemented, tested, measured).** Protocol version 4. A message `cells`: scene, index, chunk, a count from 1 to 8 and that many 16-bit changes (the cell in the chunk, and a bit for whether it has a piece): 10 + 2n bytes. `Scenery` keeps, for each chunk, the cells of its last 8 changes: 16 bytes beside 128 of bits, reserved with the layer, and no history per player. A player that was told of a chunk and missed at most 8 changes gets those cells; otherwise the whole chunk. `read_chunk` copies a row of 32 cells at a time. `Server::Stats::chunk_bytes` was added.

Measured with the implementation, same load:

| players | chunk messages a second | their payload | before | ticks/s |
| ---: | ---: | ---: | ---: | --- |
| 1000 | 21 000 | 0.27 MB/s | 2.9 MB/s | 60 (two runs) |
| 2000 | 59 000 to 75 000 | 0.75 to 0.96 MB/s | 8.3 MB/s | 46, 57, 58, 58, 60, 60 (six runs) |

With 2000 players the mean tick is 16 to 22 ms against a budget of 16.7: **still at the edge**, with about half of the ticks over it in the better runs, and the spread between runs is large. Without scenery it is 13 to 14 ms. How much of the difference is the bodies and stumps of the mode `cut` was not separated.

Alternatives: the limit of once a second, which needs no new format and could be added on top; chunks of 16 by 16, not measured. Minecraft also has a message of changed blocks apart from the one with a whole chunk ([azalea, a reimplementation](https://azalea.matdoes.dev/src/azalea_protocol/packets/game/c_section_blocks_update.rs.html), read as a search summary).

The messages are counted, not their ENet headers (6 bytes a reliable message, 8 an acknowledgement).

**Revisit when** many changes of one chunk between two turns of a player become common (more than 8 sends it whole), or the traffic of scenery is again a large part of the whole.

## Design of A

**Content.** A scenery type (look, radius, cell size, solid) and, in a scene, layers of it over a rectangle with a density and a seed.

**Where a piece is.** Cell (cx, cz) holds one when an integer hash of (seed, cx, cz) is under the density. Its offset in the cell comes from the same hash. Integers only, so that every process and client makes the same layer without sending it. At boot each layer becomes one bit for each cell.

**Collision.** Each moving body looks at the cells of each layer around it. A solid piece pushes it and is never pushed.

**Becoming an entity.** Only when the content has a contact between the type of the mover and the scenery type: the bit is cleared and the entity named by `becomes` is created at the end of the tick (as every creation, [ADR 0011](0011-endless-world.md)), so the contact is told from the next tick on, with an id, as between any two bodies. Without such a contact the piece only pushes.

**Going back.** A state of that entity may say `settle = true`: the entity goes and its cell gets the bit again. `destroy` leaves the cell empty. The entity keeps its cell in a hidden component.

**Save and zones.** Only the cells that differ from what the seed makes are saved. The save format gets a new version, and the fingerprint of the content covers scenery.

**Network.** The client makes the same layers. The server tells which cells changed, near the player, in a new reliable message: a new protocol version.

**Drawing.** Only the cells near the camera, as instances of the look.

**Limits.** One piece for each cell of a layer. Scenery cannot be aimed at or reached by events before it is an entity. A mover that grazes a forest which has a contact with it turns every tree it touches into an entity. No terrain: a layer has one height.

**Order of work**, each with tests: A1 content, runtime and save; A2 drawing; A3 network.

## Others

Minecraft keeps blocks as indices into a palette, packed in bits, and the blocks that need data of their own as separate block entities ([community description of the format](https://team-lodestone.github.io/Documentation/Java/Anvil_Docs/1.18+/Chunk_Format.html), read as a search summary). Unreal users turn instances of foliage into actors when a player interacts ([forum](https://forums.unrealengine.com/t/interact-with-foliage-at-run-time-cut-down-trees-remove-foliage-etc/34830), read as a search summary, not official documentation).

## Revisit when

- scenery must stand closer than its cell, or have values of its own before being touched;
- a game changes cells often with many players near: see the load measured above;
- B alone turns out to be enough for the sizes a game asks for.
