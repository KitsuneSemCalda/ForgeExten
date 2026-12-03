# 0038. Find an entity's rows once, and a benchmark in the repository

- Date: 2026-12-02
- Status: approved (the user chose columns and rows, and a benchmark in the repository), implemented, tested and measured.
- Builds on [ADR 0002](0002-ecs-storage.md) (sparse sets) and answers the finding of [ADR 0004](0004-lua-described-content.md) that field access dominates.

## Context

Every field read went through `World::value`, which checks that the entity is alive and finds its row in the component again. A spike put four reads for each of 100 000 entities at 1.79 ms (GCC) and 1.50 ms (Clang), against 0.15 ms with rows found once and plain arrays.

## Decision

- `World::column(component, field)` is the array of a field, by row. `AK::SparseSet` has `row_of` and `column`.
- `World::each_rows(with, without, fn)` iterates as `each` does and gives `fn` the entity's row in each component of `with`, indexed by component id. It uses a buffer made at construction, so it does not allocate and cannot be called from inside itself.
- The hot paths use it: conditions and `run` of states, systems, and reading the bodies. Behaviors are templates over how a field is reached (by entity, or by rows), so there is one copy of their rules.
- The column is asked for on each access, not once before the loop: behaviors name their fields by component and field, and keeping pointers would need a second table. `column` is inline.
- `bench/` and the `bench` target time a mixed load (four states changing at different paces, bodies, and the interest pass of a server; since 2026-12-03 also the message of each player, [ADR 0035](0035-deltas.md)). Run on a release build; not part of `xmake test`.

Nothing changes in Lua, saves, the network or the order in which entities are processed.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Keep `World::value` | The cost above |
| A view object for each entity | Offered to the user, who chose columns and rows |
| Owning groups (rows of several components in the same order) | 0.13 to 0.14 ms in the spike, but a component can follow one order only, and adding and removing cost more (ADR 0002) |
| A list of entities for each state (existential processing) | In a standalone spike with four mixed states, 3 to 7 times faster at 10 000 entities, 1.5 to 2.6 times at 100 000 with 1% to 10% changing state each tick, and slower at 1 000 000. It also changes the order of events |
| Look the sparse arrays up once before the loop in `each_rows` | Faster in the spike (iteration 570 to 430 µs, GCC), no gain in the engine (1.48 to 1.62 ms against 1.42 to 1.57), so left out |

## Measured

i5-1135G7, GCC 16, release, pinned to one core, best of 7 in each of 3 runs alternating the old and new binaries. µs per tick.

| Load | Entities | Before | After | Faster |
| --- | ---: | ---: | ---: | ---: |
| machines | 10 000 | 288 | 198 | 1.45 times |
| machines, rows shuffled | 10 000 | 290 | 203 | 1.43 times |
| machines | 100 000 | 2939 | 2022 | 1.45 times |
| machines, rows shuffled | 100 000 | 3145 | 2242 | 1.40 times |
| bodies | 10 000 | 1475 | 1279 | 1.15 times |
| bodies | 100 000 | 16592 | 14394 | 1.15 times |

The 100 000 doors of ADR 0004, all in one state, went from 2.31 to 1.45 ms (1.6 times; wall time of `run --ticks`, boot subtracted, not pinned).

**This is far from the spike.** The spike's 0.15 ms was a hand-written loop over arrays. With the real `each_rows`, a spike of the same loop takes 0.87 to 1.06 ms (GCC): iterating and finding the rows alone is 0.45 to 0.57 ms. The rest of the engine's time was not profiled (`perf` is not installed on the machine).

Not covered: Clang for the engine itself, memory use, the server loop with a network.

## Revisit when

- a game's tick is over budget with the time in machines: profile first, then owning groups or batches by state;
- bodies are the budget: of 16 ms at 100 000 bodies, field access was a small part, so the grid and the pushing are what to look at;
- `each_rows` is needed inside itself, or from threads.

## Sources

Read on 2026-12-02.

- [Fabian, Data-Oriented Design: Existential Processing](https://dataorienteddesign.com/dodbook/node4.html) and [Optimisations](https://dataorienteddesign.com/dodbook/node9.html)
- [Caini, ECS back and forth, part 2](https://skypjack.github.io/2019-03-07-ecs-baf-part-2/)
- [Acton, Data-Oriented Design and C++](https://www.slideshare.net/cellperformance/data-oriented-design-and-c)
