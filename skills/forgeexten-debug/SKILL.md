---
name: forgeexten-debug
description: Diagnose a ForgeExten game - boot errors from Lua registration or packages, a scene that does nothing, entities that ignore events, or unexpected field values. Use when ForgeExten run fails or its log is not what was expected.
---

# Debugging a ForgeExten game

```sh
ForgeExten run [--debug] [packages directory]    # default directory: ./packages
```

- `[info] tick N: event -> target` is an event sent by the scene.
- `[info] tick N: event (entity)` is an event emitted by a behavior.
- `--debug` adds one line per component, with its fields: for every entity after each sent event, and for the emitting entity after an emitted one. It does not print every tick.

## Boot errors

`[error] boot failed: ...` names the problem; nothing runs. A message containing `register:` is a rejected registration or package, and names the item (`demo:door.components...`); the traceback under it gives `package/file.lua:line`. Anything else is a Lua syntax or runtime error. Fix the first one and run again.

Scripts have no time limit: if the boot hangs, look for an endless loop.

## The scene runs but nothing happens

Check in this order, using the log:

1. `no scene is registered`: add `register.scene`.
2. Another package registered a scene first; only the first one runs.
3. The scene's events: `tick` must be below `ticks`, and `name` must match a system's `on`. A misspelled event name is not an error, it is just an event nobody handles.
4. The target entity has every component in the system's `with` and none in `without`.
5. For movement: `swing` only acts while `moving` is true, usually set by `toggle`'s `activate`.
6. The scene ends before the movement does: increase `ticks` (60 per second).
7. A system waits for an event emitted by `swing`: emitted events do not trigger systems.
8. Systems run in registration order, and `add`/`remove` apply after all of them.

If the content is right and the engine still behaves wrongly, reduce it to the smallest package that shows the problem and report it as an engine bug. Do not work around it silently.
