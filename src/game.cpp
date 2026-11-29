#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>

namespace {

std::vector<std::size_t> field_counts(const Content &content) {
    std::vector<std::size_t> counts;
    for (const ComponentType &type : content.components) {
        counts.push_back(type.fields.size());
    }
    return counts;
}

float &at(World &world, Entity entity, FieldRef ref) {
    return world.value(entity, ref.component, ref.field);
}

} // namespace

Game::Game(Content content, std::uint32_t capacity)
    : content_(std::move(content)), world_(field_counts(content_), capacity) {
    for (const ComponentType &type : content_.components) {
        std::vector<float> &values = defaults_.emplace_back();
        for (const Field &field : type.fields) {
            values.push_back(field.initial);
        }
    }
    reserve_buffers();
}

// Each system emits or changes at most once per entity.
void Game::reserve_buffers() {
    std::size_t swings = 0;
    std::size_t changes = 0;
    for (const System &system : content_.systems) {
        swings += std::holds_alternative<SwingBehavior>(system.behavior);
        changes += std::holds_alternative<AddBehavior>(system.behavior) ||
                   std::holds_alternative<RemoveBehavior>(system.behavior);
    }
    emitted_.reserve(swings * world_.capacity());
    changes_.reserve(changes * world_.capacity());
}

Entity Game::spawn(std::size_t type) {
    VERIFY(type < content_.entities.size());
    const Entity entity = world_.create();
    reserve_buffers(); // the world may have grown
    for (const ComponentValues &entry : content_.entities[type].components) {
        VERIFY(world_.add(entity, entry.component, entry.values));
    }
    return entity;
}

void Game::run(const System &system, std::optional<Entity> target) {
    std::visit(
        [this, &system, target](const auto &behavior) {
            using Kind = std::decay_t<decltype(behavior)>;
            const auto apply = [&](Entity entity) {
                if constexpr (std::is_same_v<Kind, SwingBehavior>) {
                    float &moving = at(world_, entity, behavior.moving);
                    if (moving == 0.0f) {
                        return;
                    }
                    const bool opening =
                        at(world_, entity, behavior.opening) != 0.0f;
                    const float target =
                        at(world_, entity,
                           opening ? behavior.open : behavior.closed);
                    float &value = at(world_, entity, behavior.value);
                    const float remaining = target - value;
                    const float step =
                        std::max(at(world_, entity, behavior.speed), 0.0f) *
                        fixed_step_seconds;
                    if (std::abs(remaining) > step) {
                        value += std::copysign(step, remaining);
                        return;
                    }
                    value = target;
                    moving = 0.0f;
                    const auto event =
                        opening ? behavior.opened_event : behavior.closed_event;
                    if (event) {
                        emitted_.push_back({entity, *event});
                    }
                } else if constexpr (std::is_same_v<Kind, ToggleBehavior>) {
                    float &field = at(world_, entity, behavior.field);
                    field = field == 0.0f ? 1.0f : 0.0f;
                    if (behavior.activate) {
                        at(world_, entity, *behavior.activate) = 1.0f;
                    }
                } else {
                    changes_.push_back({entity, behavior.component,
                                        std::is_same_v<Kind, AddBehavior>});
                }
            };
            if (!target) {
                world_.each(system.with, system.without, apply);
            } else if (world_.matches(*target, system.with, system.without)) {
                apply(*target);
            }
        },
        system.behavior);
}

// Adding a present component or removing an absent one does nothing.
void Game::apply_changes() {
    for (const Change &change : changes_) {
        if (change.add) {
            (void)world_.add(change.entity, change.component,
                             defaults_[change.component]);
        } else {
            (void)world_.remove(change.entity, change.component);
        }
    }
    changes_.clear();
}

void Game::send(EventId event, std::optional<Entity> target) {
    for (const System &system : content_.systems) {
        if (system.on == event) {
            run(system, target);
        }
    }
    apply_changes();
}

void Game::tick() {
    emitted_.clear();
    for (const System &system : content_.systems) {
        if (!system.on) {
            run(system, std::nullopt);
        }
    }
    apply_changes();
}
