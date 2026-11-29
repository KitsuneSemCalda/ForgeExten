---
name: forgeexten-content
description: Add or change content of a ForgeExten game in Lua - components, entities, state machines, world rules, systems, scenes and the built-in move behavior. Use when working in a game with packages/<name>/package.lua and init.lua and the user wants new objects, rules or events.
---

# ForgeExten content

All game content is Lua, read once at boot. During the game the engine runs C++ and never calls the scripts, so a script cannot react to anything at runtime and cannot define a new behavior. If something cannot be expressed below, say so and use the `forgeexten-behavior` skill; do not invent API.

Write content in the game's own package: `packages/<package>/init.lua`, or other files pulled in with `include("doors/wooden.lua")`.

## Model

- An **entity** reacts through its **machine**: it is in one state at a time.
- Entities tell the **world** what happened by emitting events. They cannot reach each other directly.
- The world answers with **rules**, which send events to entities of one type on the next tick.
- Events from outside (today, those listed in a scene) reach entities at once.

## Complete example

```lua
register.component("demo:rotation", { angle = 0 })
register.component("demo:swing", { closed = 0, open = 90, speed = 180 })
register.component("demo:clock", { time = 0, never = 1000000, rate = 1 })

register.machine("demo:door_logic", {
    with = { rotation = "demo:rotation", swing = "demo:swing" },
    initial = "closed",
    states = {
        closed = { on = { ["demo:interact"] = "opening", ["demo:lock"] = "locked" } },
        locked = { on = { ["demo:unlock"] = "closed" } },
        opening = {
            run = behavior.move { value = "rotation.angle", to = "swing.open", speed = "swing.speed" },
            done = "open",
        },
        open = { emit = "demo:opened", on = { ["demo:interact"] = "closing" } },
        closing = {
            run = behavior.move { value = "rotation.angle", to = "swing.closed", speed = "swing.speed" },
            done = "closed",
        },
    },
})

register.machine("demo:bell_logic", {
    initial = "quiet",
    states = {
        quiet = { on = { ["demo:ring"] = "rung" } },
        rung = { emit = "demo:rang", on = { ["demo:ring"] = "quiet" } },
    },
})

register.entity("demo:door", {
    components = { ["demo:rotation"] = {}, ["demo:swing"] = { open = 120 }, ["demo:clock"] = {} },
    machine = "demo:door_logic",
})
register.entity("demo:bell", { components = {}, machine = "demo:bell_logic" })

register.rule("demo:opening_rings", { on = "demo:opened", send = "demo:ring", to = "demo:bell" })

-- runs every tick, whatever the state
register.system("demo:time", {
    with = { clock = "demo:clock" },
    run = behavior.move { value = "clock.time", to = "clock.never", speed = "clock.rate" },
})

register.scene("demo:start", {
    ticks = 120,
    entities = { { name = "front", type = "demo:door" }, { name = "bell", type = "demo:bell" } },
    events = { { tick = 0, name = "demo:interact", target = "front" } },
})
```

Replace `demo` with the package name.

## Rules of registration

- Names are `namespace:name` using `a-z`, `0-9` and `_`. A package registers only in its own namespace, and each name once.
- Register before use: components, then machines and systems, then entities, then rules and scenes. Order inside `init.lua` matters.
- `register.component(name, fields)`: each field is a number or a boolean, and the value given is its default. `{}` makes a tag. There are no strings, vectors or tables as fields.
- `register.machine(name, { with, initial, states })`:
  - `with` (optional) maps an alias to a component; behaviors refer to fields as `"alias.field"`. An entity using the machine must have these components.
  - `states` maps a state name (`a-z`, `0-9`, `_`) to `{ on, run, done, emit }`, all optional.
  - `on` maps an event name to the next state. A state ignores events it does not list.
  - `run` is a behavior executed every tick while in the state. `done` (needs `run`) is the state entered when the behavior finishes.
  - `emit` is an event emitted **every time** a transition enters the state. The initial state does not emit at spawn. If returning to a place must not announce it again, use a separate state without `emit`.
- `register.entity(name, { components = { [component] = { field = value } }, machine = name })`. `machine` is optional, one per entity.
- `register.rule(name, { on, send, to })`: when `on` is emitted by an entity or comes from the scene, every entity of type `to` receives `send` on the next tick. `to` must have a machine. A rule cannot pick a single instance, and an `override` creates no new type.
- `register.system(name, { with, without, run })`: runs `run` every tick (60 per second) on every entity with all of `with` and none of `without`. Systems do not receive events.
- `register.scene(name, { ticks, entities, events })`: `entities` is a list of `{ name, type }`, `events` a list of `{ tick, name, target }`. Without `target`, the event reaches every entity whose current state accepts it. **Only the first registered scene is run.**
- Entities in a scene take the values of their type; there are no per-instance values.

## Order inside a tick

Events sent by the scene are applied first. Then rules deliver, states run (one transition per entity per event or `done`), and systems run. What was emitted reaches the rules on the next tick; the same event emitted by several entities in one tick reaches them once.

## Behaviors

| Behavior | Arguments | Effect |
| --- | --- | --- |
| `behavior.move { value, to, speed }` | three number fields, all required | Takes `value` toward `to` by `speed` per second. Finished when it arrives. `speed` must be greater than zero |

## Check the result

Run `ForgeExten run` in the game folder, or `ForgeExten run --debug` to see field values. Use the `forgeexten-debug` skill when the boot fails or the log is not what you expect.
