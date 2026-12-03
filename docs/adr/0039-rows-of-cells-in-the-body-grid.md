# 0039. A row of cells takes consecutive buckets in the grid of bodies

- Date: 2026-12-02
- Status: implemented, tested and measured. Taken during an optimization pass the user asked for; the choice between the options below was not put to them.
- Builds on [ADR 0030](0030-bodies-and-contacts.md). Follows the revisit condition of [ADR 0038](0038-rows-once-per-entity.md).

## Context

With 100 000 bodies a tick took 16.7 ms (19.1 ms with rows shuffled), over the 16.7 ms of a tick at 60 Hz. Timed by phase, on a copy of the engine:

| Bodies | Gather | Build the grid | Look for neighbors | Tell contacts |
| ---: | ---: | ---: | ---: | ---: |
| 10 000 | 0.08 ms | 0.15 ms | 0.86 ms | 0.05 ms |
| 100 000 | 0.9 ms | 2.0 ms | 10.7 ms | 0.9 ms |

The bucket of a cell was `(cx * 73856093 ^ cz * 19349663) & mask`, so each body read nine places far apart in a table of 1 MB, to find fewer than two candidates.

## Decision

The bucket is `(cz * 0x9e3779b1 + cx) & mask`. The three cells of a row are consecutive, so their bodies are one range of `cell_items_`: three reads of the table instead of nine, three buckets at a time only where a row wraps around the end. The table has at least 64 buckets, and a `static_assert` checks that for every size from there the three rows never share a bucket, so there is nothing to deduplicate.

Cells are read in the same order as before, and bodies within a bucket too, so pushes and contacts come out in the same order. They can differ from before only where two of the nine cells used to share a bucket (certain in worlds of capacity below 5, rare otherwise), or in a crowd past the limit of checks.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Keep the hash | The cost above |
| Keep the hash, work out each cell coordinate once | Measured: no difference |
| Visit bodies in cell order, or sort them by cell ([Green](https://developer.download.nvidia.com/assets/cuda/files/particles.pdf)) | Changes the order of pushes and of contacts. Not measured |
| Space-filling curve ([Ihmsen et al.](https://cg.informatik.uni-freiburg.de/publications/2011_CGF_dataStructuresSPH.pdf)) | The three cells of a row are not one range. Not measured |

## Measured

i5-1135G7, GCC 16, release, `bench` pinned to one core, best of 7. µs per tick of the whole load.

| Load | Entities | Before | After |
| --- | ---: | ---: | ---: |
| bodies | 10 000 | 1377 | 1023 |
| bodies, rows shuffled | 10 000 | 1390 | 1037 |
| bodies | 100 000 | 16672 | 12975 |
| bodies, rows shuffled | 100 000 | 19095 | 15189 |

In the prototype, 100 000 bodies ten times as dense went from 26.7 to 20.6 ms, and the positions and contacts after 650 ticks were identical to the old ones at 0.05, 0.5 and 2 bodies for each square meter.

Not covered: Clang, other machines, worlds where the bodies are in long thin lines.

## Revisit when

- bodies are again over the budget of a tick: building the grid (a table of twice the capacity, cleared and summed every tick) and visiting bodies in cell order are next;
- bodies get a third dimension.

## Sources

Read on 2026-12-02.

- [Green, Particle Simulation using CUDA](https://developer.download.nvidia.com/assets/cuda/files/particles.pdf): the linear index of a cell as its hash.
- [Ihmsen et al., A Parallel SPH Implementation on Multi-Core CPUs](https://cg.informatik.uni-freiburg.de/publications/2011_CGF_dataStructuresSPH.pdf): the XOR of primes scatters neighboring cells, with a low cache-hit rate.
