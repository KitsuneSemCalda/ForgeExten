#pragma once

// What the commands of both programs share: their arguments, Ctrl+C, and the
// game kept between runs.

#include "content/content.hpp"
#include "runtime/game.hpp"

#include <csignal>
#include <cstdint>
#include <string>
#include <string_view>

namespace forgeexten::app {

constexpr std::uint16_t default_port = 7777;

// The lines of the log: the level and the message. It makes the default logger,
// so that nothing does it in the loop.
void start_log();

// Where a game is kept between runs (ADR 0036).
struct Keep {
    std::string load; // a saved game to start from
    std::string save; // where to write the game, now and then and at the end
    std::uint64_t every = 60 * 60; // ticks between two saves
};

// Set by on_interrupt, so that a run ends with a last save instead of being
// cut.
extern volatile std::sig_atomic_t interrupted;
void on_interrupt(int);

// Whether `argument` was one of the options about keeping a game, and took its
// value from `argv`. False when its value is wrong.
bool keep_option(std::string_view argument, int &i, int argc, char **argv,
                 Keep &keep, bool &consumed, std::uint32_t ticks_per_second);

void save_now(runtime::Game &game, const Keep &keep);

// Puts a saved game in a new one. False, with the error told, if it cannot.
bool load_saved(runtime::Game &game, const std::string &path);

// The entities to reserve at boot for a game of this content.
std::uint32_t capacity_for(const content::Content &content);

// False when `text` is not a whole number.
bool read_count(std::string_view text, std::uint64_t &count);

// A port from 1 to 65535.
bool read_port(std::string_view text, std::uint16_t &port);

} // namespace forgeexten::app
