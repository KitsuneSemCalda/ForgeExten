# 0031. A camera that follows an entity

- Date: 2026-12-01
- Status: decided by me while implementing (reversible; the user asked for the stages without choosing a camera), implemented and tested. The picture was not seen in a window: the tests check the projection and the target.
- Extends [ADR 0012](0012-rendering.md) (a fixed camera that frames everything drawn).

## Context

The window frames everything that has been drawn, and only widens. In a game with a player walking over a large world that frames too much to see. The camera has to go where the player goes.

## Decision

- `register.camera(name, { follow, range })`, one per game. `follow` is an entity type with `engine:position`; `range` is meters around it (1 to 10000, default 10).
- `Game::camera_target()` is the position of the first entity of that type, by index. The window then frames `render::around(target, range)`: a box of that size on the ground and a little over and under, through the same `view_projection` as before, so the fixed direction of view (from above and in front) stays and nothing in the matrix changed.
- While no entity of the type exists, the window frames everything drawn, as without a camera.

```lua
register.camera("demo:camera", { follow = "demo:walker", range = 14 })
```

## Alternatives

| Option | Not chosen because |
| --- | --- |
| Follow the entity the controls name | Two settings that must agree; a spectator or a boss camera would need a second path |
| A new matrix with an offset and an angle in Lua | More API than a game needs now; the box already fits the view |
| Smoothing | Not asked for; the box moves one tick at a time |

## Limits

- One fixed direction of view; no rotation, zoom or shake.
- The camera does not move softly: it jumps with the entity at each frame.
- Only `run --window` has a camera; a server has none.

## Tested

`tests/runtime/test_camera.cpp`: the target is the first entity by index and moves to the next when it is destroyed; none without a camera or entity; the projected target is the middle of the picture and the edges of the range are inside it; the boot errors (unknown entity, no position, range out of bounds, a second camera).

## Revisit when

A game needs to turn, zoom or look at something other than an entity, or the jump of the frame is felt in play.
