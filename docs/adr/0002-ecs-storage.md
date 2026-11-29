# 0002. ECS storage for phase 1A

- Date: 2026-11-29
- Status: approved. The plain sparse set is implemented and tested; groups are planned and were measured only in spikes.

## Decision

- Hand-written sparse set per component type: a sparse array indexed by entity, a dense owner array and a dense data array.
- Entity handle is an index plus a generation, so a handle to a destroyed entity is rejected after the index is reused.
- Removal is swap-and-pop. Component order is not stable, and pointers to components are not kept across structural changes.
- Component types are defined at runtime by scripts ([ADR 0004](0004-lua-described-content.md)).
- Systems do not create or destroy entities, or add or remove components, while iterating. In phase 1A those changes happen between ticks.
- Events (opened, closed) go to a queue reserved at boot and drained every tick.
- Storage is reserved at boot. Exceeding entity capacity grows every storage and logs a warning.
- A lock stops a moving door where it is and refuses interactions. Unlocking resumes the movement.

### Written in the style of AK

AK is the base library of SerenityOS and Ladybird. Ideas are taken from it, not code (BSD-2-Clause). They are adopted gradually, as the engine needs them.

Implemented so far: the sparse set, an always-on `VERIFY` and `std::expected` results. The sparse set stores one column per field in `std::vector`, reserved up front.

- Own containers, small, written for how the engine uses them.
- Capacity is explicit: reserve at boot, then append without a growth check, with an assertion (`unchecked_append`).
- Fallible operations return a value instead of throwing (AK uses `ErrorOr` and `TRY`; here, `std::expected`).
- Bounds checks that stay on, plus a checked lookup that returns "not found".
- Fast paths for trivially copyable types.

Project naming rules stay as in AGENTS.md.

### Room for optimization

Phase 1A ships the plain sparse set; an optimization is added when a measurement asks for it. To keep later optimizations local to the storage:

- systems iterate through a storage function and never read the sparse or dense arrays;
- the storage has a single `swap_at` primitive that keeps the three arrays consistent;
- no code depends on component order.

| Optimization | What it does | Cost or limit | Status |
| --- | --- | --- | --- |
| Owning group | Keeps entities that have all grouped components at the front of each pool, in the same order | Slower add/remove; a pool belongs to one group | measured in a spike |
| Split fields (SoA) inside a group | One array per field | Small extra gain here | measured in a spike |
| Paged sparse array | Less memory when few entities have a component | One more indirection | not measured |
| Inline capacity | Small containers without heap allocation | Larger objects | not measured |

## Alternatives

| Option | For | Against |
| --- | --- | --- |
| EnTT 4.0.0 (MIT, C++20) | Mature; versioning, groups and signals included | Slower than the hand-written group in the spike; allocated after `reserve`; adds a dependency |
| flecs 4.2.0 (MIT, archetypes) | Iteration on par with the hand-written group, without declaring groups | Much slower add/remove; large API |
| One struct per entity with a presence mask | Simplest | Every entity pays for every component; each new component edits the struct |

## Measured

These spikes used component types fixed at compile time. For the engine as built, see ADR 0004.

Spike on an i5-1135G7, xmake release mode, single thread, one run per compiler. All entities have `Rotation`, half have `Swinging`, added in shuffled order. Median iteration time in µs, GCC 16.2.1 / Clang 23.1.3:

| Entities | Plain sparse set | Owning group | Group + SoA | EnTT view | EnTT group | flecs |
| --- | --- | --- | --- | --- | --- | --- |
| 10 000 | 5.4 / 4.7 | 1.7 / 1.1 | 1.5 / 0.9 | 13 / 13 | 5.4 / 4.8 | 2.0 / 1.1 |
| 100 000 | 79 / 73 | 21 / 11 | 16 / 9 | 186 / 162 | 52 / 48 | 19 / 11 |
| 1 000 000 | 4798 / 5940 | 206 / 288 | 176 / 200 | 12853 / 12646 | 707 / 749 | 217 / 169 |

- Add plus remove of the grouped component: 5 to 24 ns plain, 12 to 91 ns grouped.
- The plain, grouped and SoA versions produced the same angles.
- Earlier run (GCC): flecs add plus remove took 106 to 150 ns, and EnTT allocated 2 to 27 times after `reserve`, while the plain sparse set did not.

Not covered: the hand-written versions have no generation check or bounds check, which favors them against EnTT and flecs; groups of three or more components; several groups; multithreading; memory use.

## Revisit when

- profiling shows iteration over a combination of components is a bottleneck (add a group);
- two systems need groups over the same pool;
- systems have to run in parallel;
- maintaining handles, events or groups by hand becomes a recurring source of bugs.

## Sources

Read on 2026-11-29.

- [AK `Vector.h`](https://github.com/LadybirdBrowser/ladybird/blob/master/AK/Vector.h)
- [SerenityOS patterns](https://github.com/SerenityOS/serenity/blob/master/Documentation/Patterns.md)
- [Ladybird license](https://github.com/LadybirdBrowser/ladybird/blob/master/LICENSE)
- [ECS back and forth, part 2: groups](https://skypjack.github.io/2019-03-21-ecs-baf-part-2-insights/)
- [ECS FAQ](https://github.com/SanderMertens/ecs-faq)
- [EnTT wiki: Entity Component System](https://github.com/skypjack/entt/wiki/Entity-Component-System)
- [flecs quickstart](https://www.flecs.dev/flecs/Quickstart.html)
