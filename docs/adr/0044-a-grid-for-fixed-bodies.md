# 0044. A grid of their own for fixed bodies

- Date: 2026-12-03
- Status: approved (option B of [ADR 0043](0043-scenery-in-bits.md)), implemented, tested, measured.

## Decision

`resolve_bodies` keeps two grids. Those that move are put in theirs every tick, as before. The fixed ones keep theirs until one of them comes, goes, moves or changes, which is found by comparing each with what it was in the tick before. Touches between two fixed bodies are looked for when that grid is made, and told every tick from the list. Moving bodies look at both grids; two fixed bodies are never looked at otherwise.

## Measured

i5-1135G7, release, one run of each, the load of ADR 0043:

| movers | fixed bodies | before | after |
| ---: | ---: | ---: | ---: |
| 10 000 | 0 | 0.8 ms | 0.8 ms |
| 10 000 | 1 000 000 | 240 ms, 133 MB | 15.3 ms, 145 MB |
| 100 000 | 0 | 9.8 ms | 10.1 ms |
| 100 000 | 1 000 000 | 246 ms, 154 MB | 50.9 ms, 175 MB |

`bench` (no fixed bodies), two runs before and after: no difference beyond the noise.

## What changed besides the time

- **The order of pushes and touches.** A moving body now meets the moving ones first and the fixed ones last, so a wall has the final word. Where a body overlaps several others, where it ends up can differ slightly from before. Which pairs are told does not change, except in a crowd past the limits.
- Memory grows by the second grid: 8 to 21 MB per million entities here.

## Limits

- Every fixed body is still read every tick to find out whether it changed: about 9 ms for a million in random order (the "collect" part, timed before the change). Knowing without reading would need the ECS to record writes.
- A world where a fixed body changes every tick makes the grid every tick, as before this change.
- Memory does not shrink. That is option A of ADR 0043.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Leave one grid | 240 ms for a million rocks |
| Have the content say that a body never changes | New API for what comparing finds out |
| Record writes in the ECS | Changes the public `World`; worth it only if the 9 ms per million matters |

## Tested

`tests/runtime/test_bodies.cpp`: fixed bodies that overlap are told each tick; one moved from outside, one destroyed, and a world that grows; 200 bodies, half fixed, over 50 layouts against a search of every pair. Making the grid of the fixed only once makes the first of these fail.

## Revisit when

- reading the fixed bodies shows up as the cost that matters;
- content depends on the order in which one body is pushed by several.
