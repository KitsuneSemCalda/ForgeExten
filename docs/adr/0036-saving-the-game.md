# 0036. Saving the game between ticks and putting it back

- Date: 2026-12-02
- Status: decided by me (the user asked for the stages; the format is reversible), implemented and tested; tried by hand with `run` and `serve`. Not tried with a game that lasts for days, nor with the window.
- Lifts the limit of [ADR 0024](0024-roles-and-choices.md) that there is no save, for `run` and `serve`. `play` does not save yet.

## Context

A world that never ends and has players in it must survive being stopped: a server restarted, a run interrupted. Until now every start was from the first scene.

## Decision

- `Game::save()` returns the game as bytes, between ticks. `Game::restore(bytes)` puts it in a new `Game` made from the same content and says what is wrong with the bytes if it cannot (`std::expected`).
- **What is kept.** The tick; the generation of every index and the order of the free ones (so that the next entity made gets the same index and generation as in the original); each live entity with its type, whether a scene named it and the name, the values of all its components and its state; which scenes have been loaded; the scene events still to come; the events that wait for the next tick with what they carry (both numbers); the emissions that wait (ADR 0027). Entities keep their ids and generations, so ids kept in fields (ADR 0028) stay good.
- **What is not.** What the last tick told (`emitted`, `doing`, the log); the window; the input that has not been sent. Messages that were being told are lost.
- **Format.** Little-endian, `FXSV`, a version, the fingerprint of the content, then the parts above, and `END!`. `restore` reads everything into plain lists first, checks every number (counts against what the file really has, indices against the capacity, types and states against the content, each index live or free exactly once) and only then touches the game. A game must be new: no entity, no tick.
- **Commands.** `run` and `serve` take `--save FILE`, `--load FILE` and `--save-every SECONDS` (default 60). A save is written next to the file and renamed, so that being cut leaves the last good one. Ctrl+C ends the run with a last save. A server that loads a game removes the entities of the players of the run before, since nobody is connected; each player that joins gets a new one.
- The fingerprint of the content moved from `net` to `content` (`content::fingerprint`), since the server, the client and the saved game all use it.

## Alternatives

| Option | Not chosen because |
| --- | --- |
| A text format (JSON, Lua tables) | Slower and larger for a world of 100 000 entities, and a numbers-only file needs less parsing to be careful about |
| Saving only the component values and replaying the scenes | The world is endless and rules spawn: entities, ids and generations must be exactly what they were |
| Saving at any moment, inside a tick | The tick has half-done state (answered events, doomed entities); between ticks the state is small and complete |
| Keeping player entities across restarts | There are no accounts: nothing says which player owns which entity |

## Limits

- No accounts: a player does not get its entity back after a restart.
- The version is 1 and nothing reads older ones: a change of the format needs a version and a reader for the old one if saves must last.
- A game that is saved with different content (a mod added, a value changed) is refused by the fingerprint, which only covers names, not values: a changed value in a package loads and is overwritten by what the save has.
- The name of an entity that a scene named is found again by its text among the scenes: with the same name in two scenes the first is shown. It only changes the log.
- Saving copies the whole world: for 100 000 entities the size and the time were not measured, and it happens inside the game's thread.
- `play` (roles and choices) has no save: its state would need the role as well.

## Tested

`tests/runtime/test_save.cpp`: for the door, the village and the realm, a game saved after some ticks and restored into a game with less room goes on exactly like the original, compared in full (all values, generations, the free order, names) at many points, and saves the same bytes at the end; the arena with a player held down on a key; events that wait and scene events at a later tick; an index reused keeps its generation and the next entity made is the same in both; another game, another version, not a save, an empty file, a game that is not new, all refused; the file cut at every length is refused; 3000 files with 1 to 4 random bytes changed never break the game that reads them, and a game that accepts one can run; a capacity that asks for the earth is refused. By hand: `run --save` then `run --load` continued from tick 200; a cut file, another game and a missing file gave clear errors; `serve` saved and loaded.

## Revisit when

- the size or the time of a save is felt for a big world: write only what changed, or on another thread from a copy;
- a mod must be able to change a game that has been saved: a version of the content;
- accounts exist: keep a player's entity by account;
- `play` needs to save.
