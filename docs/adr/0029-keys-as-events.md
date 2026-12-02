# 0029. Keys as events, and a step behavior

- Date: 2026-12-01
- Status: approved (the user chose keys as events over actions that write fields, against the recommendation), implemented and tested. The window was not tried with a real keyboard: the key path from SDL to the game is tested up to the scancode table and `Game::press`.
- Lifts the limit of [ADR 0010](0010-machines-and-world-rules.md) and [ADR 0024](0024-roles-and-choices.md) that the only input is the choices of `play`. Extends [ADR 0026](0026-set-and-add.md) (behaviors).

## Context

Real-time action needs continuous input: hold a key to walk. Until now the only input was a numbered choice with time stopped. The next modules (collision, a server) need the same idea of a controlled entity, so the table that says what a key does belongs to the content, not to the window.

## Decision

- `register.controls(name, { entity, keys })`, one per game. `keys` maps a key name to `{ down = event, up = event }`, each optional, at least one. The machine of `entity` must hear every event listed, or the boot fails.
- `Game::press(key, down)` sends the event of that key and edge to the controlled entity with `Game::send`, and `Game::controlled()` is the first entity of the type, by index. The window collects SDL key events (without repeats) in `Window::keys()`, and `run --window` hands them to `press` after each poll, so a key acts at the next tick.
- `content::Key` is the game's own list (a to z, 0 to 9, space, arrows, shift, ctrl, enter, escape); `render::key_from_scancode` turns an SDL scancode into one. A server will turn what it receives into the same keys.
- `behavior.step { value, by, speed }` adds `by * speed` per second to `value`, every tick, and is never done. A state with it needs no `done` and ends by an event; a system can run it. This is what a key held down needs.

```lua
forward = {
    run = behavior.step { value = "pos.z", by = "walk.forward", speed = "walk.speed" },
    on = { ["demo:w_up"] = "idle" },
},
```

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Keys written as values into fields each tick, read by `when` and `step` (the recommended option; Godot and Unity separate named actions from keys) | The user chose events. It handles two keys held together with no extra states |
| An `engine:input` component the window fills | Same as above, and ties the content to one device |
| Polling the keyboard state in the loop | Loses the edge: the content would have to find press and release itself |

## Limits

- An entity has one machine (ADR 0010), so two keys held at once need states for the pair or a second entity. Walking in eight directions takes nine states. This is the cost of keys as events, and the first thing the real game will meet.
- A key goes down and comes up as two events. A release the window never sees (focus lost while a key is held) leaves the state running. SDL sends key-up when the window loses focus, but this was not tried.
- The first entity of the type is the player's. Several players on one machine, or one entity for each connection of a server, need the next module.
- Events from keys have no emitter, so `to = "emitter"` and `"carried"` rules do not answer them (ADR 0027).
- Only the window reads keys. `play` and `run` without a window have none.
- No remapping, no gamepad, no mouse.

## Tested

`tests/runtime/test_controls.cpp`: key names are unique and found by name; scancodes map to keys; a key held for a second moves the entity 4 units and letting go stops it; only the first entity is controlled and the next one takes over when it is destroyed; edges without an event send nothing; no controlled entity and no controls send nothing; the boot errors (unknown entity, no machine, unknown key, empty key, empty list, an event nobody hears, an unknown field, a second set of controls). `tests/runtime/test_game.cpp`: `step` per tick, never done, ends by an event, runs in a system.

## Revisit when

- the nine-state walk shows up in a real game: then fields written by the engine (the recommended option) become the better choice, or an entity may have more than one machine;
- a server needs a controlled entity for each connection;
- a gamepad, a mouse or remapping is needed.

## Sources

Read on 2026-12-01.

- [SDL 3.4.20 `SDL_keyboard.h`](https://wiki.libsdl.org/SDL3/SDL_GetKeyboardState): `SDL_GetKeyboardState` and key events (headers of the installed package read as well).
- [Godot: Input examples](https://docs.godotengine.org/en/stable/tutorials/inputs/input_examples.html): named actions, polled each frame.
- [Unity Input System: Actions](https://docs.unity3d.com/Packages/com.unity.inputsystem@1.19/manual/Actions.html): actions apart from bindings.
