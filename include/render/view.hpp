#pragma once

#include "content/content.hpp"
#include "runtime/game.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace forgeexten::render {

// How the world looks while scripts say nothing about it: every entity is a
// cube in a grid, colored by its type and shaded by its state. No graphics API
// here.

// One cube, as the shaders read it.
struct Cube {
    std::array<float, 3> position;
    float size;
    std::array<float, 4> color;
};

// Column-major, for Vulkan clip space: y points down and depth goes from 0
// to 1.
using Matrix = std::array<float, 16>;

// Side of the square grid that has `cells` cells.
std::uint32_t grid_columns(std::uint32_t cells);

// Replaces `out`. An entity keeps its cell while `columns` stays. Allocates
// only if `out` lacks room.
void layout(const content::Content &content,
            std::span<const runtime::EntityView> entities,
            std::uint32_t columns, std::vector<Cube> &out);

// A fixed camera, above and in front, that sees the whole grid. `aspect` is
// width divided by height.
Matrix view_projection(std::uint32_t columns, float aspect);

} // namespace forgeexten::render
