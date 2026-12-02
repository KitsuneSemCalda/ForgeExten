# 0013. Models, textures and positions

- Date: 2026-11-29
- Status: approved, implemented and tested offscreen on Linux. Not seen in a window.

## Decision

- C++ reads and registers visuals; Lua only names them: `look = "package:name"` in an entity or an override is `models/name.glb` of that package.
- The format is binary glTF 2.0 with PNG textures inside the file.
- `cgltf` 1.15 parses it and `stb_image` (2026.03.18 package, PNG only) decodes textures.
- The file must exist inside its package at boot. It is read when a window is opened.
- Read: triangle meshes, node transforms, base color factor and texture. Everything else is ignored or refused.
- A model names no other file. The loader checks the bounds of everything it uses, since `cgltf_validate` alone does not.
- `engine:position { x, y, z }` is the engine's component. It exists once a script names it, and `engine` is a reserved namespace.
- The camera frames everything that has been drawn, and only widens.

## Alternatives

| Question | Not chosen |
| --- | --- |
| What a visual is | Built-in shapes with values from Lua; looks defined entirely in C++ |
| Where the reference goes | A `register.look` apart from the entity |
| Position | Part of the look; grid only |
| Format | OBJ with MTL and PNG: no hierarchy, animation or units |
| Parser | `fastgltf` (C++20, brings simdjson): not prototyped |

## Limits

- `stb_image` suggests another decoder where security matters, and mods bring files.
- One texture filter, no mipmaps, no color management; normals assume equal scales.
- No per-entity values in scenes, so a position is per type. [ADR 0027](0027-instances.md) lifts this limit.
- Each part of each model has its own memory allocation.

## Measured

A prototype with `cgltf` and `stb_image` under ASan and UBSan loaded a textured model, refused 1052 truncations and survived 20 000 damaged files, after a check was added for a mesh with no primitive that `cgltf_validate` had accepted. Loading time and drawing cost are not measured.

## Revisit when

- the engine accepts third-party mods (replace the PNG decoder, fuzz the loader);
- a game needs animation or more of the material;
- loading or drawing many models shows up in a profile.

## Sources

Read on 2026-11-29.

- [glTF 2.0](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html)
- [cgltf](https://github.com/jkuhlmann/cgltf), [fastgltf](https://github.com/spnda/fastgltf)
- [stb_image](https://github.com/nothings/stb/blob/master/stb_image.h): security note
- [Wavefront OBJ](https://en.wikipedia.org/wiki/Wavefront_.obj_file)
