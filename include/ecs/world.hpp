#pragma once

#include "AK/sparse_set.hpp"
#include "AK/verify.hpp"
#include "ecs/entity.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace forgeexten::ecs {

using ComponentId = std::uint32_t;

enum class WorldError { dead_entity, already_has_component, missing_component };

// Where an entity's values are: its row in each component, by ComponentId.
using Rows = std::span<const std::uint32_t>;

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

    // Puts a world with no entities as another one was: the generation of every
    // index, which of them are alive (strictly increasing), and the free ones
    // in the order they will be handed out, the last first. Grows the storage
    // to hold `generations`. The components of the live entities are added
    // after, with add(). The caller has checked the numbers: every index below
    // generations.size(), the live and the free ones each once, together all.
    void restore(std::span<const std::uint32_t> generations,
                 std::span<const std::uint32_t> live,
                 std::span<const std::uint32_t> free_order);

    // What save and restore need to know: the generation of an index (below the
    // capacity), the free indices in the order they are handed out (the last
    // first), and whether any entity is alive.
    std::uint32_t generation(std::uint32_t index) const {
        return generations_[index];
    }
    const std::vector<std::uint32_t> &free_order() const { return free_; }
    std::optional<Entity> find_first() const {
        for (std::uint32_t i = 0; i < live_.size(); ++i) {
            if (live_[i] != 0) {
                return Entity{i, generations_[i]};
            }
        }
        return std::nullopt;
    }

    // The live entity that has this index, if any.
    std::optional<Entity> find(std::uint32_t index) const {
        if (index < generations_.size() && live_[index] != 0) {
            return Entity{index, generations_[index]};
        }
        return std::nullopt;
    }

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

    // The values of a field of a component, by row. Valid until the next
    // structural change.
    float *column(ComponentId component, std::size_t field) {
        VERIFY(component < sets_.size());
        return sets_[component].column(field);
    }

    // True for a live entity with all of `with` and none of `without`.
    bool matches(Entity entity, std::span<const ComponentId> with,
                 std::span<const ComponentId> without) const {
        return alive(entity) && has_all(entity.index, with, without);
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
            if (has_all(index, with, without)) {
                fn(Entity{index, generations_[index]});
            }
        }
        --iterating_;
    }

    // Like each(), but each entity is looked up once in each component of
    // `with`: fn(entity, rows) reads column(c, field)[rows[c]] for those.
    // The rows of other components are meaningless. Not to be called from
    // inside itself, and fn must not create, destroy, add or remove.
    template <class Fn>
    void each_rows(std::span<const ComponentId> with,
                   std::span<const ComponentId> without, Fn &&fn) {
        VERIFY(!with.empty());
        VERIFY(!reading_rows_);
        ComponentId driver = with.front();
        for (const ComponentId id : with) {
            if (set(id).size() < set(driver).size()) {
                driver = id;
            }
        }
        reading_rows_ = true;
        ++iterating_;
        for (std::uint32_t i = 0, n = set(driver).size(); i < n; ++i) {
            const std::uint32_t index = set(driver).owner_at(i);
            bool matches = true;
            for (const ComponentId id : with) {
                rows_[id] = set(id).row_of(index);
                matches = matches && rows_[id] != AK::SparseSet::none;
            }
            for (const ComponentId id : without) {
                matches = matches && !set(id).contains(index);
            }
            if (matches) {
                fn(Entity{index, generations_[index]}, Rows(rows_));
            }
        }
        --iterating_;
        reading_rows_ = false;
    }

  private:
    const AK::SparseSet &set(ComponentId component) const {
        VERIFY(component < sets_.size());
        return sets_[component];
    }

    bool has_all(std::uint32_t index, std::span<const ComponentId> with,
                 std::span<const ComponentId> without) const {
        bool result = true;
        for (const ComponentId id : with) {
            result = result && set(id).contains(index);
        }
        for (const ComponentId id : without) {
            result = result && !set(id).contains(index);
        }
        return result;
    }

    void reserve(std::uint32_t new_capacity);

    std::vector<std::uint32_t> generations_;
    std::vector<char> live_; // per index: created and not destroyed
    std::vector<std::uint32_t> free_;
    std::vector<AK::SparseSet> sets_;
    std::vector<std::uint32_t> rows_; // per component, for each_rows()
    int iterating_ = 0;
    bool reading_rows_ = false;
};

} // namespace forgeexten::ecs
