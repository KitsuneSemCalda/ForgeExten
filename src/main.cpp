#include "runtime/game.hpp"
#include "script/script.hpp"

#include <exception>
#include <iostream>
#include <optional>
#include <utility>
#include <vector>

using namespace forgeexten;

namespace {

void print_state(runtime::Game &game, ecs::Entity entity) {
    const content::Content &content = game.content();
    std::cout << "    entity " << entity.index << ':';
    for (ecs::ComponentId id = 0; id < content.components.size(); ++id) {
        if (!game.world().has(entity, id)) {
            continue;
        }
        const content::ComponentType &type = content.components[id];
        std::cout << ' ' << type.name << " {";
        for (std::size_t i = 0; i < type.fields.size(); ++i) {
            std::cout << ' ' << type.fields[i].name << '='
                      << game.world().value(entity, id, i);
        }
        std::cout << " }";
    }
    std::cout << '\n';
}

void play(runtime::Game &game, const content::Scene &scene) {
    std::vector<ecs::Entity> entities;
    for (const content::SceneEntity &entry : scene.entities) {
        entities.push_back(game.spawn(entry.type));
    }
    for (std::uint32_t tick = 0; tick < scene.ticks; ++tick) {
        for (const content::SceneEvent &event : scene.events) {
            if (event.tick != tick) {
                continue;
            }
            std::optional<ecs::Entity> target;
            if (event.target) {
                target = entities[*event.target];
            }
            std::cout << "tick " << tick << ": send "
                      << game.content().events[event.event] << " to "
                      << (event.target ? scene.entities[*event.target].name
                                       : "all")
                      << '\n';
            game.send(event.event, target);
            for (const ecs::Entity entity : entities) {
                print_state(game, entity);
            }
        }
        game.tick();
        for (const runtime::EmittedEvent &event : game.emitted()) {
            std::cout << "tick " << tick << ": emitted "
                      << game.content().events[event.event] << '\n';
            print_state(game, event.entity);
        }
    }
}

} // namespace

int main(int argc, char **argv) {
    content::Content content;
    try {
        content = script::load_packages(argc > 1 ? argv[1] : "packages");
    } catch (const std::exception &error) {
        std::cerr << "boot failed: " << error.what() << '\n';
        return 1;
    }
    if (content.scenes.empty()) {
        std::cerr << "boot failed: no scene is registered\n";
        return 1;
    }
    const content::Scene scene = content.scenes.front();
    runtime::Game game(std::move(content), 16);
    play(game, scene);
}
