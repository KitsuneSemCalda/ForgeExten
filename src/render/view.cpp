#include "render/view.hpp"

#include <algorithm>
#include <cmath>

namespace forgeexten::render {

namespace {

constexpr float spacing = 1.5f;

// A color per type, with neighboring types far apart in hue.
std::array<float, 3> hue(std::uint32_t type) {
    const float h = std::fmod(static_cast<float>(type) * 0.618034f, 1.0f);
    std::array<float, 3> color{};
    for (int channel = 0; channel < 3; ++channel) {
        const float k =
            std::fmod(h * 6.0f + static_cast<float>(5 - 2 * channel), 6.0f);
        const float ramp = std::clamp(std::min(k, 4.0f - k), 0.0f, 1.0f);
        color[static_cast<std::size_t>(channel)] = 1.0f - 0.7f * ramp;
    }
    return color;
}

} // namespace

std::uint32_t grid_columns(std::uint32_t cells) {
    std::uint32_t columns = 1;
    while (columns * columns < cells) {
        ++columns;
    }
    return columns;
}

void layout(const content::Content &content,
            std::span<const runtime::EntityView> entities,
            std::uint32_t columns, std::vector<Cube> &out) {
    out.clear();
    const float middle = static_cast<float>(columns - 1) / 2.0f;
    for (const runtime::EntityView &view : entities) {
        const std::uint32_t column = view.entity.index % columns;
        const std::uint32_t row = view.entity.index / columns;
        float shade = 1.0f;
        if (const auto machine = content.entities[view.type].machine) {
            const auto states = content.machines[*machine].states.size();
            shade = 0.35f + 0.65f * static_cast<float>(view.state + 1) /
                                static_cast<float>(states);
        }
        const std::array<float, 3> color = hue(view.type);
        out.push_back(
            {{(static_cast<float>(column) - middle) * spacing, 0.0f,
              (static_cast<float>(row) - middle) * spacing},
             1.0f,
             {color[0] * shade, color[1] * shade, color[2] * shade, 1.0f}});
    }
}

Matrix view_projection(std::uint32_t columns, float aspect) {
    const float extent = static_cast<float>(columns) * spacing;
    // the camera looks down at 45 degrees at the middle of the grid
    const float focal = 1.0f / std::tan(0.4f); // about 46 degrees of view
    const float s = std::sqrt(0.5f);
    // far enough for the corners of the grid to fit across and from top to
    // bottom, with a small margin
    const float half = extent / 2.0f;
    const float distance =
        half * std::max(focal / aspect + s, s * (focal + 1.0f)) * 1.05f + 1.0f;
    const float near_plane = 0.1f;
    const float far_plane = distance * 2.0f + extent;
    const float a = far_plane / (far_plane - near_plane);
    const float b = -near_plane * a;
    const float x = focal / aspect;
    const float y = -focal; // Vulkan's y points down
    // view: x' = x, y' = s*y - s*z, depth = -s*y - s*z + distance
    return {x,       0.0f,   0.0f,
            0.0f, // x column
            0.0f,    y * s,  -s * a,
            -s, // y column
            0.0f,    -y * s, -s * a,
            -s, // z column
            0.0f,    0.0f,   a * distance + b,
            distance}; // w column
}

} // namespace forgeexten::render
