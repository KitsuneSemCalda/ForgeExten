# 0012. Rendering with Vulkan-Hpp and SDL3

- Date: 2026-11-29
- Status: approved, implemented and tested on Linux. Appearance was later given to scripts by [ADR 0013](0013-models.md). The window was opened on Wayland and an Iris Xe, without being looked at; the picture was checked offscreen.

## Decision

- `ForgeExten run --window` draws every entity as a cube in a grid: color from its type, shade from its state. Nothing is added to Lua. Without `--window`, `run` is unchanged.
- The `render` module owns Vulkan and SDL3. `runtime` does not depend on it and only lists entities with type and state.
- Vulkan-Hpp's `vk::raii` owns the objects; Vulkan 1.3 with dynamic rendering and synchronization2.
- Exceptions only at boot. A frame calls the C functions of the dispatchers, which return a result.
- The window reads no device: only whether it was asked to close.
- Simulation at 60 per second, presentation with vsync (FIFO), one frame in flight.
- SDL3 3.4.20, Vulkan-Hpp 1.4.335 and the loader come from xmake. GLSL is compiled by xmake's `utils.glsl2spv`.
- Allowed allocation in the loop: recreating the swapchain after a resize, and growing buffers with the entities.

## Alternatives

| Question | Not chosen |
| --- | --- |
| Window | GLFW (not installed or tried) |
| Appearance | `register.look` apart from logic; reserved components |
| First picture | Only the door; only an empty window |
| Exceptions | `VULKAN_HPP_NO_EXCEPTIONS`, which replaces the `vk::raii` constructors |
| Matrices | GLM |

## Limits

- Nothing says what a field means, so cubes do not grow or move.
- Types and states have no legend; colors of different types can look alike.
- The camera is fixed.
- Drawing is not checked for allocation: drivers allocate on their own.
- Under AddressSanitizer, llvmpipe reports 224 bytes leaked from code it generates, so a sanitized run on it alone fails. The Iris Xe driver is clean.
- The resize test uses SDL's offscreen driver, not a compositor.

## Revisit when

- models or textures are defined;
- a game needs to say how an entity looks;
- a platform that SDL3 does not cover is needed;
- sanitized tests must run on a machine without a GPU.

## Sources

Read on 2026-11-29.

- [Vulkan-Hpp](https://github.com/KhronosGroup/Vulkan-Hpp): `vk::raii` and exceptions
- [SDL3 Vulkan](https://wiki.libsdl.org/SDL3/CategoryVulkan)
- [GLFW Vulkan guide](https://www.glfw.org/docs/latest/vulkan_guide.html)
