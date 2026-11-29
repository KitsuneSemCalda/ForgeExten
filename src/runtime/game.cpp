#include "runtime/game.hpp"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>

namespace forgeexten::runtime {

namespace {

std::vector<std::size_t> field_counts(const content::Content &content) {
    std::vector<std::size_t> counts;
    for (const content::ComponentType &type : content.components) {
        counts.push_back(type.fields.size());
    }
    return counts;
}

float &at(ecs::World &world, ecs::Entity entity, content::FieldRef ref) {
    return world.value(entity, ref.component, ref.field);
}

} // namespace

Game::Game(content::Content content, std::uint32_t capacity)
    : content_(std::move(content)), world_(field_counts(content_), capacity) {
    for (const content::ComponentType &type : content_.components) {
        std::vector<float> &values = defaults_.emplace_back();
        for (const content::Field &field : type.fields) {
            values.push_back(field.initial);
        }
    }
    reserve_buffers();
}

// Each system emits or changes at most once per entity.
void Game::reserve_buffers() {
    std::size_t swings = 0;
    std::size_t changes = 0;
    for (const content::System &system : content_.systems) {
        swings +=
            std::holds_alternative<content::SwingBehavior>(system.behavior);
        changes +=
            std::holds_alternative<content::AddBehavior>(system.behavior) ||
            std::holds_alternative<content::RemoveBehavior>(system.behavior);
    }
    emitted_.reserve(swings * world_.capacity());
    changes_.reserve(changes * world_.capacity());
}

ecs::Entity Game::spawn(std::size_t type) {
    VERIFY(type < content_.entities.size());
    const ecs::Entity entity = world_.create();
    reserve_buffers(); // the world may have grown
    for (const content::ComponentValues &entry :
         content_.entities[type].components) {
        VERIFY(world_.add(entity, entry.component, entry.values));
    }
    return entity;
}

void Game::run(const content::System &system,
               std::optional<ecs::Entity> target) {
    std::visit(
        [this, &system, target](const auto &behavior) {
            using Kind = std::decay_t<decltype(behavior)>;
            const auto apply = [&](ecs::Entity entity) {
                if constexpr (std::is_same_v<Kind, content::SwingBehavior>) {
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
                } else if constexpr (std::is_same_v<Kind,
                                                    content::ToggleBehavior>) {
                    float &field = at(world_, entity, behavior.field);
                    field = field == 0.0f ? 1.0f : 0.0f;
                    if (behavior.activate) {
                        at(world_, entity, *behavior.activate) = 1.0f;
                    }
                } else {
                    changes_.push_back(
                        {entity, behavior.component,
                         std::is_same_v<Kind, content::AddBehavior>});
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

void Game::send(content::EventId event, std::optional<ecs::Entity> target) {
    for (const content::System &system : content_.systems) {
        if (system.on == event) {
            run(system, target);
        }
    }
    apply_changes();
}

void Game::tick() {
    emitted_.clear();
    for (const content::System &system : content_.systems) {
        if (!system.on) {
            run(system, std::nullopt);
        }
    }
    apply_changes();
}

} // namespace forgeexten::runtime
