# 0011. A world without end

- Date: 2026-11-29
- Status: approved, implemented, tested and measured. The real-time loop of `run` was tried by hand, not by a test.
- Replaces: the length of a scene (`ticks`, ADR 0004). Extends ADR 0010.

## Decision

- The tick is the world's step counter. Nothing ends because of it.
- A scene never ends. The first registered one starts the world; rules add others. `ticks` is not a scene key.
- A scene's event ticks count from when it enters the world.
- A rule does exactly one of: `send` (with `to`), `spawn` an entity type, add a `scene`. Adding a scene keeps what exists, and can repeat.
- A state with `destroy` removes the entity after its `emit`.
- Entities are created and destroyed at the end of the tick, creation first, so an index is not reused within a tick.
- `run` steps at 60 per second until interrupted, catching up at most 15 late ticks. `--ticks N` runs N at once, for tests and agents.
- No limit on entities.

## Alternatives

| Question | Not chosen |
| --- | --- |
| Pulling a scene | Replacing the world; letting each scene say what stays |
| Generating | Instances linked to each other; new types and machines at run time (Lua runs at boot only) |
| Pace | Real time only; as fast as possible |
| Growth | A cap that ignores further spawns |

## Limits

- A rule acts once per tick per event, so it spawns one entity however many emit. A population that replaces its dead this way can shrink.
- A rule that feeds itself grows the world until memory ends; the only sign is the capacity warning.
- A new entity does not emit its initial state, and cannot be linked to the one that caused it.
- Adding a scene allocates.

## Measured

i5-1135G7, GCC 16.2.1, xmake release, single thread, best of five.

- Spawn plus destroy of an entity with two components and a machine: 68 ns, within reserved capacity.
- Tick with every door moving (100 / 10 000 / 100 000), µs: previous commit 2.0 / 194.9 / 1956.6; now 2.0 / 200.6 / 1980.8.

Not covered: growth, loading a scene, many rules.

## Revisit when

- an entity has to know who created it, or rules have to reach one instance;
- a game needs a spawn per emitter;
- a runaway world has to be stopped by the engine;
- something other than the log has to show the world.

## Sources

Read on 2026-11-29.

- [Bevy Commands](https://docs.rs/bevy/latest/bevy/ecs/system/struct.Commands.html): deferred spawn and despawn
- [Unity LoadSceneMode](https://docs.unity.com/en-us/engine/current/script-reference/unityengine/scenemanagement/loadscenemode): additive scene loading
- [Fix Your Timestep](https://gafferongames.com/post/fix_your_timestep/): bounded catch-up
