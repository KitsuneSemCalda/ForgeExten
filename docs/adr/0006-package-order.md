# 0006. Red-black tree for package order

- Date: 2026-11-29
- Status: approved, implemented, tested and measured.

## Decision

- `RedBlackTree`, written in the engine after AK's, with nodes in one vector, no recursion, and only insert, find and ordered traversal.
- Package order uses it to find packages by name and to list them in name order, then runs a topological sort (Kahn) with a priority queue.
- The order itself is unchanged from ADR 0005: dependencies first, ties by name.
- A tree alone cannot order dependencies; it is the index the sort uses.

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

## Not covered by this decision

Looking up components, entities and other definitions by name is still a linear scan. With 10 000 components and 10 000 entities, boot took 439 ms, against 48 ms with a `std::map` index in a spike.

## Revisit when

- something needs to remove keys;
- profiling a boot shows the tree as a cost;
- the standard containers have to be preferred for portability or upkeep.

## Sources

Read on 2026-11-29.

- [AK `RedBlackTree.h`](https://github.com/LadybirdBrowser/ladybird/blob/master/AK/RedBlackTree.h)
- [cppreference `std::map`](https://en.cppreference.com/w/cpp/container/map)
