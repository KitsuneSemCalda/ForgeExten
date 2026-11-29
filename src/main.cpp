#include "game.hpp"
#include "script.hpp"

#include <exception>
#include <iostream>
#include <optional>
#include <utility>
#include <vector>

namespace {

void print_state(Game &game, Entity entity) {
    const Content &content = game.content();
    std::cout << "    entity " << entity.index << ':';
    for (ComponentId id = 0; id < content.components.size(); ++id) {
        if (!game.world().has(entity, id)) {
            continue;
        }
        const ComponentType &type = content.components[id];
        std::cout << ' ' << type.name << " {";
        for (std::size_t i = 0; i < type.fields.size(); ++i) {
            std::cout << ' ' << type.fields[i].name << '='
                      << game.world().value(entity, id, i);
        }
        std::cout << " }";
    }
    std::cout << '\n';
}

void play(Game &game, const Scene &scene) {
    std::vector<Entity> entities;
    for (const SceneEntity &entry : scene.entities) {
        entities.push_back(game.spawn(entry.type));
    }
    for (std::uint32_t tick = 0; tick < scene.ticks; ++tick) {
        for (const SceneEvent &event : scene.events) {
            if (event.tick != tick) {
                continue;
            }
            std::optional<Entity> target;
            if (event.target) {
                target = entities[*event.target];
            }
            std::cout << "tick " << tick << ": send "
                      << game.content().events[event.event] << " to "
                      << (event.target ? scene.entities[*event.target].name
                                       : "all")
                      << '\n';
            game.send(event.event, target);
            for (const Entity entity : entities) {
                print_state(game, entity);
            }
        }
        game.tick();
        for (const EmittedEvent &event : game.emitted()) {
            std::cout << "tick " << tick << ": emitted "
                      << game.content().events[event.event] << '\n';
            print_state(game, event.entity);
        }
    }
}

} // namespace

int main(int argc, char **argv) {
    Content content;
    try {
        content = load_script_file(argc > 1 ? argv[1] : "scripts/door.lua");
    } catch (const std::exception &error) {
        std::cerr << "boot failed: " << error.what() << '\n';
        return 1;
    }
    if (content.scenes.empty()) {
        std::cerr << "boot failed: no scene is registered\n";
        return 1;
    }
    const Scene scene = content.scenes.front();
    Game game(std::move(content), 16);
    play(game, scene);
}
