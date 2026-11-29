#include "runtime/game.hpp"
#include "script/script.hpp"

#include <spdlog/spdlog.h>

#include <exception>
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

} // namespace

// usage: ForgeExten [--debug] [packages directory]
int main(int argc, char **argv) {
    // creates the default logger at boot, so that nothing does it in the loop
    spdlog::set_pattern("[%^%l%$] %v");
    const char *directory = "packages";
    for (int i = 1; i < argc; ++i) {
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
        spdlog::error("boot failed: no scene is registered");
        return 1;
    }
    const content::Scene scene = content.scenes.front();
    runtime::Game game(std::move(content), 16);
    play(game, scene);
}
