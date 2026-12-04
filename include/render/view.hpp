#pragma once

#include "content/content.hpp"
#include "runtime/game.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace forgeexten::render {

// Where and how each entity is drawn. No graphics API here.

// One thing to draw. The shaders read position, size and color.
struct Instance {
    std::array<float, 3> position;
    float size;
    std::array<float, 4> color; // multiplies the model's own
    std::uint32_t model;        // 0 is the cube, then content().models in order
};

// Column-major, for Vulkan clip space: y points down and depth goes from 0
// to 1.
using Matrix = std::array<float, 16>;

// The box that the camera has to show.
struct Frame {
    std::array<float, 3> low{-0.5f, -0.5f, -0.5f};
    std::array<float, 3> high{0.5f, 0.5f, 0.5f};

    // Grows the box to hold `radius` around `point`. It never shrinks.
    void include(const std::array<float, 3> &point, float radius);
};

// The box that a camera following something shows: `range` meters around
// `center` on the ground, and a little over and under it.
Frame around(const std::array<float, 3> &center, float range);

// Side of the square grid that has `cells` cells.
std::uint32_t grid_columns(std::uint32_t cells);

// Replaces `out`. An entity is drawn at its engine:position, or else in its
// cell of a grid, which it keeps while `columns` stays. With a model, its state
// shades the model; without one, it is a cube colored by its type. Allocates
// only if `out` lacks room.
void layout(const content::Content &content,
            std::span<const runtime::EntityView> entities,
            std::uint32_t columns, std::vector<Instance> &out);

// The most pieces of scenery drawn at once, and the most cells looked at to
// find them.
constexpr std::size_t max_scenery_pieces = 1u << 16;
constexpr std::uint64_t max_scenery_cells_seen = 1u << 22;

// The room to reserve at boot for what is drawn at once: `entities` things,
// and the scenery if the content has any.
std::uint32_t instance_capacity(const content::Content &content,
                                std::uint32_t entities);

// Appends the pieces of scenery within `reach` meters of `center` in x and z,
// or, without a center, from the start of each layer. A piece is its model, or
// a cube as wide as the piece, colored by its type. Stops at the limits above.
// Allocates only if `out` lacks room.
void append_scenery(const content::Content &content,
                    std::span<const runtime::Scenery> layers,
                    const std::optional<std::array<float, 3>> &center,
                    float reach, std::vector<Instance> &out);

// A fixed direction of view, from above and in front, far enough to see all of
// `frame`. `aspect` is width divided by height.
Matrix view_projection(const Frame &frame, float aspect);

} // namespace forgeexten::render
