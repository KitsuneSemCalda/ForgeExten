#include "door.hpp"
#include "registry.hpp"

#include <exception>
#include <iostream>
#include <string>

namespace {

// Ticks at most `count` times, stopping after the first tick with an event.
void run(Game &game, Entity door, int count) {
    for (int i = 1; i <= count; ++i) {
        tick(game);
        for (const DoorEvent &event : game.events) {
            std::cout << "  event: "
                      << (event.kind == DoorEventKind::opened ? "opened"
                                                              : "closed")
                      << '\n';
        }
        if (!game.events.empty()) {
            break;
        }
    }
    std::cout << "  angle: " << game.world.find<Rotation>(door)->angle << '\n';
}

void try_interact(Game &game, Entity door) {
    const auto result = interact(game.world, door);
    std::cout << (result ? "interact\n" : "interact: refused\n");
}

} // namespace

int main(int argc, char **argv) {
    EntityRegistry registry;
    try {
        registry = load_script_file(argc > 1 ? argv[1] : "scripts/door.lua");
    } catch (const std::exception &error) {
        std::cerr << "boot failed: " << error.what() << '\n';
        return 1;
    }
    const auto found = registry.find("base:door");
    if (found == registry.end()) {
        std::cerr << "boot failed: base:door is not registered\n";
        return 1;
    }

    Game game(16);
    const Entity door = spawn(game, found->second);

    try_interact(game, door);
    run(game, door, 120);

    try_interact(game, door);
    run(game, door, 10);
    std::cout << "lock\n";
    VERIFY(game.world.add(door, Lock{}));
    run(game, door, 60);
    try_interact(game, door);

    std::cout << "unlock\n";
    VERIFY(game.world.remove<Lock>(door));
    run(game, door, 120);

    VERIFY(game.world.destroy(door));
    std::cout << "destroy\n";
    try_interact(game, door);
}
