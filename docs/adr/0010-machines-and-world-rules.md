# 0010. Entity state machines and world rules

- Date: 2026-11-29
- Status: approved, implemented, tested and measured.
- Amended by [ADR 0019](0019-same-tick-answers.md): rules and conditions now act within the tick.
- Replaces, from ADR 0004: systems with `on`, the `swing`, `toggle`, `add` and `remove` behaviors, and "emitted events do not trigger systems". The rest of ADR 0004 stands.

## Decision

The game is an event loop for the world and a finite state machine for each entity. Only logic: no input devices.

- `register.machine` describes states: `on` (event to next state), `run` (behavior every tick), `done` (state entered when `run` finishes) and `emit` (event emitted whenever a transition enters the state). An entity type has at most one machine.
- `register.rule { on, send, to }` is the only way an emitted event reaches entities: the world sends `send` to every entity of type `to`.
- Events from outside (scene events) reach entities at once and also trigger rules.
- Rules act on the tick after the event. Each event reaches them at most once per tick. There is no recursion, so entities that feed each other advance one step per tick.
- A tick delivers rules, then runs states, then systems.
- An entity makes at most one transition per delivered event or `done`.
- `register.system` runs every tick and has no `on`. The only behavior is `move`.
- In C++ the state is a hidden one-field component per machine and the entity type a hidden tag, so both use the existing sparse sets.

[The door fixture](../../tests/fixtures/door/packages/base/init.lua) is the working example.

## Alternatives

| Question | Not chosen |
| --- | --- |
| Who receives an entity's event | Links between instances in the scene; every entity that accepts it |
| Delivery | Same tick with a round limit. SCXML runs internal events to completion and allows that never to end |
| Systems | Only machines; keep the old systems beside machines |
| State storage | A tag component per state (structural change on every transition) |
| Cycles | Forbid sending from a handler; here the one-tick delay bounds the work |

## Costs and limits

- Flat machines multiply states: a door that can be locked at any point needs four locked states, and arriving and resting are separate states so that unlocking does not announce again.
- A rule cannot address one instance.
- Two entities emitting the same event in one tick cause one delivery.
- The world has no state of its own.
- Breaks the previous Lua API.

## Measured

i5-1135G7, GCC 16.2.1, xmake release, single thread, every door moving, best of five runs. µs per tick, both built and run in the same session:

| Doors | Systems (previous commit) | Machines |
| --- | --- | --- |
| 100 | 2.6 | 2.0 |
| 10 000 | 258.6 | 204.3 |
| 100 000 | 2543.3 | 2071.7 |

Not covered: rule delivery, many machines or types, transitions on most ticks, memory use.

## Revisit when

- a game needs to address one instance (links in the scene);
- machines repeat states to express independent concerns (several machines per entity, or nested states);
- coalescing loses a count that a game needs;
- the world needs state of its own;
- profiling shows rule delivery as a bottleneck.

## Sources

Read on 2026-11-29.

- [SCXML](https://www.w3.org/TR/scxml/), Appendix D: run-to-completion and non-terminating macrosteps
- [Game Programming Patterns, Event Queue](https://gameprogrammingpatterns.com/event-queue.html): feedback loops
- [Unity Entities state machines](https://docs.unity3d.com/Packages/com.unity.entities@1.3/manual/state-machine.html): state as data compared with tags
