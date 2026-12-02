---
name: forgeexten-behavior
description: Handle a game rule that ForgeExten's Lua cannot express because no C++ behavior does it - specify the new generic behavior and implement it in the engine. Use when content needs something that state machines, rules, move, set, add and step cannot express.
---

# A behavior the engine does not have

Lua only describes content. A new kind of action needs C++ in the engine repository, never in the game.

## 1. Make sure it is needed

Try composing machine states, `when`, `done`, `emit`, world rules, `move`, `set`, `add` and `step` first.

## 2. Specify it, then ask

Write down, for the user to approve before any code:

- the Lua call, with each argument and its field type;
- when it is finished, which is what triggers a state's `done`;
- what it reads and writes;
- a content example from the game, and one from an unrelated game.

It must be generic: name it for what it does (`follow`), not for the game (`open_chest`). This changes a public API, so it needs approval.

## 3. Implement in the engine

Read the engine's `AGENTS.md` first and follow it. Without the engine source, stop after the specification.

| Where | What |
| --- | --- |
| `include/content/content.hpp` | A plain struct, added to the `Behavior` variant |
| `src/script/behaviors.cpp` | The `behavior.<name>` function and its resolution to field references |
| `src/script/loader.cpp` | Checks that can only run after everything is registered |
| `src/runtime/game.cpp` | An `apply` overload that returns true when finished, and any buffer reserved before the loop |
| `tests/script/`, `tests/runtime/` | The behavior, its invalid arguments, and no allocation in the loop |
| `skills/forgeexten-content/SKILL.md` | Document it |

In the game loop there are no virtual calls, no allocation, no exceptions and no recursion. A behavior must not create or destroy entities, or add or remove components.

After it is built, run `ForgeExten skills install` again so the installed skills match the engine.
