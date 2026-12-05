---
name: forgeexten-game
description: Create a ForgeExten game or mod and organize its packages - folder layout, package.lua manifest, dependencies, load order, namespaces and overriding another package's entities - and run it, save it, or serve it to players. Use when starting a game, adding a package or mod, splitting content into files, or running a server and joining it.
---

# ForgeExten games and packages

## New game

```sh
ForgeExten new my_game      # a-z, 0-9 and _; refuses an existing path
cd my_game
ForgeExten run              # runs ./packages until interrupted
ForgeExten run --ticks 600  # runs 600 ticks at once and stops
ForgeExten run --window     # draws it; with register.controls, `run` makes one entity of that type for you to move
ForgeExten run --save a.sav # also saves the game now and then and at the end (--save-every SECONDS)
ForgeExten run --load a.sav # goes on from a saved game of the same packages
ForgeExten play             # plays a role, asking choices in the terminal (--role NAME)
ForgeExten skills install   # installs the skills of this version for agents (~/.claude/skills)
ForgeExten licenses         # prints the license of the embedded font
ForgeExten serve            # runs the world and lets players join (port 7777, this machine only)
ForgeExten-server           # `serve` alone, same options, for a machine without graphics
ForgeExten join 127.0.0.1   # joins a server as a player (host or host:port); --window to draw it
```

```
my_game/packages/my_game/
    package.lua    -- return { name = "my_game", version = "0.1.0", depends = {} }
    init.lua       -- empty; the entry point
```

An empty game is valid: it logs that no scene is registered. Add content with the `forgeexten-content` skill.

## Add a package or mod

There is no command for this: create `packages/<name>/` with both files.

```lua
return { name = "big_doors", version = "0.1.0", depends = { "my_game" } }
```

- `name` equals the folder name. `version` is three numbers. `depends` lists package names, without version constraints.
- Every folder in the packages directory is loaded, except names starting with `.`.
- Dependencies load first, ties broken by name. A missing dependency or a cycle stops the boot.
- List in `depends` every package whose components, machines, entities or events you refer to, so that load order is guaranteed.
- A package registers only names in its own namespace.

## Change another package's entity

```lua
register.override.entity("my_game:door", {
    components = { ["my_game:swing"] = { open = 135 } },
})
```

The owner must be in `depends`. An override changes fields or adds components; it cannot remove them or change the machine. Later packages win. Only entities can be overridden.

## Several files

`include("doors/wooden.lua")` runs a file of the same package, with a path relative to the package folder. Paths that leave the package are rejected, and nesting is limited to 16.

Each package has its own Lua state: globals are not shared between packages. Only `math`, `string`, `table` and the base functions exist; there is no `require`, `io`, `os`, `load` or `dofile`.

## Server and players

`serve` runs the world in real time; each player that joins gets one entity of the type that `register.controls` names, at the position that type starts with, and the keys go to it.

- `--port N` (7777), `--max-players N` (64), `--public` to let other machines in. There is no encryption or login.
- `--receive-buffer KiB` (4096) is the room for what players send between two ticks. If the server warns that the system gave less, raise the limit of the system (`net.core.rmem_max` on Linux), or messages are lost with many players.
- `--save` and `--load` work as in `run`. A server that loads a game forgets the entities of the players of the run before. A saved game is refused if the packages changed names (components, fields, entities, machines, states, events) or scenery.
- Server and clients must be the same version of ForgeExten and load the same packages.

What a client gets and does:

- Every three ticks, the entities within 60 meters of its player, at most 64: their type, state and position. No field values.
- The scenery layers, and the cells that changed within 60 meters.
- The values that the hud shows, when what is seen in it changes (see Hud in `forgeexten-content`).
- The messages (`register.message`) of what happens within 60 meters, and of what happens to entities without `engine:position`; at most 8 each turn, the rest is lost. Activities are not told. `join` logs them as `run` does, and its window shows the last 6.
- It runs no world of its own and is asked no choices. `join` without a window logs `joined as N`, the messages and, each second, `N things near, tick T`.
- `join --window` draws what it was told and sends the keys. It draws 100 ms in the past, moving things smoothly between two states, so its own entity also answers to keys that much later.

A game with `register.zone` runs one process for each zone: `serve --zone NAME --link-key SECRET --link-port N --peer ZONE=LINKHOST:LINKPORT,CLIENTHOST:CLIENTPORT` (one `--peer` for each other zone; the second pair is where players are told to go; `--link-public` to let other machines link). Players start in the first zone; they go from one to another when their entity emits an exit. The processes trust each other by the shared key and nothing is encrypted: use a private network.

## Not available yet

Audio does not exist. Input is the choices of `play` and, in a window, the keys of `register.controls`; there is no mouse. A game is a world that logs to the terminal and that a window draws, with a camera and lines of text if the content registers them. Models go in `packages/<name>/models/*.glb` (see the `forgeexten-content` skill). Do not create folders or formats for anything else.
