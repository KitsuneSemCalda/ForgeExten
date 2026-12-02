#include <doctest/doctest.h>

#include "ecs/world.hpp"

#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

#include <memory>
#include <sstream>
#include <string>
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

TEST_CASE("growing logs one warning") {
    std::ostringstream output;
    const std::shared_ptr<spdlog::logger> previous = spdlog::default_logger();
    spdlog::set_default_logger(std::make_shared<spdlog::logger>(
        "test", std::make_shared<spdlog::sinks::ostream_sink_mt>(output)));
    ecs::World world(field_counts, 1);
    world.create();
    CHECK(output.str().empty());
    world.create();
    spdlog::set_default_logger(previous);

    CHECK(output.str().find("[warning] entity capacity 1 exceeded, growing "
                            "to 2") != std::string::npos);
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

TEST_CASE(
    "find gives the live entity of an index, and nothing for the others") {
    const std::size_t fields[] = {1};
    ecs::World world(fields, 4);
    CHECK(world.find(0) == std::nullopt); // never created
    const ecs::Entity entity = world.create();
    CHECK(world.find(entity.index) == entity);
    REQUIRE(world.destroy(entity).has_value());
    CHECK(world.find(entity.index) == std::nullopt);
    const ecs::Entity reused = world.create();
    CHECK(reused.index == entity.index);
    CHECK(world.find(reused.index) == reused);
    CHECK(world.find(reused.index) != entity); // the old handle is not alive
    CHECK(world.find(1000) == std::nullopt);
}

TEST_CASE("each_rows gives the same entities as each, with their rows") {
    ecs::World world(field_counts, 4);
    std::vector<ecs::Entity> made;
    for (int i = 0; i < 20; ++i) {
        made.push_back(world.create());
        const float n = static_cast<float>(i);
        if (i % 2 == 0) {
            REQUIRE(world.add(made.back(), a, one(n)));
        }
        if (i % 3 == 0) {
            REQUIRE(world.add(made.back(), b, two(n, -n)));
        }
        if (i % 5 == 0) {
            REQUIRE(world.add(made.back(), tag, {}));
        }
    }
    // so that rows are not in the order of the indices
    REQUIRE(world.destroy(made[0]));
    REQUIRE(world.remove(made[6], a));
    REQUIRE(world.add(made[6], a, one(6)));

    const ecs::ComponentId with[] = {a, b};
    const ecs::ComponentId without[] = {tag};
    std::vector<ecs::Entity> expected;
    world.each(with, without,
               [&](ecs::Entity entity) { expected.push_back(entity); });
    REQUIRE_FALSE(expected.empty());
    std::vector<ecs::Entity> seen;
    world.each_rows(with, without, [&](ecs::Entity entity, ecs::Rows rows) {
        seen.push_back(entity);
        CHECK(&world.column(a, 0)[rows[a]] == &world.value(entity, a, 0));
        CHECK(&world.column(b, 0)[rows[b]] == &world.value(entity, b, 0));
        CHECK(&world.column(b, 1)[rows[b]] == &world.value(entity, b, 1));
    });
    CHECK(seen == expected);
}
