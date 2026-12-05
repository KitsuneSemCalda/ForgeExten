# 0007. Source layout and namespaces

- Date: 2026-11-29
- Status: approved, implemented and tested. [ADR 0048](0048-server-and-client-apart.md) adds the modules `net`, `server`, `client` and `app` and makes the engine a library of its own.

## Decision

```
include/            src/                tests/
  AK/                 AK/                 AK/
  ecs/                ecs/                ecs/
  content/            script/             script/
  script/             runtime/            runtime/
    detail/           main.cpp
  runtime/
```

- Headers are in `include/`, implementations in `src/`, and each module has its own folder.
- Includes name the module: `#include "ecs/world.hpp"`.
- `AK` is the engine's base library, after SerenityOS and Ladybird: general building blocks (today `VERIFY`, `RedBlackTree`, `SparseSet`), each with its header, implementation and tests under `AK/`. It uses only the standard library and itself, and its namespace is `AK`. No code is copied from Ladybird.
- The other modules have the namespaces `forgeexten::ecs`, `content`, `script` and `runtime`.
- Headers private to a module are in its `detail/` folder.
- The script loader is split into `values`, `loader`, `behaviors`, `sandbox` and `packages`.

## Alternatives

| Question | Not chosen |
| --- | --- |
| Folders | A `forgeexten/` include prefix; the engine as a separate library target |
| Script loader | Keep one file of 751 lines |
| Namespaces | A single `forgeexten` namespace; none |
| Base blocks | Spread over `core/` and `ecs/` by user (the first layout); a lowercase `ak/` with `forgeexten::ak` |

Chosen by the author. No external sources were researched.

## Cost

Without a prefix, an include such as `"core/verify.hpp"` can collide with a dependency that uses the same path.

## Verified

The demo output and the test and assertion counts were the same before and after.

## Revisit when

- the engine is used as a library by other projects;
- an include path collides with a dependency.
