# 0024. Roles and choices make a game playable

- Date: 2026-11-30
- Status: approved in advance, implemented, tested. The choice of terminal control is reversible: the user left that question unanswered and asked for open points to be decided and recorded.

## Context

The realm ran by itself. Nobody played: there was no input, no one to be and no decision to take.

## Decision

- `register.role(name, { title, set, news, watch, choices })`. One registration holds what a player starts with, sees and decides.
- `ForgeExten play [--role name] [--ticks N]` runs ticks as fast as they go and stops at a choice. The player types the number of an option, or q.
- A choice is asked when an entity emits its event. The chosen event is sent from outside with `Game::send`, so the world needs no new mechanism.
- `set` changes entity types before the game exists, so `run` and `Game` behave as before.
- `news` filters the log to what concerns the role. `watch` reuses activities as the board of the village.
- A year without a question stops anyway, so that a world with no one left to ask does not run forever.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Commands typed at any time | Needs input without blocking the loop, and time pressure nobody asked for |
| Keys in `--window` | The engine draws no text |
| Choices written in Lua callbacks | Lua only describes content at boot |
| Separate `register.choice`, `register.view` | Four registrations that only mean something together |
| An existing narrative engine, such as ink | A new dependency and a second description of the world |

## Limits

- No save: leaving loses the game. (`run` and `serve` can save since [ADR 0036](0036-saving-the-game.md); `play` still cannot.)
- Options have no conditions; content asks different questions instead.
- Answers cannot carry a value or pick a target: each pair needs its own event.
- Roles cannot be overridden by mods.
- One player, one role per run.

## Revisit when

- a game needs real time pressure or to be played in the window;
- options multiply because of the missing conditions or targets;
- sessions get long enough to need saving.

## Sources

Read on 2026-11-30, as a summary by a fetch agent.

- [ink, Running your ink](https://raw.githubusercontent.com/inkle/ink/master/Documentation/RunningYourInk.md): the host advances until choices are pending, shows them, receives an index and goes on.
