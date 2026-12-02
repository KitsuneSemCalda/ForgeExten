#pragma once

#include "content/content.hpp"

#include <cstdint>

namespace forgeexten::content {

// A number that is the same for the same content, so that a client and a
// server, or a saved game and the game that loads it, that came from different
// games refuse each other. It covers the names of components and their fields,
// entities, machines and their states, events, and the controls.
std::uint32_t fingerprint(const Content &content);

} // namespace forgeexten::content
