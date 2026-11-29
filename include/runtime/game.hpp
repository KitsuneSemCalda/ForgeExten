#pragma once

#include "content/content.hpp"
#include "ecs/world.hpp"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace forgeexten::runtime {

constexpr float fixed_step_seconds = 1.0f / 60.0f;

struct EmittedEvent {
    ecs::Entity entity;
    content::EventId event;
};

// A running game. Knows nothing about any particular kind of game.
//
// Entities act through their machines and tell the world by emitting events.
// The world answers through its rules, which reach entities on the next tick.
class Game {
  public:
    Game(content::Content content, std::uint32_t capacity);

    // Creates an entity from content().entities[type], in the initial state of
    // its machine.
    ecs::Entity spawn(std::size_t type);

    // An event from outside the game. The target, or every entity when there is
    // none, reacts at once; rules for the event act on the next tick.
    void send(content::EventId event,
              std::optional<ecs::Entity> target = std::nullopt);

    // Advances one fixed step: delivers what the rules have for the events of
    // the previous tick, runs the current states and then the systems.
    void tick();

    // The name of the entity's current state, if it has a machine.
    std::optional<std::string_view> state(ecs::Entity entity);

    ecs::World &world() { return world_; }
    const content::Content &content() const { return content_; }

    // What entities emitted during the last tick, including in reaction to
    // events sent before it. Each entity lists an event once.
    const std::vector<EmittedEvent> &emitted() const { return emitted_; }

  private:
    // Hidden components, numbered after those of the content: one holding the
    // state of each machine, then one tag per entity type.
    ecs::ComponentId state_component(std::size_t machine) const;
    ecs::ComponentId type_component(std::size_t type) const;

    void deliver(std::size_t machine, ecs::Entity entity,
                 content::EventId event);
    void enter(std::size_t machine, ecs::Entity entity, content::StateId state);
    // Calls deliver on every entity that has all of `required`.
    void broadcast(std::size_t machine, content::EventId event,
                   std::span<const ecs::ComponentId> required);
    void queue(content::EventId event);
    bool run(const content::Behavior &behavior, ecs::Entity entity);
    void reserve_buffers();

    content::Content content_;
    ecs::World world_;
    // per machine: its state component, then its `with`
    std::vector<std::vector<ecs::ComponentId>> required_;
    // events the rules will see this tick and the next, without repeats
    std::vector<content::EventId> current_, next_;
    std::vector<char> queued_; // per event: already in next_
    std::vector<EmittedEvent> emitted_, emitting_;
    std::vector<char> logged_; // per entity and event: already in emitting_
    std::size_t emit_kinds_ = 0;
};

} // namespace forgeexten::runtime
