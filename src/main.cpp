#include "project/project.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"

#include <spdlog/spdlog.h>

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

using namespace forgeexten;

namespace {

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

void play(runtime::Game &game, const content::Scene &scene) {
    std::vector<ecs::Entity> entities;
    for (const content::SceneEntity &entry : scene.entities) {
        entities.push_back(game.spawn(entry.type));
    }
    const auto log_all = [&] {
        for (std::size_t i = 0; i < entities.size(); ++i) {
            log_state(game, entities[i], scene.entities[i].name);
        }
    };
    for (std::uint32_t tick = 0; tick < scene.ticks; ++tick) {
        for (const content::SceneEvent &event : scene.events) {
            if (event.tick != tick) {
                continue;
            }
            std::optional<ecs::Entity> target;
            std::string_view target_name = "all";
            if (event.target) {
                target = entities[*event.target];
                target_name = scene.entities[*event.target].name;
            }
            spdlog::info("tick {}: {} -> {}", tick,
                         game.content().events[event.event], target_name);
            game.send(event.event, target);
            log_all();
        }
        game.tick();
        for (const runtime::EmittedEvent &event : game.emitted()) {
            for (std::size_t i = 0; i < entities.size(); ++i) {
                if (entities[i] == event.entity) {
                    spdlog::info("tick {}: {} ({})", tick,
                                 game.content().events[event.event],
                                 scene.entities[i].name);
                    log_state(game, entities[i], scene.entities[i].name);
                }
            }
        }
    }
}

int run(int argc, char **argv) {
    const char *directory = "packages";
    for (int i = 0; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--debug") {
            spdlog::set_level(spdlog::level::debug);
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
    const content::Scene scene = content.scenes.front();
    runtime::Game game(std::move(content), 16);
    play(game, scene);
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
    spdlog::info("       ForgeExten run [--debug] [packages directory]");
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
