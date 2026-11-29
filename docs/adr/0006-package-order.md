# 0006. Red-black tree for package order and definition names

- Date: 2026-11-29
- Status: approved, implemented, tested and measured.

## Decision

- `RedBlackTree`, written in the engine after AK's, with nodes in one vector, no recursion, and only insert, find and ordered traversal.
- Package order uses it to find packages by name and to list them in name order, then runs a topological sort (Kahn) with a priority queue.
- The order itself is unchanged from ADR 0005: dependencies first, ties by name.
- A tree alone cannot order dependencies; it is the index the sort uses.
- Components, entities, systems, scenes and events are also found by name through the tree. Their vectors keep the registration order.

## Alternatives

| Option | For | Against |
| --- | --- | --- |
| `std::map` | Already a red-black tree in libstdc++; no code to keep | Not chosen: the author wants the engine's own, AK-style |
| `std::unordered_map` | Fast lookup | No name order, so a separate sort |
| Keep the repeated linear scan | No change | Grows badly with many packages |

AK's `RedBlackTree` takes only integer keys and frees nodes recursively, so it was not a direct model.

## Measured

`load_packages` on an i5-1135G7, GCC 16.2.1, xmake release mode. Empty `init.lua`, each package depending on the next, which is the worst case for the old scan. Median, ms:

| Packages | Before | After |
| --- | --- | --- |
| 10 | 0.58 | 0.57 |
| 100 | 5.8 | 5.6 |
| 1 000 | 323 | 58 |
| 5 000 | 25 481 | 287 |

The gain comes from the new sort and the indexed lookup together. The same sort over `std::map` was not measured.

Not covered: Clang timings, other dependency shapes, and memory use.

## Measured: definition lookup

`load_script` with N components and N entities, median ms, two runs, same machine:

| N | Linear (GCC) | `RedBlackTree` GCC / Clang | `std::map` GCC / Clang |
| --- | --- | --- | --- |
| 1 000 | 7.5 | 4.3 to 4.4 / 4.9 to 5.1 | 4.2 / 5.3 to 5.6 |
| 10 000 | 439 | 49 to 53 / 57 to 69 | 48 to 50 / 58 to 62 |

The engine's tree is on par with `std::map`. One earlier GCC run of the tree gave 80 ms at 10 000 and did not repeat. The linear figure is from a separate, earlier run. Not covered: many systems, events or scenes.

Field names and scene entity names are still searched linearly.

## Revisit when

- something needs to remove keys;
- profiling a boot shows the tree as a cost;
- the standard containers have to be preferred for portability or upkeep.

## Sources

Read on 2026-11-29.

- [AK `RedBlackTree.h`](https://github.com/LadybirdBrowser/ladybird/blob/master/AK/RedBlackTree.h)
- [cppreference `std::map`](https://en.cppreference.com/w/cpp/container/map)
