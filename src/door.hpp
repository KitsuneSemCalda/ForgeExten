#pragma once

#include "entity.hpp"
#include "world.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <vector>

constexpr float fixed_step_seconds = 1.0f / 60.0f;

// Angles are in degrees.
struct Rotation {
    float angle = 0.0f;
};

struct Swing {
    float closed_angle = 0.0f;
    float open_angle = 90.0f;
    float speed = 180.0f; // degrees per second
    bool opening = false; // direction of the latest interaction
    bool moving = false;
};

// A locked door ignores interactions and stops where it is.
struct Lock {};

using DoorWorld = World<Rotation, Swing, Lock>;

enum class DoorEventKind { opened, closed };

struct DoorEvent {
    Entity entity;
    DoorEventKind kind;
};

// What spawn() copies into a new entity.
struct EntityDefinition {
    std::optional<Rotation> rotation;
    std::optional<Swing> swing;
    bool lock = false;
};

struct Game {
    explicit Game(std::uint32_t capacity) : world(capacity) {
        events.reserve(world.capacity());
    }

    DoorWorld world;
    std::vector<DoorEvent> events; // filled by the latest tick
};

enum class InteractError { dead_entity, not_a_door, locked };

Entity spawn(Game &game, const EntityDefinition &definition);

// Opens a closed or closing door and closes an open or opening one.
std::expected<void, InteractError> interact(DoorWorld &world, Entity entity);

// Advances every door by one fixed step and replaces the event list.
void tick(Game &game);
