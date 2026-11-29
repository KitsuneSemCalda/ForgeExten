#pragma once

#include <cstdint>

namespace forgeexten::ecs {

// The generation tells a live entity apart from an older one that used the
// same index. A default-constructed Entity is never alive.
struct Entity {
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    bool operator==(const Entity &) const = default;
};

} // namespace forgeexten::ecs
