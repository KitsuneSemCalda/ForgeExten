#include "runtime/game.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace forgeexten::runtime {

namespace {

std::vector<std::size_t> field_counts(const content::Content &content) {
    std::vector<std::size_t> counts;
    for (const content::ComponentType &type : content.components) {
        counts.push_back(type.fields.size());
    }
    counts.insert(counts.end(), content.machines.size(), 1); // states
    counts.insert(counts.end(), content.entities.size(), 0); // type tags
    return counts;
}

float &at(ecs::World &world, ecs::Entity entity, content::FieldRef ref) {
    return world.value(entity, ref.component, ref.field);
}

// True once `value` has reached `to`.
bool apply(ecs::World &world, ecs::Entity entity,
           const content::MoveBehavior &move) {
    const float target = at(world, entity, move.to);
    float &value = at(world, entity, move.value);
    const float remaining = target - value;
    const float step =
        std::max(at(world, entity, move.speed), 0.0f) * fixed_step_seconds;
    if (std::abs(remaining) > step) {
        value += std::copysign(step, remaining);
        return false;
    }
    value = target;
    return true;
}

} // namespace

Game::Game(content::Content content, std::uint32_t capacity)
    : content_(std::move(content)), world_(field_counts(content_), capacity),
      queued_(content_.events.size()) {
    std::vector<char> emits(content_.events.size());
    for (std::size_t m = 0; m < content_.machines.size(); ++m) {
        const content::Machine &machine = content_.machines[m];
        std::vector<ecs::ComponentId> &required = required_.emplace_back();
        required.push_back(state_component(m));
        required.insert(required.end(), machine.with.begin(),
                        machine.with.end());
        for (const content::State &state : machine.states) {
            if (state.emit) {
                emits[*state.emit] = 1;
            }
        }
    }
    emit_kinds_ = static_cast<std::size_t>(std::ranges::count(emits, 1));
    current_.reserve(content_.events.size());
    next_.reserve(content_.events.size());
    reserve_buffers();
}

// An entity lists each event it emits once.
void Game::reserve_buffers() {
    emitted_.reserve(emit_kinds_ * world_.capacity());
    emitting_.reserve(emit_kinds_ * world_.capacity());
    logged_.resize(content_.events.size() * world_.capacity());
}

ecs::ComponentId Game::state_component(std::size_t machine) const {
    return static_cast<ecs::ComponentId>(content_.components.size() + machine);
}

ecs::ComponentId Game::type_component(std::size_t type) const {
    return state_component(content_.machines.size() + type);
}

ecs::Entity Game::spawn(std::size_t type) {
    VERIFY(type < content_.entities.size());
    const content::EntityType &entity_type = content_.entities[type];
    const ecs::Entity entity = world_.create();
    reserve_buffers(); // the world may have grown
    for (const content::ComponentValues &entry : entity_type.components) {
        VERIFY(world_.add(entity, entry.component, entry.values));
    }
    VERIFY(world_.add(entity, type_component(type), {}));
    if (entity_type.machine) {
        const float initial =
            static_cast<float>(content_.machines[*entity_type.machine].initial);
        VERIFY(world_.add(entity, state_component(*entity_type.machine),
                          {&initial, 1}));
    }
    return entity;
}

std::optional<std::string_view> Game::state(ecs::Entity entity) {
    for (std::size_t m = 0; m < content_.machines.size(); ++m) {
        if (world_.has(entity, state_component(m))) {
            const auto id = static_cast<content::StateId>(
                world_.value(entity, state_component(m), 0));
            return content_.machines[m].states[id].name;
        }
    }
    return std::nullopt;
}

void Game::queue(content::EventId event) {
    if (queued_[event] == 0) {
        queued_[event] = 1;
        next_.push_back(event);
    }
}

void Game::enter(std::size_t machine, ecs::Entity entity,
                 content::StateId state) {
    world_.value(entity, state_component(machine), 0) =
        static_cast<float>(state);
    const auto emit = content_.machines[machine].states[state].emit;
    if (!emit) {
        return;
    }
    queue(*emit);
    char &logged =
        logged_[entity.index * content_.events.size() + std::size_t{*emit}];
    if (logged == 0) {
        logged = 1;
        emitting_.push_back({entity, *emit});
    }
}

// At most one transition.
void Game::deliver(std::size_t machine, ecs::Entity entity,
                   content::EventId event) {
    const auto current = static_cast<content::StateId>(
        world_.value(entity, state_component(machine), 0));
    for (const content::Transition &transition :
         content_.machines[machine].states[current].transitions) {
        if (transition.on == event) {
            enter(machine, entity, transition.target);
            return;
        }
    }
}

void Game::broadcast(std::size_t machine, content::EventId event,
                     std::span<const ecs::ComponentId> required) {
    world_.each(required, {},
                [&](ecs::Entity entity) { deliver(machine, entity, event); });
}

void Game::send(content::EventId event, std::optional<ecs::Entity> target) {
    VERIFY(event < content_.events.size());
    for (std::size_t m = 0; m < content_.machines.size(); ++m) {
        if (!target) {
            broadcast(m, event, required_[m]);
        } else if (world_.matches(*target, required_[m], {})) {
            deliver(m, *target, event);
        }
    }
    queue(event);
}

bool Game::run(const content::Behavior &behavior, ecs::Entity entity) {
    return std::visit(
        [this, entity](const auto &kind) {
            return apply(world_, entity, kind);
        },
        behavior);
}

void Game::tick() {
    // the world: rules answer the events of the previous tick
    for (const content::EventId event : current_) {
        for (const content::Rule &rule : content_.rules) {
            if (rule.on != event) {
                continue;
            }
            spdlog::debug("rule {} sends {}", rule.name,
                          content_.events[rule.send]);
            const auto machine = content_.entities[rule.to].machine;
            VERIFY(machine.has_value());
            // only the entities of the rule's type, which share the machine
            const ecs::ComponentId required[] = {state_component(*machine),
                                                 type_component(rule.to)};
            broadcast(*machine, rule.send, required);
        }
    }

    // the entities: what each current state does
    for (std::size_t m = 0; m < content_.machines.size(); ++m) {
        const content::Machine &machine = content_.machines[m];
        world_.each(required_[m], {}, [&](ecs::Entity entity) {
            const auto id = static_cast<content::StateId>(
                world_.value(entity, state_component(m), 0));
            const content::State &state = machine.states[id];
            if (state.run && run(*state.run, entity) && state.done) {
                enter(m, entity, *state.done);
            }
        });
    }

    for (const content::System &system : content_.systems) {
        world_.each(system.with, system.without,
                    [&](ecs::Entity entity) { run(system.behavior, entity); });
    }

    // what was emitted becomes visible, and reaches the rules next tick
    current_.swap(next_);
    next_.clear();
    std::ranges::fill(queued_, 0);
    emitted_.swap(emitting_);
    emitting_.clear();
    for (const EmittedEvent &event : emitted_) {
        logged_[event.entity.index * content_.events.size() + event.event] = 0;
    }
}

} // namespace forgeexten::runtime
