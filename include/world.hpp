#pragma once

#include "entity.hpp"
#include "sparse_set.hpp"
#include "verify.hpp"

#include <cstdint>
#include <expected>
#include <span>
#include <vector>

using ComponentId = std::uint32_t;

enum class WorldError { dead_entity, already_has_component, missing_component };

// Entities and their components. The component types are set at construction.
class World {
  public:
    // field_counts[id] is the number of fields of component id.
    World(std::span<const std::size_t> field_counts, std::uint32_t capacity);

    std::uint32_t capacity() const {
        return static_cast<std::uint32_t>(generations_.size());
    }

    // Grows every storage, with a warning, when the capacity is exhausted.
    Entity create();

    bool alive(Entity entity) const {
        return entity.index < generations_.size() &&
               generations_[entity.index] == entity.generation;
    }

    std::expected<void, WorldError> destroy(Entity entity);

    std::expected<void, WorldError> add(Entity entity, ComponentId component,
                                        std::span<const float> values);

    std::expected<void, WorldError> remove(Entity entity,
                                           ComponentId component);

    bool has(Entity entity, ComponentId component) const {
        return alive(entity) && set(component).contains(entity.index);
    }

    // The entity must have the component.
    float &value(Entity entity, ComponentId component, std::size_t field) {
        VERIFY(alive(entity));
        VERIFY(component < sets_.size());
        return sets_[component].value(entity.index, field);
    }

    // Calls fn(entity) for every entity that has all components in `with`,
    // which must not be empty, and none in `without`. fn must not create,
    // destroy, add or remove.
    template <class Fn>
    void each(std::span<const ComponentId> with,
              std::span<const ComponentId> without, Fn &&fn) {
        VERIFY(!with.empty());
        ComponentId driver = with.front();
        for (const ComponentId id : with) {
            if (set(id).size() < set(driver).size()) {
                driver = id;
            }
        }
        ++iterating_;
        for (std::uint32_t i = 0, n = set(driver).size(); i < n; ++i) {
            const std::uint32_t index = set(driver).owner_at(i);
            bool matches = true;
            for (const ComponentId id : with) {
                matches = matches && set(id).contains(index);
            }
            for (const ComponentId id : without) {
                matches = matches && !set(id).contains(index);
            }
            if (matches) {
                fn(Entity{index, generations_[index]});
            }
        }
        --iterating_;
    }

  private:
    const SparseSet &set(ComponentId component) const {
        VERIFY(component < sets_.size());
        return sets_[component];
    }

    void reserve(std::uint32_t new_capacity);

    std::vector<std::uint32_t> generations_;
    std::vector<std::uint32_t> free_;
    std::vector<SparseSet> sets_;
    int iterating_ = 0;
};
