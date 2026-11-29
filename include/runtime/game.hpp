#pragma once

#include "content/content.hpp"
#include "ecs/world.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace forgeexten::runtime {

constexpr float fixed_step_seconds = 1.0f / 60.0f;

struct EmittedEvent {
    ecs::Entity entity;
    content::EventId event;
};

// A running game. Knows nothing about any particular kind of game.
class Game {
  public:
    Game(content::Content content, std::uint32_t capacity);

    // Creates an entity from content().entities[type].
    ecs::Entity spawn(std::size_t type);

    // Runs the systems registered for the event on the target, if it matches,
    // or on every matching entity when there is no target.
    void send(content::EventId event,
              std::optional<ecs::Entity> target = std::nullopt);

    // Runs the systems without an event, advancing one fixed step, and replaces
    // the list of emitted events.
    void tick();

    ecs::World &world() { return world_; }
    const content::Content &content() const { return content_; }
    const std::vector<EmittedEvent> &emitted() const { return emitted_; }

  private:
    struct Change {
        ecs::Entity entity;
        ecs::ComponentId component;
        bool add;
    };

    void run(const content::System &system, std::optional<ecs::Entity> target);
    void apply_changes();
    void reserve_buffers();

    content::Content content_;
    ecs::World world_;
    std::vector<std::vector<float>> defaults_; // per component
    std::vector<EmittedEvent> emitted_;
    std::vector<Change> changes_;
};

} // namespace forgeexten::runtime
