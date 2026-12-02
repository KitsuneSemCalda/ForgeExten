# 0027. Entities with values and rules that reach one of them

- Date: 2026-12-01
- Status: approved on 2026-12-01 (the user chose the recommended option), implemented, tested (also with ASan and UBSan) and measured. The spike measurements (1 to 4 below) were taken outside the repository.
- Would lift limits of [ADR 0010](0010-machines-and-world-rules.md) (a rule cannot pick an instance), [ADR 0011](0011-endless-world.md) (a new entity does not know who created it) and [ADR 0013](0013-models.md) (a position is per type).

## Context

The goal is two optional engine modules: real-time action, then a server for many players. Both need something the world lacks today: an entity of its own. A player has a position, hit points and a target that no other player has, and a rule such as "the hit lands on that mob" must reach that mob only.

What the code does now (read on 2026-12-01):

- A scene entity is `{ name, type }`. It takes the values of its type, so a position is per type and one more mob in another place needs another type.
- `Game::send(event, target)` reaches one instance, but only for something outside the world (scene events, the player's choice). Within the world, `apply_rules(event)` does not receive the emitter and a `send` rule calls `broadcast` over every entity of the type `to`.
- `EmittedEvent` already records the emitter, and an event already carries one number (ADR 0016).

## Measured (spike, not in the repository)

i5-1135G7, GCC 16.2.1, one thread, best of three. Not covered: network, packet loss, several processes, a real game.

1. **Engine, release**, a machine with two states, a `when` that never holds and a `move` each, plus a system with a `move`: 45 ns per entity per tick at 10 000, 50 000 and 100 000 entities (`run --ticks 601`, boot subtracted). It is linear. The `when` never fired and few transitions happened, so a busy world costs more.
2. **Collision and area of interest** (a hand-written grid, 20 Hz, 1 player for 10 entities, 30% of mobs moving, about 50 entities within 30 m of each player), per tick:

| Entities | Players | Collision | Interest and snapshot diff | Engine (45 ns) | Total |
| --- | ---: | ---: | ---: | ---: | ---: |
| 6 000 | 1 000 | 0,25 ms | 1,5 ms | 0,3 ms | ~2 ms |
| 50 000 | 5 000 | 3,3 ms | 8,8 ms | 2,3 ms | ~14 ms |
| 110 000 | 10 000 | 9,9 ms | 18,2 ms | 5,0 ms | ~33 ms |

   Budget: 50 ms at 20 Hz, 33 ms at 30 Hz.
3. **A crowd** (20% of the players, or 10% in the largest case, inside one 60 m square): up to ~800 entities in view of one player. The interest pass grows to 20 to 29 ms, so the totals are ~26 ms (50 000) and ~45 ms (110 000), which leaves nothing at 20 Hz.
4. **Bytes per player at 20 Hz**: full snapshot 8,6 KB/s; delta 3,3 KB/s; in the crowd, delta 9 to 15 KB/s, or 4,6 to 5,9 KB/s with at most 100 entities per client. Server output: 133 Mbps (5 000 players) and 264 Mbps (10 000), uniform.

What this says: my earlier estimate of 0,2 to 1 µs per entity was too high for the machine (45 ns) and too low for the whole (250 to 470 ns with collision and interest). One thread holds 5 000 players uniform, and 10 000 only at 20 Hz and without a crowd. The crowd is the nonlinear part. The interest pass is a loop over players and can run on several threads; the engine cannot yet.

## Decision

Three changes, all in content and the engine's rules:

- **Values per entity.** A scene entity may override component fields: `{ name = "wolf3", type = "game:wolf", values = { ["engine:position"] = { x = 12, z = 4 } } }`. Only the fields given are kept, so a mod's override of the type still applies to the rest. A `spawn` rule may place the new entity at the emitter's `engine:position` (`at = "emitter"`).
- **A way to name one instance.** An entity that names `engine:self` has `id`, its index as a number, set by the engine at creation (exact in a float below 16 777 216). An event can carry it (`carry = "self.id"`, ADR 0016).
- **Rules that reach one.** `register.rule { on, send, to = "carried" }` sends to the entity whose id the event carries, and `to = "emitter"` to the entity that emitted it. `to = type` stays as it is.

Decided while implementing (not in the proposal): these rules act **once for each emitter**, not once for the event as the others do. Two entities that emit the event in the same tick each reach their own target, which removes the limit the proposal listed (the largest value winning). An entity takes part once a tick per event: a second emission waits for the next tick, and a third in the same tick is lost. This keeps the loop bounded the way ADR 0019 does (a state that answers its own event takes one step a tick). Rules that name a type are as before. An event from outside has no emitter and does not reach through them.

At boot, a rule that reaches by emitter fails if no entity emits the event, if `carried` has no emitting state with `carry` or no entity with `engine:self`, and if `at` has a type without `engine:position` on either side. A speed given in a scene must be greater than zero.

Example, a hit that lands on one mob:

```lua
register.rule("game:hit_lands", { on = "game:swung", send = "game:struck", to = "carried" })
```

Tests: `tests/runtime/test_instances.cpp` (values, ids, two emitters, ids that name nobody or a destroyed entity, answering the emitter, one step a tick, spawn at the emitter, the boot errors), `tests/ecs/test_world.cpp` (`find`) and an allocation test in `tests/runtime/test_game.cpp`. The content skill documents it and its examples are loaded by `tests/project`.

## Measured after the change

Same machine, release, `run --ticks 601`, boot subtracted.

- 100 000 moving mobs, old binary against the new one, five runs each, interleaved: 3,18 s against 3,23 s on average (+1,5%, the ranges overlap). The machine's noise is larger than the difference, so this shows no slowdown, not a speedup or a cost.
- A hero emits every 2 ticks and its id reaches one wolf; 10 000 and 50 000 heroes: about 50 to 56 ns for each strike delivered, against the same content without the rule.
- The loop with these rules does not allocate (200 ticks, counted by the test).

Not covered: a busy world with many emissions per entity, memory for `reached_` (one byte for each entity and event, like `logged_`), and anything with a network.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| One type per instance (today) | 10 000 types per session is possible to boot (ADR 0006) but a player that joins cannot be registered after boot |
| Keep rules as they are; move all instance logic to C++ | Breaks the rule that content is only Lua and C++ is generic |
| Entity references as a field type | Needs a field that is not a number, and a rule for a reference that outlives its entity |
| A callback in Lua per hit | Lua runs at boot only |

## Limits

- An id is an index, and an index is reused after an entity is destroyed (ADR 0011, within one tick it is not). An event that carries the id of an entity that died one tick earlier can land on a new one. A generation check needs more than one number per event.
- A field learns another entity's id only from content: an entity emits its own `engine:self.id` and a `send` rule with `store` hands it on, and a type-wide rule keeps the largest id. Choosing a target (nearest, aimed) is for the realtime module.
- A third emission of one event by one entity in one tick is lost, silently.
- The fields of a component have no order of their own (the script's table gives none), so code outside the content, including tests, must find a field by name.
- Nothing here gives input, collision, rendering of text or a network: those are the modules this ADR makes possible, each with its own ADR.

## Revisit when

- the stale-id limit shows up in a test or a play session;
- one entity must emit the same event more than twice in a tick;
- a profile shows the interest pass or `broadcast` dominating.

## Sources

Read on 2026-12-01.

- [Gaffer On Games: Snapshot Interpolation](https://gafferongames.com/post/snapshot_interpolation) and [Snapshot Compression](https://gafferongames.com/post/snapshot_compression/): bandwidth and delay of snapshots.
- [Game-Ace: MMORPG development](https://game-ace.com/blog/mmorpg-games-and-how-to-develop-them/): tick rates and players per shard (vendor guide, not a benchmark).
- [gamedev.net: MMOs and modern scaling](https://www.gamedev.net/forums/topic/657588-mmos-and-modern-scaling-techniques/): players in one place (forum).
- [Sword Art Online Wiki: universe](https://swordartonline.fandom.com/wiki/Sword_Art_Online_universe): the scale that inspired the target (fan wiki).
