# 0035. Telling a player only what changed

- Date: 2026-12-02
- Status: decided by me (the user asked for the stages; reversible), implemented, tested with simulated loss and over the loopback, measured in one world. Not measured over a real network or with many players.
- Lifts the limit of [ADR 0033](0033-server-and-clients.md) and [ADR 0034](0034-interest-grid.md) that every snapshot was whole.

## Context

A snapshot of 64 things is 1290 bytes, 20 times a second for each player. Most of a world stands still from one snapshot to the next. The spike (ADR 0027) measured 3.3 KB/s a player for deltas against 8.6 KB/s for whole snapshots.

## Decision

- **Delta and ack.** `Kind::delta`: the tick, the tick of the snapshot it is a delta of (`baseline`), the pieces that are new or different, and the ids of those that are gone. `Kind::ack`: sent by the client on the unreliable channel to say which tick it could use. Both are validated like the other messages (sizes, counts, positions, a baseline that is before the tick).
- **`DeltaSender`** (one for each player, `net/delta.hpp`): keeps the last 6 snapshots it sent, sorted by id, and uses as baseline the newest one the player acknowledged. It sends a whole snapshot when there is no baseline yet, when the baseline is more than 24 ticks old, when the ring has written over it, or when the delta would not be smaller than the whole. A whole snapshot is also acknowledged and becomes the baseline.
- **`DeltaReceiver`** (the client): keeps the last 16 states it rebuilt, by tick, and applies a delta to the state of its baseline. A message that is old, a delta of a baseline it does not have, or a result of more than 64 pieces is left out and not acknowledged, so the server goes on from what it knows the player has, and starts again with a whole snapshot after at most 24 ticks.
- The server counts what it sends (`Server::stats()`: whole, deltas, bytes).

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Whole snapshots (before) | 20 times the bytes in a world that stands still |
| Delta against the last sent, with no acks | One lost packet leaves the player wrong until the next whole one, which has to be sent often enough to matter |
| Reliable delivery for snapshots | A lost snapshot blocks the newer ones behind it: the point of snapshots is that the newest is enough |
| Quantized positions (16 bits, relative to the player) | About a third fewer bytes for each piece and no baseline, but a limit on the range; it can be added to the pieces that a delta sends |
| ENet's own compression | Does not know which pieces did not change |

## Measured

- **Over the loopback**, `tests/net/test_net.cpp` ("a player of a world that is mostly still"): 42 things near, one moving; 1 whole snapshot and 301 deltas; 12 569 bytes in all, 41.6 bytes for each message against 850 for a whole one, 20 times less. When most things move the gain is less: a delta that would be no smaller is sent whole.
- **With loss**, `tests/net/test_delta.cpp`: 5 seeds of 3000 steps, 30% of the messages and 30% of the acks lost, pieces moving, changing state, coming and going: every time the player used a message, what it had was exactly what the world was at that tick, and more than 500 of the messages were deltas.
- Memory: the sender keeps 6 snapshots of at most 1280 bytes for each joined player, about 8 KB, so 10 000 players are about 80 MB. The receiver keeps 16.

## Cheaper to make (2026-12-02)

Implemented, tested and measured. `DeltaSender::make` sorts a number for each piece (its id and place) instead of the pieces, and `encode` puts a piece in one go instead of byte by byte. The bytes sent are the same. A snapshot given with more than 64 pieces now keeps the first 64 given, not the 64 of lowest id; the server never gives more.

10 000 simulated players with 64 pieces each, one round of `make` (i5-1135G7, GCC, release, pinned, a spike outside the repository; no sending):

| Pieces that move | Before | After |
| ---: | ---: | ---: |
| 0% | 15.9 ms | 13.5 ms |
| 10% | 18.0 ms | 15.3 ms |
| 100% | 23.6 ms | 18.4 ms |

Not measured: ENet, a network, Clang.

## Limits

- Pieces are whole (20 bytes) when they change: a piece that moves a little is sent in full. Quantizing relative positions would cut that.
- The baseline moves when an ack comes back, so with a round trip of more than 24 ticks (400 ms) the player is sent whole snapshots all the time and gains nothing.
- The sender and the receiver are tested without a network; the loss of ENet itself was not tried.
- A player who just joined is sent a whole snapshot first.

## Tested

`tests/net/test_delta.cpp`: delta and ack round trips; refusals that leave the output alone; the first message whole, then only what changed (new, different, gone); a delta that is not smaller is sent whole; an old, a written-over and a wrong baseline are not used; the receiver rebuilds the whole, ignores old and strange messages and keeps its state; the run with loss. `tests/net/test_net.cpp`: the decoders in the random-bytes test; the world that is mostly still, with the player's view equal to the server's.

## Revisit when

- the bytes for each player matter again at a real scale: quantize positions relative to the player;
- round trips over 400 ms are common (then keep older baselines);
- memory for 10 000 players matters (keep fewer snapshots, or keep them as the pieces that changed).
