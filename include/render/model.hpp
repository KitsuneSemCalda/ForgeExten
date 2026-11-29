#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace forgeexten::render {

// A model in memory, as read from a binary glTF file. No graphics API here.

struct Vertex {
    std::array<float, 3> position;
    std::array<float, 3> normal; // zero: lit from everywhere
    std::array<float, 2> uv;
};

struct Texture {
    std::uint32_t width = 1, height = 1;
    std::vector<std::uint8_t> rgba = {255, 255, 255, 255};
};

// Triangles that share a color and a texture.
struct Part {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::array<float, 4> color = {1.0f, 1.0f, 1.0f, 1.0f};
    Texture texture;
};

struct Model {
    std::vector<Part> parts;
    float radius = 0.0f; // farthest vertex from the origin, along any axis
};

// Reads triangle meshes with their node transforms, base color and base color
// texture (PNG). Animations and the rest of the material are ignored. Boot
// only: throws on anything it cannot read, naming `what`.
Model parse_model(std::span<const std::byte> glb, const std::string &what);
Model load_model(const std::string &path);

// A cube of side 1, for entities without a model.
Model cube_model();

} // namespace forgeexten::render
