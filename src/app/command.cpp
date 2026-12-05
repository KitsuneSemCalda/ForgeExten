#include "app/command.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>
#include <vector>

namespace forgeexten::app {

volatile std::sig_atomic_t interrupted = 0;
void on_interrupt(int) { interrupted = 1; }

void start_log() { spdlog::set_pattern("[%^%l%$] %v"); }

namespace {

// The bytes of a file, or nothing if it cannot be read.
std::optional<std::vector<std::uint8_t>> read_all(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file),
                                     std::istreambuf_iterator<char>());
}

// Writes next to the file and then renames it, so that a run cut in the middle
// leaves the last good save and not half of a new one.
bool write_atomic(const std::string &path,
                  const std::vector<std::uint8_t> &bytes) {
    const std::string temporary = path + ".part";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char *>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        if (!file) {
            return false;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    return !error;
}

} // namespace

bool keep_option(std::string_view argument, int &i, int argc, char **argv,
                 Keep &keep, bool &consumed, std::uint32_t ticks_per_second) {
    consumed = true;
    const auto value = [&]() -> std::string_view {
        return i + 1 < argc ? argv[++i] : "";
    };
    if (argument == "--save" || argument == "--load") {
        const std::string_view path = value();
        if (path.empty()) {
            spdlog::error("{} needs a file", argument);
            return false;
        }
        (argument == "--save" ? keep.save : keep.load) = std::string(path);
        return true;
    }
    if (argument == "--save-every") {
        std::uint64_t seconds = 0;
        const std::string_view text = value();
        const auto [end, error] =
            std::from_chars(text.data(), text.data() + text.size(), seconds);
        if (text.empty() || error != std::errc{} ||
            end != text.data() + text.size() || seconds < 1) {
            spdlog::error("--save-every needs a number of seconds");
            return false;
        }
        keep.every = seconds * ticks_per_second;
        return true;
    }
    consumed = false;
    return true;
}

void save_now(runtime::Game &game, const Keep &keep) {
    if (keep.save.empty()) {
        return;
    }
    if (write_atomic(keep.save, game.save())) {
        spdlog::info("game saved at tick {}", game.now());
    } else {
        spdlog::error("cannot write {}", keep.save);
    }
}

bool load_saved(runtime::Game &game, const std::string &path) {
    const auto bytes = read_all(path);
    if (!bytes) {
        spdlog::error("cannot read {}", path);
        return false;
    }
    if (const auto restored = game.restore(*bytes); !restored) {
        spdlog::error("{}: {}", path, restored.error());
        return false;
    }
    spdlog::info("game loaded at tick {}", game.now());
    return true;
}

// Room for the scene that starts the world and as much again for what comes,
// so that a game of any size grows its storage only if it keeps growing.
std::uint32_t capacity_for(const content::Content &content) {
    const std::size_t starting = content.scenes.front().entities.size();
    return std::max<std::uint32_t>(64,
                                   2 * static_cast<std::uint32_t>(starting));
}

bool read_count(std::string_view text, std::uint64_t &count) {
    const auto [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), count);
    return !text.empty() && error == std::errc{} &&
           end == text.data() + text.size();
}

bool read_port(std::string_view text, std::uint16_t &port) {
    std::uint64_t number = 0;
    if (!read_count(text, number) || number < 1 || number > 65535) {
        return false;
    }
    port = static_cast<std::uint16_t>(number);
    return true;
}

} // namespace forgeexten::app
