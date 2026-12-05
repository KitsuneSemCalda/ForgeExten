#pragma once

// A message of the content as the log tells it.

#include "content/content.hpp"

#include <spdlog/fmt/fmt.h>

#include <cstdint>
#include <string_view>

namespace forgeexten::app {

inline std::string_view view(const fmt::memory_buffer &text) {
    return {text.data(), text.size()};
}

// When a tick was, by the calendar of the content or the time run.
void write_when(const content::Content &content, std::uint64_t tick,
                fmt::memory_buffer &out);

// "tick N (date): line". The date is the world's, or the time run so far.
void log_told(const content::Content &content, std::uint64_t tick,
              std::string_view line);

} // namespace forgeexten::app
