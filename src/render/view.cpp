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

void Frame::include(const std::array<float, 3> &point, float radius) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
        low[axis] = std::min(low[axis], point[axis] - radius);
        high[axis] = std::max(high[axis], point[axis] + radius);
    }
}

std::uint32_t grid_columns(std::uint32_t cells) {
    std::uint32_t columns = 1;
    while (columns * columns < cells) {
        ++columns;
    }
    return columns;
}

void layout(const content::Content &content,
            std::span<const runtime::EntityView> entities,
            std::uint32_t columns, std::vector<Instance> &out) {
    out.clear();
    const float middle = static_cast<float>(columns - 1) / 2.0f;
    for (const runtime::EntityView &view : entities) {
        const content::EntityType &type = content.entities[view.type];
        std::array<float, 3> position{};
        if (view.position) {
            position = *view.position;
        } else {
            const std::uint32_t column = view.entity.index % columns;
            const std::uint32_t row = view.entity.index / columns;
            position = {(static_cast<float>(column) - middle) * spacing, 0.0f,
                        (static_cast<float>(row) - middle) * spacing};
        }
        float shade = 1.0f;
        if (type.machine) {
            const auto states = content.machines[*type.machine].states.size();
            shade = 0.35f + 0.65f * static_cast<float>(view.state + 1) /
                                static_cast<float>(states);
        }
        // a model has colors of its own, so only the state shades it
        const std::array<float, 3> color =
            type.look ? std::array<float, 3>{1.0f, 1.0f, 1.0f} : hue(view.type);
        out.push_back(
            {position,
             1.0f,
             {color[0] * shade, color[1] * shade, color[2] * shade, 1.0f},
             type.look ? *type.look + 1 : 0});
    }
}

std::uint32_t instance_capacity(const content::Content &content,
                                std::uint32_t entities) {
    return content.scenery.empty()
               ? entities
               : entities + static_cast<std::uint32_t>(max_scenery_pieces);
}

void append_scenery(const content::Content &content,
                    std::span<const runtime::Scenery> layers,
                    const std::optional<std::array<float, 3>> &center,
                    float reach, std::vector<Instance> &out) {
    std::uint64_t seen = 0;
    std::size_t drawn = 0;
    for (const runtime::Scenery &layer : layers) {
        const content::SceneryType &type = content.scenery[layer.type()];
        std::uint32_t left = 0, right = layer.columns() - 1;
        std::uint32_t near = 0, far = layer.rows() - 1;
        if (center) {
            // false when nothing of the layer is that close
            const auto narrow = [&](float from, std::uint32_t &first,
                                    std::uint32_t &last) {
                const float low =
                    std::floor((from - reach) / layer.cell_size());
                const float high =
                    std::floor((from + reach) / layer.cell_size());
                if (!(high >= 0.0f && low <= static_cast<float>(last))) {
                    return false;
                }
                first = static_cast<std::uint32_t>(std::max(low, 0.0f));
                last = static_cast<std::uint32_t>(
                    std::min(high, static_cast<float>(last)));
                return true;
            };
            if (!narrow((*center)[0] - layer.layer().x, left, right) ||
                !narrow((*center)[2] - layer.layer().z, near, far)) {
                continue;
            }
        }
        // types of scenery take their colors after those of the entities
        const std::array<float, 3> color =
            type.look
                ? std::array<float, 3>{1.0f, 1.0f, 1.0f}
                : hue(static_cast<std::uint32_t>(content.entities.size()) +
                      layer.type());
        for (std::uint32_t row = near; row <= far; ++row) {
            for (std::uint32_t column = left; column <= right; ++column) {
                if (seen++ == max_scenery_cells_seen ||
                    drawn == max_scenery_pieces) {
                    return;
                }
                const std::uint32_t cell = row * layer.columns() + column;
                if (!layer.has(cell)) {
                    continue;
                }
                const std::array<float, 2> at = layer.position(cell);
                out.push_back({{at[0], layer.layer().y, at[1]},
                               type.look ? 1.0f : 2.0f * type.radius,
                               {color[0], color[1], color[2], 1.0f},
                               type.look ? *type.look + 1 : 0});
                ++drawn;
            }
        }
    }
}

Frame around(const std::array<float, 3> &center, float range) {
    Frame frame;
    frame.low = {center[0] - range, center[1] - 1.0f, center[2] - range};
    frame.high = {center[0] + range, center[1] + 1.0f, center[2] + range};
    return frame;
}

Matrix view_projection(const Frame &frame, float aspect) {
    // the camera looks down at 45 degrees at the middle of the box
    const float focal = 1.0f / std::tan(0.4f); // about 46 degrees of view
    const float s = std::sqrt(0.5f);
    std::array<float, 3> center{};
    std::array<float, 3> half{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        center[axis] = (frame.low[axis] + frame.high[axis]) / 2.0f;
        half[axis] = (frame.high[axis] - frame.low[axis]) / 2.0f;
    }
    // far enough for every corner to fit across and from top to bottom
    const float across = half[0] * focal / aspect + s * (half[1] + half[2]);
    const float upright = s * (half[1] + half[2]) * (focal + 1.0f);
    const float distance = std::max(across, upright) * 1.05f + 1.0f;
    const float near_plane = 0.1f;
    const float far_plane = distance * 2.0f + half[0] + half[1] + half[2];
    const float a = far_plane / (far_plane - near_plane);
    const float b = -near_plane * a;
    const float x = focal / aspect;
    const float y = -focal; // Vulkan's y points down
    // view: x' = x, y' = s*y - s*z, depth = -s*y - s*z + distance
    Matrix result = {x,       0.0f,   0.0f,
                     0.0f, // x column
                     0.0f,    y * s,  -s * a,
                     -s, // y column
                     0.0f,    -y * s, -s * a,
                     -s, // z column
                     0.0f,    0.0f,   a * distance + b,
                     distance}; // w column
    // moves the center of the box to the origin first
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 3; ++column) {
            result[12 + row] -= result[column * 4 + row] * center[column];
        }
    }
    return result;
}

} // namespace forgeexten::render
