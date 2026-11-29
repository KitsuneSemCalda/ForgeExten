#pragma once

#include "ecs/world.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace forgeexten::content {

// What scripts register, resident in C++ memory. Holds no Lua values.

using EventId = std::uint32_t;

enum class FieldType { number, boolean };

struct Field {
    std::string name;
    FieldType type;
    float initial;
};

struct ComponentType {
    std::string name;
    std::vector<Field> fields; // sorted by name
};

struct FieldRef {
    ecs::ComponentId component;
    std::uint32_t field;
};

// Behaviors are the C++ callbacks a system can call.

// Per tick: while `moving`, takes `value` toward `open` or `closed` according
// to `opening`, then clears `moving` and emits the matching event.
struct SwingBehavior {
    FieldRef value, closed, open, speed, opening, moving;
    std::optional<EventId> opened_event, closed_event;
};

// Flips `field` and, if given, sets `activate` to true.
struct ToggleBehavior {
    FieldRef field;
    std::optional<FieldRef> activate;
};

// Applied after all systems of the tick or event have run.
struct AddBehavior {
    ecs::ComponentId component;
};
struct RemoveBehavior {
    ecs::ComponentId component;
};

using Behavior =
    std::variant<SwingBehavior, ToggleBehavior, AddBehavior, RemoveBehavior>;

struct System {
    std::string name;
    std::optional<EventId> on; // without it the system runs every tick
    std::vector<ecs::ComponentId> with, without;
    Behavior behavior;
};

struct ComponentValues {
    ecs::ComponentId component;
    std::vector<float> values;
};

struct EntityType {
    std::string name;
    std::vector<ComponentValues> components;
};

struct SceneEntity {
    std::string name; // unique in the scene
    std::size_t type; // index into Content::entities
};

struct SceneEvent {
    std::uint32_t tick;
    EventId event;
    std::optional<std::uint32_t> target; // index into Scene::entities
};

struct Scene {
    std::string name;
    std::uint32_t ticks;
    std::vector<SceneEntity> entities;
    std::vector<SceneEvent> events;
};

struct Content {
    std::vector<ComponentType> components; // indexed by ecs::ComponentId
    std::vector<std::string> events;       // indexed by EventId
    std::vector<EntityType> entities;
    std::vector<System> systems; // in registration order, which is run order
    std::vector<Scene> scenes;
};

// Position of the item called `name`, if any.
template <class T>
std::optional<std::uint32_t> find_named(const std::vector<T> &items,
                                        std::string_view name) {
    for (std::uint32_t i = 0; i < items.size(); ++i) {
        if (items[i].name == name) {
            return i;
        }
    }
    return std::nullopt;
}

} // namespace forgeexten::content
