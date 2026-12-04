---
name: forgeexten-debug
description: Diagnose a ForgeExten game - boot errors from Lua registration or packages, a scene that does nothing, entities that ignore events, or unexpected field values. Use when ForgeExten run fails or its log is not what was expected.
---

# Debugging a ForgeExten game

```sh
ForgeExten run [--debug] [--window] [--ticks N] [--load file] [--save file] [packages directory]    # default directory: ./packages
```

Without `--ticks` the world never stops (60 ticks per second); as an agent always pass `--ticks N`.

- `[info] tick N: event -> target` is an event sent by a scene.
- `[info] tick N: event (entity)` is an event emitted by an entity entering a state.
- In a game with `register.message`, `[info] tick N (MM:SS): <the message>` replaces it, where `MM:SS` is how long the world had run (60 ticks a second, also with `--ticks`; minutes go past 59). A game with `register.calendar` shows its own date there instead, and events without a message, spawns and removals appear only with `--debug`. A missing line usually means no message, an empty one, or the event was not emitted.
- In a game with `register.activity`, every tick also writes one `[info] tick N (MM:SS): <sentence>` line per entity whose state has one and that had no event line, after the events of that tick. The output grows with entities times ticks, so use a small `--ticks` or filter it (`grep -v`, `grep "tick 719 "`).
- `[info] tick N: spawned name` and `destroyed name`. An entity not named by a scene shows as `type#index`.
- `--debug` adds, for a targeted entity, an emitting one and a spawned one, `name state=...` and one line per component. It also prints `rule name sends event`. It does not print every tick, nor state changes that emit nothing.

`--window` opens a window on the user's screen and needs Vulkan 1.3, so do not use it as an agent unless asked. `the system gave N bytes of receive buffer, not M` is a warning of `serve`: the system caps the buffer (`net.core.rmem_max` on Linux), harmless with few players. `serve failed: ...` and `join failed: ...` are boot errors of the network (a port in use, no controls in the game, a host that cannot be found); `the server refused: reason 2` means the game of the client is not the game of the server (load the same packages); `no answer from host:port` means nothing is listening; reason 5 is that the zone does not take new players (join the first one), and reason 4 that the process was not told to expect that player (the process that sent it, or the time, ran out). `the game has zones: say which one with --zone` and `a zone needs --link-key` are about starting a process of a world with zones. `no window: ...` means video or Vulkan could not start, or a model could not be read (`model <path> ...` says why); run without it. A missing model file stops the boot even without a window; its content is only read with one. With `--debug`, `vulkan: ...` warnings are validation messages, which are engine bugs.

## Warnings while running

- `entity capacity N exceeded, growing to M`: more entities than the room made at boot.
- `instance capacity N exceeded, growing to M`: a window has more things to draw than the room it had. With scenery this can show once or twice without anything being wrong.
- `too many bodies close together`, `too many fixed bodies close together`, `too much scenery close to the bodies`: a crowd past the limits of a tick; some touches or pushes are lost. Spread them out, or give scenery a larger `cell`.
- `cannot write ...` / `cannot read ...`: the file of `--save` or `--load`.
- `lost the server` (`join`): the connection ended.

## Boot errors

`[error] boot failed: ...` names the problem; nothing runs. A message containing `register:` is a rejected registration or package, and names the item (`demo:door.components...`); the traceback under it gives `package/file.lua:line`. Anything else is a Lua syntax or runtime error. Fix the first one and run again.

Scripts have no time limit: if the boot hangs, look for an endless loop.

## The scene runs but nothing happens

Check in this order, using the log:

1. `no scene is registered`: add `register.scene`.
2. Another package registered a scene first; only the first one starts the world, the others need a rule with `scene`.
3. The scene's events: `tick` counts from when the scene entered, and `name` must appear in a state's `on` or in a rule's `on`. A misspelled event name is not an error, it is just an event nobody handles.
4. The entity has a `machine`, and its **current** state lists the event. A `when` that holds may have left that state already; a state that never leaves through `when` may be comparing with `at_least` where it needs `at_most`, or the first entry that holds is not the one expected.
5. For movement: only the current state's `run`, or a system, moves values.
6. The run was too short: raise `--ticks` (60 per second).
7. An entity should react to another: that needs a `register.rule`; emitted events do not reach entities by themselves. `to` is the entity type.
8. A reaction repeats unexpectedly: `emit` fires every time the state is entered. A missing second reaction: an event reaches the rules once a tick; several emissions before that count as one, and a later one is answered on the next tick. A state that never shows: a condition held as it was entered and moved the entity on.
9. Systems run after the states, in registration order.
10. `entity capacity ... exceeded` again and again: something is spawned and never destroyed.
11. Scenery that never reacts: there must be `becomes` and a contact naming the scenery, the other type must have a body that is not `fixed`, and the machine of `becomes` must hear the event. The piece turns at the end of the tick, so the reaction starts on the next.

If the content is right and the engine still behaves wrongly, reduce it to the smallest package that shows the problem and report it as an engine bug. Do not work around it silently.
