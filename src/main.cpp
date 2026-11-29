#include "project/project.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"

#include <spdlog/spdlog.h>

#include <charconv>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace forgeexten;

namespace {

// "name", or "type#index" for an entity that no scene named.
fmt::memory_buffer label(const runtime::Game &game, ecs::Entity entity) {
    fmt::memory_buffer text;
    fmt::format_to(std::back_inserter(text), "{}", game.name(entity));
    if (!game.named(entity)) {
        fmt::format_to(std::back_inserter(text), "#{}", entity.index);
    }
    return text;
}

std::string_view view(const fmt::memory_buffer &text) {
    return {text.data(), text.size()};
}

// One line per component, short enough for spdlog not to allocate.
void log_state(runtime::Game &game, ecs::Entity entity, std::string_view name) {
    if (!spdlog::should_log(spdlog::level::debug)) {
        return;
    }
    const content::Content &content = game.content();
    if (const auto state = game.state(entity)) {
        spdlog::debug("  {} state={}", name, *state);
    }
    for (ecs::ComponentId id = 0; id < content.components.size(); ++id) {
        if (!game.world().has(entity, id)) {
            continue;
        }
        const content::ComponentType &type = content.components[id];
        fmt::memory_buffer line;
        fmt::format_to(std::back_inserter(line), "  {} {}", name, type.name);
        for (std::size_t i = 0; i < type.fields.size(); ++i) {
            const float value = game.world().value(entity, id, i);
            if (type.fields[i].type == content::FieldType::boolean) {
                fmt::format_to(std::back_inserter(line), " {}={}",
                               type.fields[i].name, value != 0.0f);
            } else {
                fmt::format_to(std::back_inserter(line), " {}={}",
                               type.fields[i].name, value);
            }
        }
        spdlog::debug("{}", std::string_view(line.data(), line.size()));
    }
}

void log_tick(runtime::Game &game, std::uint64_t tick) {
    const content::Content &content = game.content();
    for (const runtime::SentEvent &sent : game.sent()) {
        if (!sent.target) {
            spdlog::info("tick {}: {} -> all", tick,
                         content.events[sent.event]);
            continue;
        }
        const auto name = label(game, *sent.target);
        spdlog::info("tick {}: {} -> {}", tick, content.events[sent.event],
                     view(name));
        log_state(game, *sent.target, view(name));
    }
    for (const runtime::EmittedEvent &event : game.emitted()) {
        const auto name = label(game, event.entity);
        spdlog::info("tick {}: {} ({})", tick, content.events[event.event],
                     view(name));
        log_state(game, event.entity, view(name));
    }
    for (const ecs::Entity entity : game.spawned()) {
        const auto name = label(game, entity);
        spdlog::info("tick {}: spawned {}", tick, view(name));
        log_state(game, entity, view(name));
    }
    for (const ecs::Entity entity : game.destroyed()) {
        spdlog::info("tick {}: destroyed {}", tick, view(label(game, entity)));
    }
}

// Runs until interrupted, in real time. With `ticks`, runs that many at once.
void play(runtime::Game &game, std::optional<std::uint64_t> ticks) {
    auto due = std::chrono::steady_clock::now();
    while (!ticks || game.now() < *ticks) {
        if (!ticks) {
            std::this_thread::sleep_until(due);
            due = runtime::next_step(due, std::chrono::steady_clock::now());
        }
        const std::uint64_t tick = game.now();
        game.tick();
        log_tick(game, tick);
    }
}

int run(int argc, char **argv) {
    const char *directory = "packages";
    std::optional<std::uint64_t> ticks;
    for (int i = 0; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--debug") {
            spdlog::set_level(spdlog::level::debug);
        } else if (argument == "--ticks") {
            const std::string_view text = i + 1 < argc ? argv[++i] : "";
            std::uint64_t count = 0;
            const auto [end, error] =
                std::from_chars(text.data(), text.data() + text.size(), count);
            if (text.empty() || error != std::errc{} ||
                end != text.data() + text.size()) {
                spdlog::error("--ticks needs a number");
                return 1;
            }
            ticks = count;
        } else {
            directory = argv[i];
        }
    }

    content::Content content;
    try {
        content = script::load_packages(directory);
    } catch (const std::exception &error) {
        spdlog::error("boot failed: {}", error.what());
        return 1;
    }
    if (content.scenes.empty()) {
        spdlog::info("no scene is registered, nothing to run");
        return 0;
    }
    // so that an interrupted run loses no lines when piped
    spdlog::flush_on(spdlog::level::debug);
    runtime::Game game(std::move(content), 64);
    game.load(0);
    for (const ecs::Entity entity : game.spawned()) {
        log_state(game, entity, view(label(game, entity)));
    }
    play(game, ticks);
    return 0;
}

int new_game(const char *name) {
    try {
        const auto game = project::create_game(".", name);
        spdlog::info("created {}", game.lexically_normal().string());
    } catch (const std::exception &error) {
        spdlog::error("{}", error.what());
        return 1;
    }
    return 0;
}

int install_skills() {
    const char *home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') {
        spdlog::error("HOME is not set");
        return 1;
    }
    const auto directory = std::filesystem::path(home) / ".claude" / "skills";
    try {
        project::install_skills(directory);
    } catch (const std::exception &error) {
        spdlog::error("{}", error.what());
        return 1;
    }
    spdlog::info("skills installed in {}", directory.string());
    return 0;
}

void log_usage() {
    spdlog::info("usage: ForgeExten new <name>");
    spdlog::info(
        "       ForgeExten run [--debug] [--ticks N] [packages directory]");
    spdlog::info("       ForgeExten skills install");
}

} // namespace

int main(int argc, char **argv) {
    // creates the default logger at boot, so that nothing does it in the loop
    spdlog::set_pattern("[%^%l%$] %v");
    const std::string_view command = argc > 1 ? argv[1] : "";
    if (command == "new" && argc == 3) {
        return new_game(argv[2]);
    }
    if (command == "run") {
        return run(argc - 2, argv + 2);
    }
    if (command == "skills" && argc == 3 &&
        std::string_view(argv[2]) == "install") {
        return install_skills();
    }
    log_usage();
    return argc > 1 ? 1 : 0;
}
