# 0040. Choose who is near without a branch for each candidate

- Date: 2026-12-02
- Status: implemented, tested and measured with simulated viewers, not with real players or a network. Taken during an optimization pass the user asked for; the choice was not put to them.
- Builds on [ADR 0034](0034-interest-grid.md).

## Context

Telling 10 000 players over 110 000 entities who is near them took about 42 ms a round, the part of the server that grows with the players. Each player reads the 9 cells around it, keeps the candidates within the radius and chooses the nearest 64.

## Decision

- Each candidate is one number: the bits of its squared distance above its place in the views (the player itself gets distance 0, the others their bits plus one). Comparing two numbers orders them as comparing the pairs did.
- Every candidate is written and the count advances only for those within the radius, so there is no branch to predict.

Each player is told the same pieces in the same order. Nothing changes in the network format.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Keep the pairs | The cost above |
| Only the one number, keeping the branch | 37.8 ms against 41.7: most of the gain is in the branch |
| SIMD compression ([AVX-512 and tables](https://en.algorithmica.org/hpc/simd/shuffling/)) | Code for each instruction set; not measured |

## Measured

i5-1135G7, GCC 16, release, `bench` pinned to one core, best of 7. Times of `near` for all players.

| Entities | Players | Before | After |
| ---: | ---: | ---: | ---: |
| 10 000 | 1 000 | 3.5 ms | 2.1 ms |
| 110 000 | 10 000 | 41.7 ms | 25.5 ms |

With the share of a third of ADR 0034, a tick goes from about 14 ms to about 8.5 ms for this at 10 000 players. The tick that looks at the world also builds the views (2.7 ms) and the grid (1.8 ms).

Not covered: Clang, the crowded cases of ADR 0034, the sending.

## Revisit when

- telling the players is again over budget: the views and the grid are next, then fewer pieces or more processes.

## Sources

Read on 2026-12-02, from search results.

- [BQN: implementation of replicate](https://mlochbaum.github.io/BQN/implementation/primitive/replicate.html): write every element, advance only for those that pass.
- [Algorithmica: in-register shuffles](https://en.algorithmica.org/hpc/simd/shuffling/): the scalar filter with a counter, and the SIMD ones.
