# 0043. Scenery as bits

- Date: 2026-12-03
- Status: the user chose B and then A. B is implemented ([ADR 0044](0044-a-grid-for-fixed-bodies.md)). A is planned, and its Lua API waits for approval.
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

## Others

Minecraft keeps blocks as indices into a palette, packed in bits, and the blocks that need data of their own as separate block entities ([community description of the format](https://team-lodestone.github.io/Documentation/Java/Anvil_Docs/1.18+/Chunk_Format.html), read as a search summary). Unreal users turn instances of foliage into actors when a player interacts ([forum](https://forums.unrealengine.com/t/interact-with-foliage-at-run-time-cut-down-trees-remove-foliage-etc/34830), read as a search summary, not official documentation).

## Revisit when

- scenery must stand closer than its cell, or have values of its own before being touched;
- B alone turns out to be enough for the sizes a game asks for.
