# 0005. Packages and mods

- Date: 2026-11-29
- Status: approved, implemented and tested.

## Decision

```
packages/base/
    package.lua    -- return { name = "base", version = "0.1.0", depends = {} }
    init.lua
```

- A package is a folder with `package.lua` and `init.lua`. The engine loads every package in one directory.
- `name` is the folder name, using a-z, 0-9 and _. `version` is three numbers. `depends` lists package names, without version constraints.
- Packages load after the packages they depend on, ties broken by name. A missing dependency or a cycle stops the boot.
- A package registers components, machines, entities, systems, rules and scenes only in its own namespace.
- `register.override.entity` changes fields of, or adds components to, an entity of a package listed in `depends`. Overrides apply in load order, so a later one wins.
- Each package runs in its own Lua state. `dofile`, `loadfile` and `load` are removed, and `require`, `io` and `os` are never opened.
- `include("sub/file.lua")` runs a file of the same package. Paths that leave the package, including through symbolic links, are rejected. Nesting is limited to 16.
- Only Lua source is accepted, never precompiled chunks.

## Alternatives

| Question | Not chosen |
| --- | --- |
| Manifest | `package.json` (needs a JSON library); no manifest (no dependencies) |
| Load order | A list kept by the game; alphabetical order |
| Overriding | None for now; last registration wins silently |
| Script access | No file reading at all; leaving `dofile` and `loadfile` |

## Limits

- Scripts are not limited in time or memory: an endless loop hangs the boot.
- Only entities can be overridden, and components cannot be removed.
- Referring to another package's component does not require listing it in `depends`; without that, load order decides whether it is found.
- Models are described in [ADR 0013](0013-models.md).
- Only tested on Linux.

## Revisit when

- mods need to override components, systems or scenes;
- packages need version constraints or optional dependencies;
- third-party mods make time and memory limits necessary;
- packages have to be loaded from archives.

## Sources

Read on 2026-11-29.

- [Factorio mod structure](https://lua-api.factorio.com/latest/auxiliary/mod-structure.html): manifest and dependency order
- [Factorio libraries](https://lua-api.factorio.com/latest/auxiliary/libraries.html): removed functions and restricted `require`
- [Luanti mods](https://api.luanti.org/mods/): namespaces, `depends` and explicit override
- [Bedrock manifest](https://learn.microsoft.com/en-us/minecraft/creator/reference/content/addonsreference/examples/addonmanifest)
- [sol2 environments](https://sol2.readthedocs.io/en/latest/api/environment.html)
