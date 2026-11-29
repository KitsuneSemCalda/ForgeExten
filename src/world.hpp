#pragma once

#include "entity.hpp"
#include "sparse_set.hpp"
#include "verify.hpp"

#include <cstdint>
#include <cstdio>
#include <expected>
#include <tuple>
#include <utility>
#include <vector>

enum class WorldError { dead_entity, already_has_component, missing_component };

// Entities and their components. The component types are fixed at compile time.
template <class... Components> class World {
  public:
    explicit World(std::uint32_t capacity) {
        VERIFY(capacity > 0);
        reserve(capacity);
    }

    std::uint32_t capacity() const {
        return static_cast<std::uint32_t>(generations_.size());
    }

    // Grows every storage, with a warning, when the capacity is exhausted.
    Entity create() {
        VERIFY(iterating_ == 0);
        if (free_.empty()) {
            const std::uint32_t grown = capacity() * 2;
            VERIFY(grown > capacity());
            std::fprintf(
                stderr, "warning: entity capacity %u exceeded, growing to %u\n",
                capacity(), grown);
            reserve(grown);
        }
        const std::uint32_t index = free_.back();
        free_.pop_back();
        return Entity{index, generations_[index]};
    }

    bool alive(Entity entity) const {
        return entity.index < generations_.size() &&
               generations_[entity.index] == entity.generation;
    }

    std::expected<void, WorldError> destroy(Entity entity) {
        VERIFY(iterating_ == 0);
        if (!alive(entity)) {
            return std::unexpected(WorldError::dead_entity);
        }
        (erase_if_present(set<Components>(), entity.index), ...);
        ++generations_[entity.index];
        free_.push_back(entity.index);
        return {};
    }

    template <class T>
    std::expected<void, WorldError> add(Entity entity, T component) {
        VERIFY(iterating_ == 0);
        if (!alive(entity)) {
            return std::unexpected(WorldError::dead_entity);
        }
        if (set<T>().contains(entity.index)) {
            return std::unexpected(WorldError::already_has_component);
        }
        set<T>().insert(entity.index, std::move(component));
        return {};
    }

    template <class T> std::expected<void, WorldError> remove(Entity entity) {
        VERIFY(iterating_ == 0);
        if (!alive(entity)) {
            return std::unexpected(WorldError::dead_entity);
        }
        if (!set<T>().contains(entity.index)) {
            return std::unexpected(WorldError::missing_component);
        }
        set<T>().erase(entity.index);
        return {};
    }

    // Returns nullptr for a dead entity or a missing component. The pointer is
    // valid until the next structural change.
    template <class T> T *find(Entity entity) {
        return alive(entity) ? set<T>().find(entity.index) : nullptr;
    }

    // Calls fn(entity, first, rest...) for every entity that has all the listed
    // components. fn must not create, destroy, add or remove.
    template <class First, class... Rest, class Fn> void each(Fn &&fn) {
        SparseSet<First> &driver = set<First>();
        ++iterating_;
        for (std::uint32_t i = 0, n = driver.size(); i < n; ++i) {
            const std::uint32_t index = driver.owner_at(i);
            if ((set<Rest>().contains(index) && ...)) {
                fn(Entity{index, generations_[index]}, *driver.find(index),
                   *set<Rest>().find(index)...);
            }
        }
        --iterating_;
    }

  private:
    template <class T> SparseSet<T> &set() {
        return std::get<SparseSet<T>>(sets_);
    }

    template <class T>
    static void erase_if_present(SparseSet<T> &target, std::uint32_t index) {
        if (target.contains(index)) {
            target.erase(index);
        }
    }

    void reserve(std::uint32_t new_capacity) {
        const std::uint32_t old_capacity = capacity();
        generations_.resize(new_capacity, 1);
        free_.reserve(new_capacity);
        // pushed in reverse so that lower indices are handed out first
        for (std::uint32_t i = new_capacity; i > old_capacity; --i) {
            free_.push_back(i - 1);
        }
        (set<Components>().reserve(new_capacity), ...);
    }

    std::vector<std::uint32_t> generations_;
    std::vector<std::uint32_t> free_;
    std::tuple<SparseSet<Components>...> sets_;
    int iterating_ = 0;
};
