#pragma once

#include "content.hpp"
#include "world.hpp"

#include <cstdint>
#include <optional>
#include <vector>

constexpr float fixed_step_seconds = 1.0f / 60.0f;

struct EmittedEvent {
    Entity entity;
    EventId event;
};

// A running game. Knows nothing about any particular kind of game.
class Game {
  public:
    Game(Content content, std::uint32_t capacity);

    // Creates an entity from content().entities[type].
    Entity spawn(std::size_t type);

    // Runs the systems registered for the event on the target, if it matches,
    // or on every matching entity when there is no target.
    void send(EventId event, std::optional<Entity> target = std::nullopt);

    // Runs the systems without an event, advancing one fixed step, and replaces
    // the list of emitted events.
    void tick();

    World &world() { return world_; }
    const Content &content() const { return content_; }
    const std::vector<EmittedEvent> &emitted() const { return emitted_; }

  private:
    struct Change {
        Entity entity;
        ComponentId component;
        bool add;
    };

    void run(const System &system, std::optional<Entity> target);
    void apply_changes();
    void reserve_buffers();

    Content content_;
    World world_;
    std::vector<std::vector<float>> defaults_; // per component
    std::vector<EmittedEvent> emitted_;
    std::vector<Change> changes_;
};
