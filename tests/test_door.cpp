#include <doctest/doctest.h>

#include "door.hpp"

#include <cstdlib>
#include <new>

namespace {
long allocations = 0;
}

// counts every allocation made by the test binary
void *operator new(std::size_t size) {
    ++allocations;
    if (void *memory = std::malloc(size > 0 ? size : 1)) {
        return memory;
    }
    throw std::bad_alloc();
}
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }

namespace {

const EntityDefinition door_definition{Rotation{}, Swing{}, false};

// Returns the tick, counted from 1, that produced an event, or 0 for none.
int ticks_until_event(Game &game, int limit) {
    for (int i = 1; i <= limit; ++i) {
        tick(game);
        if (!game.events.empty()) {
            return i;
        }
    }
    return 0;
}

float angle_of(Game &game, Entity door) {
    return game.world.find<Rotation>(door)->angle;
}

} // namespace

TEST_CASE("a door opens and closes in half a second, with one event each") {
    Game game(4);
    const Entity door = spawn(game, door_definition);

    REQUIRE(interact(game.world, door));
    CHECK(ticks_until_event(game, 120) == 30);
    CHECK(game.events.front().entity == door);
    CHECK(game.events.front().kind == DoorEventKind::opened);
    CHECK(angle_of(game, door) == 90.0f);
    CHECK(ticks_until_event(game, 60) == 0);

    REQUIRE(interact(game.world, door));
    CHECK(ticks_until_event(game, 120) == 30);
    CHECK(game.events.front().kind == DoorEventKind::closed);
    CHECK(angle_of(game, door) == 0.0f);
}

TEST_CASE("interacting during the movement reverses it at once") {
    Game game(4);
    const Entity door = spawn(game, door_definition);
    REQUIRE(interact(game.world, door));
    CHECK(ticks_until_event(game, 10) == 0);
    const float halfway = angle_of(game, door);
    CHECK(halfway == doctest::Approx(30.0f));

    REQUIRE(interact(game.world, door));
    tick(game);
    CHECK(angle_of(game, door) < halfway);
    CHECK(ticks_until_event(game, 120) > 0);
    CHECK(game.events.front().kind == DoorEventKind::closed);
}

TEST_CASE("a lock stops the movement and unlocking resumes it") {
    Game game(4);
    const Entity door = spawn(game, door_definition);
    REQUIRE(interact(game.world, door));
    CHECK(ticks_until_event(game, 10) == 0);
    const float stopped = angle_of(game, door);

    REQUIRE(game.world.add(door, Lock{}));
    CHECK(ticks_until_event(game, 60) == 0);
    CHECK(angle_of(game, door) == stopped);
    CHECK(interact(game.world, door).error() == InteractError::locked);

    REQUIRE(game.world.remove<Lock>(door));
    CHECK(ticks_until_event(game, 120) == 20);
    CHECK(game.events.front().kind == DoorEventKind::opened);
}

TEST_CASE("interact refuses dead entities and non-doors") {
    Game game(4);
    const Entity statue = spawn(game, EntityDefinition{Rotation{}, {}, false});
    CHECK(interact(game.world, statue).error() == InteractError::not_a_door);
    REQUIRE(game.world.destroy(statue));
    CHECK(interact(game.world, statue).error() == InteractError::dead_entity);
}

TEST_CASE("ticks and structural changes do not allocate, even after growth") {
    Game game(2);
    Entity doors[5];
    for (Entity &door : doors) {
        door = spawn(game, door_definition);
        interact(game.world, door).value();
    }

    const long before = allocations;
    std::size_t events = 0;
    for (int i = 0; i < 40; ++i) {
        tick(game);
        events += game.events.size();
    }
    for (const Entity door : doors) {
        game.world.add(door, Lock{}).value();
        game.world.remove<Lock>(door).value();
        game.world.destroy(door).value();
    }
    for (int i = 0; i < 5; ++i) {
        spawn(game, door_definition);
    }
    const long after = allocations;

    CHECK(events == 5);
    CHECK(after == before);
}
