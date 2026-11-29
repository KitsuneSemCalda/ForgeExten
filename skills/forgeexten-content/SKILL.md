---
name: forgeexten-content
description: Add or change content of a ForgeExten game in Lua - components, entities, systems, scenes and the built-in behaviors (swing, toggle, add, remove). Use when working in a game with packages/<name>/package.lua and init.lua and the user wants new objects, rules or events.
---

# ForgeExten content

All game content is Lua, read once at boot. During the game the engine runs C++ behaviors and never calls the scripts, so a script cannot react to anything at runtime and cannot define a new behavior. If no behavior below fits, say so and use the `forgeexten-behavior` skill; do not invent API.

Write content in the game's own package: `packages/<package>/init.lua`, or other files pulled in with `include("doors/wooden.lua")`.

## Complete example

```lua
register.component("demo:rotation", { angle = 0 })
register.component("demo:swing", { closed = 0, open = 90, speed = 180, opening = false, moving = false })
register.component("demo:lock", {})

register.entity("demo:door", {
    components = { ["demo:rotation"] = {}, ["demo:swing"] = { open = 120 } },
})

register.system("demo:interact", {
    on = "demo:interact",
    with = { swing = "demo:swing" },
    without = { "demo:lock" },
    run = behavior.toggle { field = "swing.opening", activate = "swing.moving" },
})

register.system("demo:lock", {
    on = "demo:lock",
    with = { swing = "demo:swing" },
    run = behavior.add("demo:lock"),
})

register.system("demo:unlock", {
    on = "demo:unlock",
    with = { swing = "demo:swing" },
    run = behavior.remove("demo:lock"),
})

register.system("demo:motion", {
    with = { swing = "demo:swing", rotation = "demo:rotation" },
    without = { "demo:lock" },
    run = behavior.swing {
        value = "rotation.angle",
        closed = "swing.closed",
        open = "swing.open",
        speed = "swing.speed",
        opening = "swing.opening",
        moving = "swing.moving",
        opened_event = "demo:opened",
        closed_event = "demo:closed",
    },
})

register.scene("demo:start", {
    ticks = 120,
    entities = { { name = "front", type = "demo:door" } },
    events = { { tick = 0, name = "demo:interact", target = "front" } },
})
```

Replace `demo` with the package name.

## Rules

- Names are `namespace:name` using `a-z`, `0-9` and `_`. A package registers only in its own namespace, and each name once.
- Register before use: a component before the entities and systems that name it, an entity before its scenes. Order inside `init.lua` matters.
- `register.component(name, fields)`: each field is a number or a boolean, and the value given is its default. `{}` makes a tag. There are no strings, vectors or tables as fields.
- `register.entity(name, { components = { [component] = { field = value } } })`.
- `register.system(name, { on, with, without, run })`:
  - `with` maps an alias to a component; behaviors refer to fields as `"alias.field"`.
  - `without` lists components that exclude an entity.
  - With `on`, the system runs when that event is sent. Without `on`, it runs every tick (60 per second).
  - Systems run in registration order.
- `register.scene(name, { ticks, entities, events })`: `entities` is a list of `{ name, type }`, `events` a list of `{ tick, name, target }`. Without `target`, the event reaches every entity a system accepts. **Only the first registered scene is run.**
- Entities in a scene take the values of their type; there are no per-instance values.

## Behaviors

| Behavior | Arguments | Effect |
| --- | --- | --- |
| `behavior.toggle { field, activate }` | `field`: boolean. `activate`: boolean, optional | Flips `field`; sets `activate` to true |
| `behavior.swing { value, closed, open, speed, opening, moving, opened_event, closed_event }` | `value`, `closed`, `open`, `speed`: numbers. `opening`, `moving`: booleans. The two events are optional | While `moving`, takes `value` toward `open` or `closed` by `speed` per second, then clears `moving` and emits the event. Runs every tick, so it cannot have `on`; `speed` must be greater than zero |
| `behavior.add(component)` | a component name | Adds it with default values, after all systems of the tick or event |
| `behavior.remove(component)` | a component name | Removes it, at the same point |

Events emitted by `swing` are reported in the log. They do **not** trigger systems with `on`; only events listed in a scene do.

## Check the result

Run `ForgeExten run` in the game folder, or `ForgeExten run --debug` to see field values. Use the `forgeexten-debug` skill when the boot fails or the log is not what you expect.
