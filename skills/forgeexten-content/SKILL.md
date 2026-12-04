---
name: forgeexten-content
description: Add or change content of a ForgeExten game in Lua - components, entities, state machines, world rules (send, spawn, scene), systems, scenes, 3D models (look) and positions the keys of a player, round bodies that touch and push, scenery (many alike things that stand still), a camera and text on the screen, log messages, roles, zones, and the built-in move, set, add and step behaviors. Use when working in a game with packages/<name>/package.lua and init.lua and the user wants new objects, rules or events.
---

# ForgeExten content

All game content is Lua, read once at boot. During the game the engine runs C++ and never calls the scripts, so a script cannot react to anything at runtime and cannot define a new behavior. If something cannot be expressed below, say so and use the `forgeexten-behavior` skill; do not invent API.

Write content in the game's own package: `packages/<package>/init.lua`, or other files pulled in with `include("doors/wooden.lua")`.

## Model

- An **entity** reacts through its **machine**: it is in one state at a time.
- Entities tell the **world** what happened by emitting events. They cannot reach each other directly.
- The world answers with **rules** within the same tick: send an event to entities of one type, create an entity, or add a scene.
- Events from outside (today, those listed in a scene) reach entities at once.
- The world has **no end**. The tick is only its step counter, and a scene adds to the world and never finishes it.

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

register.machine("demo:moth_life", {
    initial = "flying",
    states = {
        flying = { on = { ["demo:ring"] = "gone" } },
        gone = { destroy = true },
    },
})
register.entity("demo:moth", { components = {}, machine = "demo:moth_life" })

register.rule("demo:opening_rings", { on = "demo:opened", send = "demo:ring", to = "demo:bell" })
register.rule("demo:opening_draws_moths", { on = "demo:opened", spawn = "demo:moth" })

-- runs every tick, whatever the state
register.system("demo:time", {
    with = { clock = "demo:clock" },
    run = behavior.move { value = "clock.time", to = "clock.never", speed = "clock.rate" },
})

register.scene("demo:night", { entities = { { name = "owl", type = "demo:moth" } } })
register.rule("demo:bell_brings_night", { on = "demo:rang", scene = "demo:night" })

register.scene("demo:start", {
    entities = { { name = "front", type = "demo:door" }, { name = "bell", type = "demo:bell" } },
    events = { { tick = 0, name = "demo:interact", target = "front" } },
})
```

Replace `demo` with the package name.

## Deciding by values

A system changes needs in every state; `when` reads them and picks what to do. The first entry matters most.

```lua
register.component("demo:thirst", { value = 0, zero = 0, max = 100, rate = 5, thirsty = 60, drinking = 80 })

register.machine("demo:villager_life", {
    with = { thirst = "demo:thirst" },
    initial = "idle",
    states = {
        idle = { when = { { value = "thirst.value", at_least = "thirst.thirsty", to = "drinking" } } },
        drinking = {
            run = behavior.move { value = "thirst.value", to = "thirst.zero", speed = "thirst.drinking" },
            done = "idle",
        },
    },
})

register.system("demo:grow_thirst", {
    with = { thirst = "demo:thirst" },
    run = behavior.move { value = "thirst.value", to = "thirst.max", speed = "thirst.rate" },
})

register.entity("demo:ana", {
    components = { ["demo:thirst"] = { value = 30 } },
    machine = "demo:villager_life",
})
```

To give each character values of its own, give them in the scene (see Entities of their own below), or register one type per character (`demo:ana`, `demo:bento`) and let them share machines. A rule that names a type reaches all of its entities; to reach one, see Reaching one entity.

## Rules of registration

- Names are `namespace:name` using `a-z`, `0-9` and `_`. A package registers only in its own namespace, and each name once.
- Register before use: components, then machines and systems, then entities, then scenes, then rules. Order inside `init.lua` matters.
- `register.component(name, fields)`: each field is a number, a boolean or a text, and the value given is its default. `{}` makes a tag. There are no vectors or tables as fields.
- A text field (`name = ""`) is only there to be shown, in the `--debug` log: behaviors and `when` reject it and it never changes. At most 64 bytes, without control characters. For a character sheet, give each character its own type: `["demo:person"] = { name = "Ana", surname = "Moleiro" }`.
- `register.machine(name, { with, initial, states })`:
  - `with` (optional) maps an alias to a component; behaviors refer to fields as `"alias.field"`. An entity using the machine must have these components.
  - `states` maps a state name (`a-z`, `0-9`, `_`) to `{ on, when, run, done, emit, destroy }`, all optional.
  - `destroy = true`: the entity emits `emit`, if any, and ceases to exist at the end of the tick. Such a state has no `on`, `when`, `run` or `done`, and cannot be `initial`.
  - `on` maps an event name to the next state. A state ignores events it does not list. `{ to = state, store = "alias.field" }` instead of the state also writes the number the event carries into the field.
  - `when` is a list of `{ value, at_least | at_most, to }`, so that field values choose the next state. `value` and the bound are `"alias.field"` number fields (a constant needs a field of its own), and both comparisons include the bound. They are checked as soon as the state is entered by a transition, and every tick while in it, before `run`, in the order written; the first that holds is taken. A chain of conditions that hold runs at once, through at most as many states as the machine has, so states that lead to each other stop there until the next tick. One comparison per entry: chain two states for "and". A state meant to last must not have a condition that already holds.
  - `run` is a behavior executed every tick while in the state. `done` (needs `run`) is the state entered when the behavior finishes.
  - `emit = { name = event, carry = "alias.field" }` sends the field's value with the event; `send` rules pass it on, and `carry2 = "alias.field"` adds a second number, kept by `store2` (see Reaching one entity). Of the values emitted before the rules answer, the largest is kept, with its second number; an event emitted again after that waits for the next tick with its value. Events from scenes carry none. This is how one entity's value (an attack) meets another's (a guard): store it, then compare with `when`.
  - `emit` is an event emitted **every time** a transition enters the state. The initial state does not emit at spawn. If returning to a place must not announce it again, use a separate state without `emit`.
- `register.entity(name, { components = { [component] = { field = value } }, machine = name })`. `machine` is optional, one per entity.
- `register.rule(name, { on, ... })`: answers `on`, emitted by an entity or sent by a scene, in the same tick, with exactly one of:
  - `send = event, to = type`: every entity of the type receives the event. `to` must have a machine.
  - `spawn = type`: one entity is created, in its initial state (which does not emit). It acts from the next tick.
  - `scene = name`: the scene's entities and events are added; what exists stays. It can be added again and again.
  `to` can instead be `"emitter"` or `"carried"`, and `spawn` can have `at = "emitter"`: see Reaching one entity. An `override` creates no new type. There is no limit on entities: a spawn or scene rule that feeds itself needs a `destroy` state to balance it.
- `look = "package:name"` in `register.entity` (or `register.override.entity`) draws it with `models/name.glb` of that package. The file must exist at boot. See Appearance.
- `register.system(name, { with, without, run })`: runs `run` every tick (60 per second) on every entity with all of `with` and none of `without`. Systems do not receive events.
- `register.scene(name, { entities, events })`: `entities` is a list of `{ name, type }`, `events` an optional list of `{ tick, name, target }`, with `tick` counted from when the scene enters the world. Without `target`, the event reaches every entity whose current state accepts it. **The first registered scene starts the world**; others enter through rules.
- Entities in a scene take the values of their type, except those they are given: see Entities of their own.

## Entities of their own

A scene entity can have values that differ from those of its type, in a `values` table shaped like `components`:

```lua
register.component("demo:hp", { left = 3 })
register.entity("demo:wolf", { components = { ["demo:hp"] = {}, ["engine:position"] = {} } })
register.scene("demo:field", { entities = {
    { name = "wolf1", type = "demo:wolf", values = { ["engine:position"] = { x = 12, z = 4 } } },
    { name = "wolf2", type = "demo:wolf", values = { ["demo:hp"] = { left = 9 } } },
} })
```

- The type must already have the component, and the field must exist. A mod's override of the type still applies to every field the scene does not give.
- A speed given here must be greater than zero, as everywhere.
- Fields of a component have no order of their own: refer to a field by its name, never by its position in the table.
- `engine:self` is the other engine component. Name it in `components` (`["engine:self"] = {}`) and the engine sets its two fields when the entity is created: `id`, the entity's own number, and `gen`, the generation of that number. The scene cannot give it.

## Reaching one entity

A rule that names a type reaches all of its entities. Two more targets act once for each entity that emits the event, so entities that emit it in the same tick each get their own answer:

- `send = event, to = "emitter"`: the entity that emitted the event receives `event`, with the number the emitter carried, if any.
- `send = event, to = "carried"`: the entity whose `engine:self.id` and `engine:self.gen` the emitted event carries receives `event`. Every state that emits it must have `carry` (the id) and `carry2` (the generation), as in the example. An id of an entity that ceased to exist reaches nobody, not even a new entity that took its index.
- `spawn = type, at = "emitter"`: the new entity starts at the `engine:position` of the entity that emitted the event. The spawned type and every type that emits the event need `engine:position`.

```lua
register.component("demo:aim", { target = 0, gen = 0 })
register.machine("demo:hero_logic", {
    with = { aim = "demo:aim" },
    initial = "ready",
    states = {
        ready = { on = { ["demo:go"] = "swing" } },
        swing = { emit = { name = "demo:swung", carry = "aim.target", carry2 = "aim.gen" } },
    },
})
register.entity("demo:hero", {
    components = { ["engine:self"] = {}, ["demo:aim"] = {} },
    machine = "demo:hero_logic",
})
register.rule("demo:hit_lands", { on = "demo:swung", send = "demo:struck", to = "carried" })
```

- Each of these rules needs an entity that emits the event, or the boot fails. An event from outside (a scene, a player's choice) has no emitter and does not reach through them.
- An entity takes part once a tick for each event: if it emits it again, the second time waits for the next tick, and a third in the same tick is lost.
- An id is the entity's index, and its generation tells it from an older entity that had the same index. Both are numbers, exact up to 16 777 215 (the generation wraps after that many reuses of one index).
- A field comes to hold the id and generation of another entity (a target) through the second number: an entity emits its own `engine:self.id` with `carry` and `engine:self.gen` with `carry2`, a `send` rule hands both on, and `on = { event = { to = state, store = "alias.field", store2 = "alias.field" } }` keeps them. Of several entities that emit in the same tick, the one with the largest first number is kept, with its own second number.
- `carry2` only goes with `carry`, and only rules that reach by id read it.

## Controls

`register.controls(name, { entity, keys })` says which entity a player controls and what its keys do. Only a window reads the keyboard: `ForgeExten run --window` and `ForgeExten join --window`. One per game.

```lua
register.component("demo:walk", { speed = 4, forward = 1 })
register.machine("demo:walker_logic", {
    with = { pos = "engine:position", walk = "demo:walk" },
    initial = "idle",
    states = {
        idle = { on = { ["demo:w_down"] = "forward", ["demo:e_down"] = "climbing" } },
        forward = {
            run = behavior.step { value = "pos.z", by = "walk.forward", speed = "walk.speed" },
            on = { ["demo:w_up"] = "idle" },
        },
        -- the exit of a zone: the entity of the player emits it (see Zones)
        climbing = { emit = "demo:go_up", on = { ["demo:arrived"] = "idle" } },
    },
})
register.entity("demo:walker", {
    components = { ["engine:position"] = {}, ["demo:walk"] = {} },
    machine = "demo:walker_logic",
})
register.controls("demo:keys", {
    entity = "demo:walker",
    keys = { w = { down = "demo:w_down", up = "demo:w_up" }, e = { down = "demo:e_down" } },
})
```

- A key goes down and comes up. Each key lists an event for `down`, for `up` or for both; the entity's machine must hear every event listed, or the boot fails. A held key sends nothing again: the state it started keeps running until `up`.
- The controlled entity is the first of the type, by index. If it ceases to exist, the next one is. Without one, keys do nothing.
- Key names: `a` to `z`, `0` to `9`, `space`, `left`, `right`, `up`, `down`, `shift`, `ctrl`, `enter`, `escape`.
- Events reach the entity at the tick after the key, as from outside: rules do not answer them through `emitter` or `carried`, since nobody emitted them.
- An entity has one machine, so two keys held together need states for the pair (`forward_left`) or a second entity. This is the cost of keys as events.
- `play`, and `run` or `join` without a window, have no keys.

## Bodies and contacts

`engine:body` gives an entity a round body on the ground, in the x and z of `engine:position` (y is ignored). Use it without registering it, like the position, and the entity must have `engine:position`.

| Field | Default | Meaning |
| --- | --- | --- |
| `radius` | 0.5 | meters; a body with no positive radius, or with a position that is not a finite number, is left out |
| `solid` | 0 | 1: pushes other solid bodies apart and is pushed |
| `fixed` | 0 | 1 with `solid`: nothing pushes it, a wall |

`register.contact(name, { a, b, event })` tells the content when a body of type `a` and one of type `b` overlap (touching exactly is not overlapping). Each gets `event`, which carries the other's id and generation, so `on = { event = { to = state, store = "alias.field", store2 = "alias.field" } }` keeps them and a rule `to = "carried"` can then reach it. `a` and `b` can be the same type.

```lua
register.machine("demo:fighter_logic", {
    initial = "calm",
    states = {
        calm = { on = { ["demo:touched"] = "met" } },
        met = {},
    },
})
register.entity("demo:fighter", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.6, solid = 1 } },
    machine = "demo:fighter_logic",
})
register.contact("demo:bump", { a = "demo:fighter", b = "demo:fighter", event = "demo:touched" })
```

- A contact is told on every tick that the bodies overlap, not once. A state that must react once leaves the state that hears it.
- Contacts are found after systems have moved the bodies, and rules answer them in the same tick.
- One push for each overlapping pair, so a pile of solid bodies may need a few ticks to open up.
- Limits for each tick: 8 touches and 64 pair checks for each entity of the world's capacity. A crowd past them loses the last touches and the log says "too many bodies close together".
- Bodies in a contact must have a body, and one of the two types must have a machine that hears the event, or the boot fails.

## Scenery

Trees, rocks and walls that stand still and are alike are not entities: they are scenery, one bit for each cell, so millions cost little.

- `register.scenery(name, { look, radius, cell, solid, becomes })` makes a type. `radius` is of one piece; `cell` (meters, at least twice `radius`) is the room it takes; `solid` pushes bodies out.
- A scene fills rectangles with it: `scenery = { { type, x, y, z, width, depth, density, seed } }`. `x`, `z` are a corner, `density` is the part of the cells with a piece, and the same seed gives the same places.
- Scenery has no machine, fields or events, and rules that reach every entity do not reach it. Only bodies that are not `fixed` meet it.
- To make it react, give it `becomes`, an entity type with `engine:body` (radius at least the piece's), and `register.contact` between a moving type and the scenery name: the touched piece turns into that entity at the end of the tick, and the contact is told from the next. Without such a contact it only pushes.
- In that entity, a state with `destroy = true` leaves the cell empty; `settle = true` gives the cell its piece back.
- Order: the entity of `becomes`, then the scenery, then the contacts and scenes that name it.
- A window draws the pieces near the camera, or from the start of each layer without one (at most 65536 at once): the model of `look`, or a cube as wide as the piece.
- A server tells each client which layers are in the world and which cells changed within 60 meters of its player; the client makes the rest from its own copy of the packages.

```lua
register.machine("demo:stump_logic", {
    initial = "struck",
    states = {
        struck = { on = { ["demo:chopped"] = "falling" } },
        falling = { destroy = true },
    },
})
register.entity("demo:struck_tree", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.5, solid = 1, fixed = 1 } },
    machine = "demo:stump_logic",
})
register.entity("demo:lumberjack", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.5, solid = 1 } },
})
register.scenery("demo:tree", { radius = 0.5, cell = 2, solid = true, becomes = "demo:struck_tree" })
register.contact("demo:chop", { a = "demo:lumberjack", b = "demo:tree", event = "demo:chopped" })
register.scene("demo:forest", {
    scenery = { { type = "demo:tree", x = 20, z = 20, width = 100, depth = 100, density = 0.2, seed = 7 } },
})
```

## Camera

`register.camera(name, { follow, range })` makes the window's camera follow the first entity, by index, of the type `follow` (it needs `engine:position`) and show `range` meters around it, from 1 to 10000, 10 if left out. One per game. Without it, or while no entity of the type exists, the camera shows everything that has been drawn. The view is the same fixed one, from above and in front. In `join --window` the camera follows the entity of that player, whatever `follow` says, and a game without a camera shows everything received.

```lua
register.camera("demo:camera", { follow = "demo:walker", range = 14 })
```

## Hud

`register.hud(name, { entity, lines })` shows lines of text in the top left corner of the window, about the first entity, by index, of the type `entity`, which needs a machine. One per game. Each line is written like a message: `{field}` is replaced by that field's value now and `{field%}` by the value times 100, from 1 to 8 lines of at most 160 bytes, each field in exactly one component of the entity. Only a window shows it, and nothing shows while no entity of the type exists. In `join --window`, a hud of the type that `register.controls` names is about the player's own entity; of another type, about the first of it, the same for every player.

```lua
register.hud("demo:hud", { entity = "demo:walker", lines = { "Step: {speed}", "Position z: {z}" } })
```

- The letters are Latin-1 (accents of Portuguese, French, Spanish and so on); any other character shows as `?`. Write the text in UTF-8.
- The font is Liberation Sans, under the SIL Open Font License. `ForgeExten licenses` prints the notice that goes with the executable.

## Zones

`register.zone(name, { scene, neighbors, exits, arrive })` divides the world in parts that one process each runs (`ForgeExten serve --zone name`, see the `forgeexten-game` skill). `scene` is the scene the zone starts with (one zone for each scene); `neighbors` are the zones a player can go to; `exits` maps an event to a neighbor; `arrive` is an event the player's entity is sent when it comes into the zone. Needs `register.controls`. The first zone registered is where new players start.

```lua
register.zone("demo:ground", { scene = "demo:start", neighbors = { "demo:upper" },
    exits = { ["demo:go_up"] = "demo:upper" } })
register.zone("demo:upper", { scene = "demo:field", neighbors = { "demo:ground" },
    arrive = "demo:arrived" })
```

- When the entity of a player emits an exit (the `climbing` state above), the process asks the one of the other zone to take it, and the player is told where to go. Its type, state and values go with it (not its id: it gets a new one, and ids kept in fields go stale, which the generation catches).
- The entity is put in the state it had, without emitting it. `arrive` is how the content moves it or changes its state: the entity must hear it, or the boot fails. The same for an exit: the entity must emit it.
- Each process has its own world: entities of other zones are not seen, and events do not cross.
- A player that cannot be handed over (the other process is not there or said no) stays where it is.

## Messages

`register.message(event, text)` is the line the log shows when an entity emits the event, with `{field}` replaced by that field of the emitter, as in `register.message("demo:died", "{name} {surname} dies at {age}.")`.

- Every entity type that emits the event needs exactly one component with each field, or the boot fails.
- `""` hides the event. Once a game has any message, events without one, spawns and removals show only with `--debug`.
- Braces only hold field names. At most 160 bytes and 8 fields. Any language.
- The players of a server hear the messages of what happens within 60 meters of them, and of entities without `engine:position`: give a position to what should only be heard nearby.
- Register after the entities of the same package or before: it is checked at the end of boot. A mod changes a line with `register.override.message`.
- The log writes the tick and the world time before the text, so do not write them in it.
- One line per event: a message about one character needs an event of its own (`demo:ana_died`).

## Activities

`register.activity(machine, state, text)` is what the log says **on every tick** about each entity in that state, as in `register.activity("demo:walk", "going", "{name} walks ({done%}% of the way).")`. Use it so that the time between events is told too.

- Fields work as in messages, with the values the entity has at the end of the tick. `{field%}` shows a number field times 100, without decimals; it works in messages too.
- An entity whose event was told this tick gets no activity line for it: the event stands for it. A hidden event (`""`) does not.
- A state without an activity says nothing, as does `""`. Give every state of a machine a sentence if no entity should go silent.
- Every entity type using the machine needs exactly one component with each field. Register after the machine; a package speaks only for its own machines, and a mod changes a line with `register.override.activity`.
- Output is large: lines are entities times ticks, 60 ticks a second.

## Calendar

`register.calendar(name, { ticks_per_day, days_per_year, text })` says what a tick is in the world, so the log dates lines by it instead of the time run. One per game, in the package's namespace, and it cannot be overridden.

- Both numbers are whole, from 1 to 1000000. `text` is optional (default `"year {year}, day {day}, {hour}h"`) and shows only `{year}`, `{day}` (both from 1) and `{hour}` (a 24th of a day), at most 160 bytes.
- It changes only how ticks are told. `move` speeds stay per real second at 60 ticks a second, so with one tick an hour, covering a range in `n` hours takes `speed = range * 60 / n`.
- There is no built-in day or night: make an entity whose states emit them, and rules that tell whoever cares.

## Roles

`register.role(name, { title, set, news, watch, choices })` makes the game playable with `ForgeExten play`. Without a role there is nothing to play; `run` ignores roles.

- `title` is shown to the player, also when there are several roles to pick from.
- `set` maps entity types to components to values, shaped like `components` in `register.entity`: what those types start with for whoever plays this role, and only then. Use it to turn on a field, such as `ruled = 1`, that a `when` reads to ask instead of deciding.
- `news` is a list of events whose message lines the player is told. Everything else is silent.
- `watch` is a list of entity types whose activity lines are shown before each choice.
- `choices` is a list of `{ on, text, options }`. When an entity emits `on`, time stops and the player is asked `text`, with 1 to 9 `options` of `{ text, send }`. The chosen `send` goes to every entity, as a scene event without target does, so give it a name only the asker listens to. Texts take `{field}`s of the entity that asked, as messages do.
- A state that asks must wait: no `run` or `done` that leaves it, and an `on` for each option's `send`.
- Options have no conditions: emit a different event for each situation, each with its own choice.
- Nothing the world needs to keep working may wait for an answer: questions can be months apart, and a player may answer nothing useful. Let the entity do its usual thing and make the order change it.
- The same event asks once a tick, however many entities emit it.
- The boot fails when no state emits a `news` or `on` event, or nothing hears a `send`.
- A world that asks nothing for a calendar year (an hour of running without a calendar) stops to let the player leave.
- Roles cannot be overridden by a mod.

## Appearance

Only `ForgeExten run --window` and `ForgeExten join --window` draw. Lua names a model; C++ reads it.

- A model is a binary glTF 2.0 `.glb` with everything inside: triangle meshes, node transforms, base color and a PNG base color texture (at most 4096 pixels a side). Animations, other material properties, external files, sparse or compressed data and required extensions are not supported. Units are meters, +Y up.
- `engine:position` is the one component the engine defines, with fields `x`, `y`, `z`. Use it without registering it: `components = { ["engine:position"] = { x = -4 } }`. Systems and states can `move` it. Without it, an entity stands in an automatic grid.
- Without `look`, an entity is a cube colored by its type. The current state shades models and cubes.
- Entities of one type start at the same position unless the scene gives them another: see Entities of their own.

## Order inside a tick

Scene events that are due are applied first, and rules answer what waited. Then states run (conditions, then `run`), rules answer what the states emitted and what comes of that, systems run, and last entities are created and destroyed.

- A cause and its effects share a tick: A emits, a rule sends, B changes state and emits, another rule answers.
- Each event reaches the rules once a tick. Emitted again after that, it waits for the next tick, which is how entities that feed each other do not loop. Several entities emitting it before the rules answer count as one, so it spawns one entity.
- An entity takes one transition per event delivered or `done`, followed by the conditions that hold. A state entered from the rules after the states ran starts its `run` on the next tick.
- `done` still takes a tick: a state that only waits for `run` to finish is how to make something happen later.

## Behaviors

| Behavior | Arguments | Effect |
| --- | --- | --- |
| `behavior.move { value, to, speed }` | three number fields, all required | Takes `value` toward `to` by `speed` per second. Finished when it arrives. `speed` must be greater than zero |
| `behavior.set { value, to }` | two number fields, both required | Copies `to` into `value`. Finished at once |
| `behavior.add { value, by }` | two number fields, both required | Adds `by`, which may be negative, to `value`. Finished at once |
| `behavior.step { value, by, speed }` | three number fields, all required | Adds `by` times `speed` per second to `value`, every tick it runs. Never finished, so a state that steps needs no `done` and ends by an event. It can run in a system. `by` may be negative or zero |

`set` and `add` run once, so they only go in a state `run`, and the state needs `done`. A system runs every tick and rejects them; only `move` and `step` run in a system. There are no constants: the number goes in a field of its own, as with `when`. Each one takes its state and a tick, since `done` is followed in the same tick and the next state starts its `run` on the next tick. A state whose `when` holds on entry skips its `run`, so it does not apply them. Example, a purchase:

```lua
register.component("base:purse", { coins = 10, price = -3 })
register.machine("base:buyer", {
    with = { purse = "base:purse" },
    initial = "pay",
    states = {
        pay = { run = behavior.add { value = "purse.coins", by = "purse.price" }, done = "bought" },
        bought = { emit = "base:bought" },
    },
})
register.entity("base:buyer", { components = { ["base:purse"] = {} }, machine = "base:buyer" })
```

## Check the result

To try a role as an agent, pipe the answers, one a line, and bound the run: `printf '1\n2\nq\n' | ForgeExten play --role demo:lord --ticks 600`. The end of the input leaves the game.

`ForgeExten run` goes on at 60 ticks per second until interrupted, so as an agent always use `ForgeExten run --ticks 600` in the game folder, which runs 600 ticks at once and stops. Add `--debug` to see field values. Use the `forgeexten-debug` skill when the boot fails or the log is not what you expect.
