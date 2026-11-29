# 0007. Source layout and namespaces

- Date: 2026-11-29
- Status: approved, implemented and tested.

## Decision

```
include/            src/                tests/
  core/               ecs/                core/
  ecs/                script/             ecs/
  content/            runtime/            script/
  script/             main.cpp            runtime/
    detail/
  runtime/
```

- Headers are in `include/`, implementations in `src/`, and each module has its own folder.
- Includes name the module: `#include "ecs/world.hpp"`.
- Each module has a namespace: `forgeexten::core`, `ecs`, `content`, `script`, `runtime`.
- Headers private to a module are in its `detail/` folder.
- The script loader is split into `values`, `loader`, `behaviors`, `sandbox` and `packages`.

## Alternatives

| Question | Not chosen |
| --- | --- |
| Folders | A `forgeexten/` include prefix; the engine as a separate library target |
| Script loader | Keep one file of 751 lines |
| Namespaces | A single `forgeexten` namespace; none |

Chosen by the author. No external sources were researched.

## Cost

Without a prefix, an include such as `"core/verify.hpp"` can collide with a dependency that uses the same path.

## Verified

The demo output and the test and assertion counts were the same before and after.

## Revisit when

- the engine is used as a library by other projects;
- an include path collides with a dependency.
