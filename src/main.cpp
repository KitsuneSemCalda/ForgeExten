// ForgeExten: every command, with the window and the player of a server. The
// server alone is src/server/main.cpp.

#include "app/command.hpp"
#include "app/told.hpp"
#include "client/display.hpp"
#ifdef FORGEEXTEN_NET
#include "client/join.hpp"
#include "server/serve.hpp"
#endif
#include "project/project.hpp"
#include "render/font.hpp"
#include "runtime/game.hpp"
#include "runtime/play.hpp"
#include "script/script.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace forgeexten;
using app::capacity_for;
using app::interrupted;
using app::Keep;
using app::keep_option;
using app::load_saved;
using app::log_told;
using app::on_interrupt;
using app::read_count;
using app::save_now;
using app::view;
using client::Display;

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
            if (type.fields[i].type == content::FieldType::text) {
                fmt::format_to(std::back_inserter(line), " {}={}",
                               type.fields[i].name,
                               content.texts[static_cast<std::size_t>(value)]);
            } else if (type.fields[i].type == content::FieldType::boolean) {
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

// What goes on in every tick, whether or not something happened in it.
void log_doing(runtime::Game &game, std::uint64_t tick,
               std::vector<runtime::Doing> &doing) {
    if (game.content().activities.empty()) {
        return;
    }
    doing.reserve(game.world().capacity()); // grows only with the world
    game.doing(doing);
    for (const runtime::Doing &one : doing) {
        fmt::memory_buffer line;
        game.describe(one, line);
        if (line.size() > 0) {
            log_told(game.content(), tick, view(line));
        }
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
    // a game with messages tells its story with them; the rest is for --debug
    const auto level =
        content.messages.empty() ? spdlog::level::info : spdlog::level::debug;
    for (const runtime::EmittedEvent &event : game.emitted()) {
        const auto name = label(game, event.entity);
        fmt::memory_buffer line;
        if (!game.describe(event, line)) {
            spdlog::log(level, "tick {}: {} ({})", tick,
                        content.events[event.event], view(name));
        } else if (line.size() > 0) {
            log_told(content, tick, view(line));
            spdlog::debug("  {} ({})", content.events[event.event], view(name));
        }
        log_state(game, event.entity, view(name));
    }
    for (const ecs::Entity entity : game.spawned()) {
        const auto name = label(game, entity);
        spdlog::log(level, "tick {}: spawned {}", tick, view(name));
        log_state(game, entity, view(name));
    }
    for (const ecs::Entity entity : game.destroyed()) {
        spdlog::log(level, "tick {}: destroyed {}", tick,
                    view(label(game, entity)));
    }
}

// Runs until interrupted, in real time. With `ticks`, runs that many: at once,
// unless a window shows them.
void play(runtime::Game &game, std::optional<std::uint64_t> ticks,
          Display *display, const Keep &keep) {
    std::signal(SIGINT, on_interrupt);
    auto due = std::chrono::steady_clock::now();
    std::vector<runtime::Doing> doing;
    doing.reserve(game.world().capacity());
    while ((!ticks || game.now() < *ticks) && interrupted == 0) {
        if (!ticks || display != nullptr) {
            std::this_thread::sleep_until(due);
            due = runtime::next_step(due, std::chrono::steady_clock::now());
        }
        const std::uint64_t tick = game.now();
        game.tick();
        log_tick(game, tick);
        log_doing(game, tick, doing);
        if (game.now() % keep.every == 0) {
            save_now(game, keep);
        }
        if (display != nullptr && !display->show(game)) {
            break;
        }
    }
    save_now(game, keep);
}

// The role called `wanted`, or the one the player picks when there is a choice.
std::optional<std::size_t> pick_role(const content::Content &content,
                                     std::string_view wanted) {
    if (!wanted.empty()) {
        const auto found = content::find_named(content.roles, wanted);
        if (!found) {
            spdlog::error("no role '{}'", wanted);
            return std::nullopt;
        }
        return *found;
    }
    if (content.roles.size() == 1) {
        return 0;
    }
    spdlog::info("Quem você será?");
    for (std::size_t i = 0; i < content.roles.size(); ++i) {
        spdlog::info("  {}) {}", i + 1, content.roles[i].title);
    }
    std::string answer;
    while (std::getline(std::cin, answer) && answer != "q") {
        std::uint64_t number = 0;
        if (read_count(answer, number) && number >= 1 &&
            number <= content.roles.size()) {
            return number - 1;
        }
        spdlog::info("Digite de 1 a {} ou q) sair.", content.roles.size());
    }
    return std::nullopt;
}

int play_game(int argc, char **argv) {
    const char *directory = "packages";
    std::string_view wanted;
    std::optional<std::uint64_t> ticks;
    for (int i = 0; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--role") {
            wanted = i + 1 < argc ? argv[++i] : "";
            if (wanted.empty()) {
                spdlog::error("--role needs a name");
                return 1;
            }
        } else if (argument == "--ticks") {
            std::uint64_t count = 0;
            if (!read_count(i + 1 < argc ? argv[++i] : "", count)) {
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
    if (content.scenes.empty() || content.roles.empty()) {
        spdlog::error("nothing to play: a game needs a scene and a role");
        return 1;
    }
    // the story, without the marks of a log
    spdlog::set_pattern("%v");
    spdlog::flush_on(spdlog::level::info);
    const auto role = pick_role(content, wanted);
    if (!role) {
        return wanted.empty() ? 0 : 1;
    }
    runtime::take_role(content, *role);
    const std::uint32_t capacity = capacity_for(content);
    runtime::Game game(std::move(content), capacity);
    game.load(0);
    runtime::play_role(
        game, game.content().roles[*role], std::cin,
        [](std::string_view line) { spdlog::info("{}", line); }, ticks);
    return 0;
}

int run(int argc, char **argv) {
    const char *directory = "packages";
    std::optional<std::uint64_t> ticks;
    bool window = false;
    Keep keep;
    for (int i = 0; i < argc; ++i) {
        const std::string_view argument = argv[i];
        bool consumed = false;
        if (!keep_option(argument, i, argc, argv, keep, consumed,
                         runtime::ticks_per_second)) {
            return 1;
        }
        if (consumed) {
            continue;
        }
        if (argument == "--debug") {
            spdlog::set_level(spdlog::level::debug);
        } else if (argument == "--window") {
            window = true;
        } else if (argument == "--ticks") {
            std::uint64_t count = 0;
            if (!read_count(i + 1 < argc ? argv[++i] : "", count)) {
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
    const std::uint32_t capacity = capacity_for(content);
    runtime::Game game(std::move(content), capacity);
    if (!keep.load.empty()) {
        // the scenes that were loaded are in the saved game
        if (!load_saved(game, keep.load)) {
            return 1;
        }
    } else {
        game.load(0);
        for (const ecs::Entity entity : game.spawned()) {
            log_state(game, entity, view(label(game, entity)));
        }
    }
    // a game with keys has someone to press them: one entity of the type that
    // the controls name, unless the scene made it (or a saved game has it)
    if (game.content().controls && !game.controlled()) {
        const ecs::Entity player = game.spawn(game.content().controls->entity);
        spdlog::info("you control {}", game.name(player));
        if (window) {
            std::string keys;
            for (const auto &[key, events] : game.content().controls->keys) {
                keys += keys.empty() ? "" : ", ";
                keys += content::key_names[static_cast<std::size_t>(key)];
            }
            spdlog::info("keys: {} (in the window)", keys);
        }
    }
    std::optional<Display> display;
    if (window) {
        try {
            std::vector<render::Model> models;
            for (const content::Model &model : game.content().models) {
                models.push_back(render::load_model(model.path));
            }
            display.emplace(game.content(), game.world().capacity(), models,
                            spdlog::should_log(spdlog::level::debug));
        } catch (const std::exception &error) {
            spdlog::error("no window: {}", error.what());
            return 1;
        }
    }
    play(game, ticks, display ? &*display : nullptr, keep);
    return display && display->failed() ? 1 : 0;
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
    spdlog::info("       ForgeExten run [--debug] [--window] [--ticks N] "
                 "[--load file] [--save file] [--save-every seconds] "
                 "[packages directory]");
    spdlog::info("       ForgeExten play [--role name] [--ticks N] "
                 "[packages directory]");
    spdlog::info("       ForgeExten skills install");
    spdlog::info("       ForgeExten licenses");
#ifdef FORGEEXTEN_NET
    spdlog::info("       ForgeExten serve {}", server::serve_arguments);
    spdlog::info("       ForgeExten join <host[:port]> [--window] [--ticks N] "
                 "[packages directory]");
#endif
}

} // namespace

int main(int argc, char **argv) {
    app::start_log();
    const std::string_view command = argc > 1 ? argv[1] : "";
    if (command == "new" && argc == 3) {
        return new_game(argv[2]);
    }
    if (command == "play") {
        return play_game(argc - 2, argv + 2);
    }
    if (command == "run") {
        return run(argc - 2, argv + 2);
    }
#ifdef FORGEEXTEN_NET
    if (command == "serve") {
        return server::serve(argc - 2, argv + 2);
    }
    if (command == "join") {
        return client::join(argc - 2, argv + 2);
    }
#endif
    if (command == "licenses" && argc == 2) {
        // the font of the HUD asks that its license goes with the executable
        std::cout << "Liberation Sans Regular 2.1.5, embedded unmodified.\n\n"
                  << render::font_license();
        return 0;
    }
    if (command == "skills" && argc == 3 &&
        std::string_view(argv[2]) == "install") {
        return install_skills();
    }
    log_usage();
    return argc > 1 ? 1 : 0;
}
