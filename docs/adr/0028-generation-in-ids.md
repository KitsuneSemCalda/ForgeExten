# 0028. A generation in ids and a second number in events

- Date: 2026-12-01
- Status: approved (the user chose this option over a quarantine of indices and over keeping the limit), implemented, tested.
- Lifts limits of [ADR 0027](0027-instances.md) (a stale id) and of [ADR 0016](0016-event-values.md) (one number per event).

## Context

An id is an entity's index, and an index is reused once its entity is destroyed. ADR 0027 listed the result: a blow aimed at a wolf that died could land on the new wolf that took its index. A game with many creatures coming and going meets this all the time.

## Decision

- `engine:self` has two fields, `id` (the index) and `gen` (the generation of the index, modulo 2^24 so that it stays exact in a float). The engine sets both when it creates the entity.
- A state can emit a second number: `emit = { name, carry, carry2 }`. `carry2` only goes with `carry`. A transition can keep it: `on = { event = { to, store, store2 } }`.
- The second number belongs to the first. Of the values carried in one tick the largest first number wins, and its second number goes with it, so a pair is never mixed.
- `to = "carried"` reaches an entity only if the event's id **and** generation match a live entity. It needs `carry2` from every state that emits the event (boot error otherwise).

```lua
swing = { emit = { name = "game:swung", carry = "aim.target", carry2 = "aim.gen" } },
-- a wolf calls with its own id and generation, a rule hands them to the hero
ready = { on = { ["game:found"] = { to = "aimed", store = "aim.target", store2 = "aim.gen" } } },
```

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Quarantine: an index waits K ticks before it is reused | No format change, but approximate: an id held longer than K ticks can still land, and memory grows |
| Pack index and generation in one float | 24 bits: 17 for the index leaves 7 for the generation and caps the world at 131 072 entities |
| Keep the limit | Content would have to emit ids only while the target lives, which an event in flight cannot know |

## Limits

- Two numbers, no more. A third (a position to aim at) needs another field of the same kind.
- The generation wraps after 16 777 216 reuses of one index.
- An event with a second number but no first carries neither.

## Tested

`tests/runtime/test_instances.cpp`: a destroyed wolf's id does not hit the new wolf at its index, the new wolf's own id and generation do, and content alone (a wolf calls, a rule hands the pair to the hero, the hero swings) hits the right wolf. The loop still does not allocate (`tests/runtime/test_game.cpp`). Speed was not measured again: the change adds one optional float to an event.

## Revisit when

- an event must carry a third number;
- a game reuses one index more than 16 million times.
