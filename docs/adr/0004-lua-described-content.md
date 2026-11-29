# 0004. Components, entities and systems described in Lua

- Date: 2026-11-29
- Status: approved, implemented and tested. Systems with events and the first behaviors were replaced by [ADR 0010](0010-machines-and-world-rules.md), and the length of a scene by [ADR 0011](0011-endless-world.md).
- Replaces: "component types are fixed at compile time in C++" (ADR 0002) and the format of ADR 0003.

## Decision

- Lua registers components, entities, systems and scenes. No game content is written in C++.
- Lua is read at boot only. sol2 turns each registration into C++ data that stays resident.
- C++ offers generic behaviors. A system names one behavior, the components it needs (`with`) and the ones it excludes (`without`), and binds the behavior's parameters to component fields.
- Behaviors so far: `swing`, `toggle`, `add`, `remove`.
- A system with `on` runs when that event is sent; without it, every tick. Systems run in registration order.
- Adding and removing components is applied after all systems of the tick or event have run.
- Emitted events are reported by the tick. They do not trigger systems.
- A component is a sparse set with one float column per field. Field types are number and boolean.
- A scene lists the entities to create, each with a name unique in the scene, and the events to send, standing in for player input.
- An event may name a `target`; without one it reaches every entity a system accepts. A target that does not match the system is ignored.
- A component, and an entity, must be registered before it is referred to.
- Names are `namespace:name`. Unknown keys and wrong types stop the boot. `speed` fields used by `swing` must be greater than zero at boot.

The working example is in `tests/fixtures/door/`. Packages are described in [ADR 0005](0005-packages-and-mods.md).

## Alternatives

| Option | For | Against |
| --- | --- | --- |
| A list of small primitives per system | New rules without new C++ | More machinery; not chosen by the author |
| Trace a Lua function with proxy values at boot | Reads like ordinary Lua | `if` and loops cannot be traced |
| Call Lua every tick | Any logic is possible | About 50 times native in a spike; against the project design |

## Cost

A rule that no behavior covers needs a new behavior in C++.

## Measured

Engine on an i5-1135G7, xmake release mode, single thread, every door moving. µs per tick, GCC 16.2.1 / Clang 23.1.3:

| Doors | Engine |
| --- | --- |
| 100 | 2.0 / 2.4 |
| 10 000 | 228 / 236 |
| 100 000 | 2213 / 2347 |

A hand-written C++ loop over structs took 135 / 116 µs for 100 000 doors in a spike, so the engine is much slower than that. The likely cause is that every field access looks the entity up again; this was not profiled.

Not covered: several component combinations, memory use, boot time.

## Revisit when

- a game needs logic that behaviors express poorly;
- profiling a game shows field access or matching as a bottleneck (resolve columns once per system, or add an owning group);
- mods need to change the order of, or replace, another mod's system;
- the engine accepts third-party mods (script time and memory are not limited).

## Sources

Read on 2026-11-29.

- [flecs script](https://www.flecs.dev/flecs/FlecsScript.html): components declared in script
- [Bevy dynamic components example](https://github.com/bevyengine/bevy/blob/main/examples/ecs/dynamic.rs)
- [Bedrock entity events](https://learn.microsoft.com/en-us/minecraft/creator/documents/entityevents): rules as data over engine behaviors
