#include "ecs/world.hpp"

#include <spdlog/spdlog.h>

namespace forgeexten::ecs {

World::World(std::span<const std::size_t> field_counts,
             std::uint32_t capacity) {
    VERIFY(capacity > 0);
    sets_.reserve(field_counts.size());
    for (const std::size_t fields : field_counts) {
        sets_.emplace_back(fields);
    }
    reserve(capacity);
}

Entity World::create() {
    VERIFY(iterating_ == 0);
    if (free_.empty()) {
        const std::uint32_t grown = capacity() * 2;
        VERIFY(grown > capacity());
        spdlog::warn("entity capacity {} exceeded, growing to {}", capacity(),
                     grown);
        reserve(grown);
    }
    const std::uint32_t index = free_.back();
    free_.pop_back();
    live_[index] = 1;
    return Entity{index, generations_[index]};
}

std::expected<void, WorldError> World::destroy(Entity entity) {
    VERIFY(iterating_ == 0);
    if (!alive(entity)) {
        return std::unexpected(WorldError::dead_entity);
    }
    for (AK::SparseSet &target : sets_) {
        if (target.contains(entity.index)) {
            target.erase(entity.index);
        }
    }
    ++generations_[entity.index];
    live_[entity.index] = 0;
    free_.push_back(entity.index);
    return {};
}

std::expected<void, WorldError> World::add(Entity entity, ComponentId component,
                                           std::span<const float> values) {
    VERIFY(iterating_ == 0);
    if (!alive(entity)) {
        return std::unexpected(WorldError::dead_entity);
    }
    if (set(component).contains(entity.index)) {
        return std::unexpected(WorldError::already_has_component);
    }
    sets_[component].insert(entity.index, values);
    return {};
}

std::expected<void, WorldError> World::remove(Entity entity,
                                              ComponentId component) {
    VERIFY(iterating_ == 0);
    if (!alive(entity)) {
        return std::unexpected(WorldError::dead_entity);
    }
    if (!set(component).contains(entity.index)) {
        return std::unexpected(WorldError::missing_component);
    }
    sets_[component].erase(entity.index);
    return {};
}

void World::reserve(std::uint32_t new_capacity) {
    const std::uint32_t old_capacity = capacity();
    generations_.resize(new_capacity, 1);
    live_.resize(new_capacity, 0);
    free_.reserve(new_capacity);
    // pushed in reverse so that lower indices are handed out first
    for (std::uint32_t i = new_capacity; i > old_capacity; --i) {
        free_.push_back(i - 1);
    }
    for (AK::SparseSet &target : sets_) {
        target.reserve(new_capacity);
    }
}

} // namespace forgeexten::ecs
