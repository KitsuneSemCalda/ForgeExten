#include <doctest/doctest.h>

#include "ecs/world.hpp"

#include <vector>

using namespace forgeexten;

namespace {
constexpr ecs::ComponentId a = 0;
constexpr ecs::ComponentId b = 1;
constexpr ecs::ComponentId tag = 2;
const std::size_t field_counts[] = {1, 2, 0};

std::vector<float> one(float value) { return {value}; }
std::vector<float> two(float x, float y) { return {x, y}; }
} // namespace

TEST_CASE("erase keeps the other rows reachable") {
    ecs::SparseSet set(2);
    set.reserve(8);
    set.insert(1, two(10, 11));
    set.insert(4, two(40, 41));
    set.insert(6, two(60, 61));
    set.erase(1);
    CHECK(set.size() == 2);
    CHECK_FALSE(set.contains(1));
    CHECK(set.value(4, 0) == 40);
    CHECK(set.value(4, 1) == 41);
    CHECK(set.value(6, 1) == 61);
    set.erase(6);
    CHECK(set.value(4, 0) == 40);
}

TEST_CASE("a stale handle is rejected after its index is reused") {
    ecs::World world(field_counts, 1);
    const ecs::Entity first = world.create();
    REQUIRE(world.add(first, a, one(1)));
    REQUIRE(world.destroy(first));
    const ecs::Entity second = world.create();

    CHECK(second.index == first.index);
    CHECK_FALSE(world.alive(first));
    CHECK_FALSE(world.has(first, a));
    CHECK_FALSE(world.has(second, a));
    CHECK(world.destroy(first).error() == ecs::WorldError::dead_entity);
    CHECK(world.add(first, a, one(2)).error() == ecs::WorldError::dead_entity);
    CHECK(world.remove(first, a).error() == ecs::WorldError::dead_entity);
    CHECK_FALSE(world.alive(ecs::Entity{}));
}

TEST_CASE("add and remove report misuse") {
    ecs::World world(field_counts, 1);
    const ecs::Entity entity = world.create();
    CHECK(world.remove(entity, a).error() ==
          ecs::WorldError::missing_component);
    CHECK(world.add(entity, a, one(1)));
    CHECK(world.add(entity, a, one(2)).error() ==
          ecs::WorldError::already_has_component);
    CHECK(world.value(entity, a, 0) == 1);
    CHECK(world.add(entity, tag, {}));
    CHECK(world.has(entity, tag));
    CHECK(world.remove(entity, a));
    CHECK_FALSE(world.has(entity, a));
}

TEST_CASE("exceeding the capacity grows the world and keeps its content") {
    ecs::World world(field_counts, 2);
    std::vector<ecs::Entity> entities;
    for (int i = 0; i < 5; ++i) {
        entities.push_back(world.create());
        REQUIRE(world.add(entities.back(), a, one(static_cast<float>(i))));
    }
    CHECK(world.capacity() == 8);
    for (int i = 0; i < 5; ++i) {
        CHECK(world.value(entities[i], a, 0) == static_cast<float>(i));
    }
}

TEST_CASE("each honours the required and the excluded components") {
    ecs::World world(field_counts, 4);
    const ecs::Entity only_a = world.create();
    const ecs::Entity both = world.create();
    const ecs::Entity tagged = world.create();
    REQUIRE(world.add(only_a, a, one(1)));
    REQUIRE(world.add(both, a, one(2)));
    REQUIRE(world.add(both, b, two(3, 3)));
    REQUIRE(world.add(tagged, a, one(4)));
    REQUIRE(world.add(tagged, b, two(5, 5)));
    REQUIRE(world.add(tagged, tag, {}));

    const ecs::ComponentId with[] = {a, b};
    const ecs::ComponentId without[] = {tag};
    std::vector<ecs::Entity> visited;
    world.each(with, without,
               [&](ecs::Entity entity) { visited.push_back(entity); });
    CHECK(visited == std::vector<ecs::Entity>{both});
}
