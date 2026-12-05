#include "app/told.hpp"

#include "runtime/game.hpp"

#include <spdlog/spdlog.h>

#include <iterator>

namespace forgeexten::app {

void write_when(const content::Content &content, std::uint64_t tick,
                fmt::memory_buffer &out) {
    if (content.calendar) {
        runtime::write_date(*content.calendar, tick, out);
    } else {
        const runtime::WorldTime time = runtime::world_time(tick);
        fmt::format_to(std::back_inserter(out), "{:02}:{:02}", time.minutes,
                       time.seconds);
    }
}

void log_told(const content::Content &content, std::uint64_t tick,
              std::string_view line) {
    fmt::memory_buffer date;
    write_when(content, tick, date);
    spdlog::info("tick {} ({}): {}", tick, view(date), line);
}

} // namespace forgeexten::app
