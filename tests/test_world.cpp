#include <doctest/doctest.h>

#include "world.hpp"

#include <vector>

namespace {
struct A {
    int value = 0;
};
struct B {
    int value = 0;
};
using TestWorld = World<A, B>;
} // namespace

TEST_CASE("erase keeps the other components reachable") {
    SparseSet<A> set;
    set.reserve(8);
    set.insert(1, {10});
    set.insert(4, {40});
    set.insert(6, {60});
    set.erase(1);
    CHECK(set.size() == 2);
    CHECK_FALSE(set.contains(1));
    CHECK(set.find(4)->value == 40);
    CHECK(set.find(6)->value == 60);
    set.erase(6);
    CHECK(set.find(4)->value == 40);
}

TEST_CASE("a stale handle is rejected after its index is reused") {
    TestWorld world(1);
    const Entity first = world.create();
    REQUIRE(world.add(first, A{1}));
    REQUIRE(world.destroy(first));
    const Entity second = world.create();

    CHECK(second.index == first.index);
    CHECK_FALSE(world.alive(first));
    CHECK(world.find<A>(first) == nullptr);
    CHECK(world.find<A>(second) == nullptr);
    CHECK(world.destroy(first).error() == WorldError::dead_entity);
    CHECK(world.add(first, A{2}).error() == WorldError::dead_entity);
    CHECK(world.remove<A>(first).error() == WorldError::dead_entity);
    CHECK_FALSE(world.alive(Entity{}));
}

TEST_CASE("add and remove report misuse") {
    TestWorld world(1);
    const Entity entity = world.create();
    CHECK(world.remove<A>(entity).error() == WorldError::missing_component);
    CHECK(world.add(entity, A{1}));
    CHECK(world.add(entity, A{2}).error() == WorldError::already_has_component);
    CHECK(world.find<A>(entity)->value == 1);
    CHECK(world.remove<A>(entity));
    CHECK(world.find<A>(entity) == nullptr);
}

TEST_CASE("exceeding the capacity grows the world and keeps its content") {
    TestWorld world(2);
    std::vector<Entity> entities;
    for (int i = 0; i < 5; ++i) {
        entities.push_back(world.create());
        REQUIRE(world.add(entities.back(), A{i}));
    }
    CHECK(world.capacity() == 8);
    for (int i = 0; i < 5; ++i) {
        CHECK(world.find<A>(entities[i])->value == i);
    }
}

TEST_CASE("each visits only entities with every listed component") {
    TestWorld world(4);
    const Entity only_a = world.create();
    const Entity both = world.create();
    const Entity only_b = world.create();
    REQUIRE(world.add(only_a, A{1}));
    REQUIRE(world.add(both, A{2}));
    REQUIRE(world.add(both, B{3}));
    REQUIRE(world.add(only_b, B{4}));

    int visits = 0;
    world.each<A, B>([&](Entity entity, A &a, B &b) {
        ++visits;
        CHECK(entity == both);
        CHECK(a.value == 2);
        CHECK(b.value == 3);
    });
    CHECK(visits == 1);
}
