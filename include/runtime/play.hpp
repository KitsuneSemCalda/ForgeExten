#pragma once

#include "content/content.hpp"
#include "runtime/game.hpp"

#include <cstdint>
#include <functional>
#include <istream>
#include <optional>
#include <string_view>

namespace forgeexten::runtime {

// Gives content().entities the values the role starts with. Before the Game.
void take_role(content::Content &content, std::size_t role);

using LineSink = std::function<void(std::string_view)>;

// Runs the game for whoever plays `role`: tells its news, and stops to ask its
// choices, reading from `in` the number of an option, or q to leave. A world
// that asks nothing for a year (an hour of running without a calendar) stops
// too. Returns when the player leaves, the input ends or `ticks` have run.
void play_role(Game &game, const content::Role &role, std::istream &in,
               const LineSink &out,
               std::optional<std::uint64_t> ticks = std::nullopt);

} // namespace forgeexten::runtime
