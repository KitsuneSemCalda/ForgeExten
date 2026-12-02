#pragma once

// What game.cpp and save.cpp both know: the flags an event and an emission
// carry, and the size of a generation. Private to the runtime.

#include <cstdint>

namespace forgeexten::runtime {

// where an event is in a tick
constexpr std::uint8_t is_pending = 1;  // in pending_, not answered yet
constexpr std::uint8_t is_answered = 2; // the rules have had it
constexpr std::uint8_t is_deferred = 4; // in deferred_

// A generation as engine:self holds it: exact in a float.
constexpr std::uint32_t generation_mask = 0xffffff;

// where an entity's emission of an event is, in reached_
constexpr char reached_now = 1;  // in instanced_
constexpr char reached_next = 2; // in instanced_next_

} // namespace forgeexten::runtime
