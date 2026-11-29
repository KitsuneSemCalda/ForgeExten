#include "door.hpp"

#include <cmath>

Entity spawn(Game &game, const EntityDefinition &definition) {
    const Entity entity = game.world.create();
    // the world may have grown; each door emits at most one event per tick
    game.events.reserve(game.world.capacity());
    if (definition.rotation) {
        VERIFY(game.world.add(entity, *definition.rotation));
    }
    if (definition.swing) {
        VERIFY(game.world.add(entity, *definition.swing));
    }
    if (definition.lock) {
        VERIFY(game.world.add(entity, Lock{}));
    }
    return entity;
}

std::expected<void, InteractError> interact(DoorWorld &world, Entity entity) {
    if (!world.alive(entity)) {
        return std::unexpected(InteractError::dead_entity);
    }
    Swing *swing = world.find<Swing>(entity);
    if (swing == nullptr || world.find<Rotation>(entity) == nullptr) {
        return std::unexpected(InteractError::not_a_door);
    }
    if (world.find<Lock>(entity) != nullptr) {
        return std::unexpected(InteractError::locked);
    }
    swing->opening = !swing->opening;
    swing->moving = true;
    return {};
}

void tick(Game &game) {
    game.events.clear();
    game.world.each<Swing, Rotation>([&game](Entity entity, Swing &swing,
                                             Rotation &rotation) {
        if (!swing.moving || game.world.find<Lock>(entity) != nullptr) {
            return;
        }
        const float target =
            swing.opening ? swing.open_angle : swing.closed_angle;
        const float remaining = target - rotation.angle;
        const float step = swing.speed * fixed_step_seconds;
        if (std::abs(remaining) > step) {
            rotation.angle += std::copysign(step, remaining);
            return;
        }
        rotation.angle = target;
        swing.moving = false;
        game.events.push_back({entity, swing.opening ? DoorEventKind::opened
                                                     : DoorEventKind::closed});
    });
}
