# 0034. Interest by grid, and a share of the players on each tick

- Date: 2026-12-02
- Status: decided by me (the user asked for the stages; reversible), implemented, tested and measured with simulated viewers, not with real players or a network.
- Lifts the limit of [ADR 0033](0033-server-and-clients.md) that the interest of each player was a scan over all entities.

## Context

ADR 0033 estimated that telling each player what is near it, by looking at every entity for every player, costs 18 ms a round for 1000 players and 750 ms for 5000, and said it did not scale. This replaces the scan and measures it.

## Decision

- `net::Interest` (`include/net/interest.hpp`) builds a hash grid once over the entities of a moment, with cells the size of the radius, in a table of twice the entities (a power of two, grown if the world grows): counting sort, the 9 cells around a player read once each. It then gives each player the pieces within the radius, the nearest 64 if there are more (`nth_element`), the player itself always, and leaves out places that are not finite numbers. It has no sockets, so it is tested without a network.
- The server looks at the world once for every `snapshot_every` ticks (builds the views and the grid), and each tick tells one share of the players (by the place of their peer, modulo `snapshot_every`), each player once in that many ticks. A thing that has gone since the look is still in what is told; the next snapshot will not have it. A player whose entity was made after the look is told on the next round.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Keep the scan | 800 ms against 56 ms at 10 000 players, below |
| The grid of the bodies (ADR 0030) | It lives inside `Game` and is built for touching, with cells of twice the widest body: an interest radius of 60 meters would make every cell huge; its code is separate and small enough to repeat |
| Everyone in one tick | A round of 56 ms in a tick of 16.7 |
| A quadtree | A grid already does for a world of similar density; a quadtree pays when density varies a lot, which the crowd below shows is possible |

## Measured

i5-1135G7, GCC, release, one thread, `bench: the grid against the plain look over all` of `tests/net/test_interest.cpp` (`--no-skip`). About 190 entities within 60 meters of a player, 64 told to each; crowd: a part of the players in one square of 60 meters.

| Entities | Players | Grid build | Grid, all players | The scan, all players | Faster |
| --- | ---: | ---: | ---: | ---: | ---: |
| 6 000 | 1 000 | 0.15 ms | 4.7 ms | 4.0 ms | 0.85 times |
| 50 000 | 5 000 | 0.95 ms | 26 ms | 178 ms | 7 times |
| 110 000 | 10 000 | 1.85 ms | 56 ms | 818 ms | 15 times |
| 50 000, 20% crowded | 5 000 | 0.86 ms | 35 ms | 174 ms | 5 times |
| 110 000, 10% crowded | 10 000 | 2.3 ms | 65 ms | 800 ms | 12 times |

The cost for each player is 5 to 6 microseconds, mostly the choice of the nearest 64 among about 190 (and about 1160 in the crowd). Shared in thirds, a tick spends about 19 ms at 10 000 players, still over a tick of 16.7 ms and over the half of the budget of the whole world (ADR 0030 measured 26 ms for 110 000 bodies). It is the work of this module that scales with the players, so what is left is to cut it: a smaller radius or fewer than 64 pieces, or more processes. Not measured: the cost of `Game::snapshot` itself for the views, the sending, and a real network.

## Positions kept with the cells (2026-12-02)

Implemented, tested and measured. The grid now copies x and z next to the index of the view, in the order of the cells, so that choosing who is near reads one contiguous run for each cell and not a view for each candidate. What each player is told is the same. In the `bench` target (ADR 0038; release, pinned, 3 runs alternating), `near` for 10 000 players over 110 000 entities went from 49 to 54 ms to 41 to 42 ms, and for 1000 players over 10 000 from 3.9 to 4.0 ms to 3.5 to 3.9 ms. A third of a round is still about 14 ms of a tick of 16.7, so the limit above stays.

Tried and left out: cells of half the radius (a few percent in `near`, within the noise, and a slower build), and reading the views by rows (2.7 to 2.1 ms of about 46, and it would change what is seen if a host removed a component).

## Limits

- At 6000 entities the grid is not faster than the scan.
- The share of the players for each tick is fixed by the place of the peer: some ticks may have more players than others.
- Snapshots were still whole: **lifted by [ADR 0035](0035-deltas.md)**, which sends only what changed.
- A thing that left between the look and the share is shown once more.
- One thread.

## Tested

`tests/net/test_interest.cpp`: what each player is told equals the plain look over all (same distances, so the same nearest even with ties) for 50 to 3000 entities, sparse and crowded; the player is always in it; no place, or no such viewer, tells nothing; places that are not numbers are left out; the edge of the radius is in and just past it is out; a grid built again, and grown, knows nothing of the one before; odd radii and places. `tests/net/test_net.cpp`: with three players each is told every third tick, always on its own tick, and not all on the same one.

## Revisit when

- the cost of telling the players enters the budget of a tick: smaller radius, fewer pieces, or a process for each part of the world (stage 5);
- the crowd is much more crowded than the 1160 of the test;
- players differ a lot in what they need (a tighter radius for those far from action).
