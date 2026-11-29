#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "script/script.hpp"

#include <cstdlib>
#include <new>
#include <vector>

using namespace forgeexten;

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

// The door fixture, driven through the names its script registers.
struct Door {
    runtime::Game game;
    ecs::ComponentId rotation, swing, lock;
    content::EventId interact, lock_event, unlock, opened, closed;
    ecs::Entity entity;

    explicit Door(std::uint32_t capacity = 4)
        : game(script::load_packages("tests/fixtures/door/packages"),
               capacity) {
        rotation = component("base:rotation");
        swing = component("base:swing");
        lock = component("base:lock");
        interact = event("base:interact");
        lock_event = event("base:lock");
        unlock = event("base:unlock");
        opened = event("base:opened");
        closed = event("base:closed");
        entity = game.spawn(0);
    }

    ecs::ComponentId component(const char *name) {
        return find_named(game.content().components, name).value();
    }

    content::EventId event(const std::string &name) {
        for (content::EventId i = 0; i < game.content().events.size(); ++i) {
            if (game.content().events[i] == name) {
                return i;
            }
        }
        FAIL("unknown event ", name);
        return 0;
    }

    float angle() { return game.world().value(entity, rotation, 0); }

    // Returns the tick, counted from 1, that emitted an event, or 0 for none.
    int ticks_until_event(int limit) {
        for (int i = 1; i <= limit; ++i) {
            game.tick();
            if (!game.emitted().empty()) {
                return i;
            }
        }
        return 0;
    }
};

} // namespace

TEST_CASE("a door opens and closes in half a second, with one event each") {
    Door door;
    door.game.send(door.interact);
    CHECK(door.ticks_until_event(120) == 30);
    CHECK(door.game.emitted().front().entity == door.entity);
    CHECK(door.game.emitted().front().event == door.opened);
    CHECK(door.angle() == 90.0f);
    CHECK(door.ticks_until_event(60) == 0);

    door.game.send(door.interact);
    CHECK(door.ticks_until_event(120) == 30);
    CHECK(door.game.emitted().front().event == door.closed);
    CHECK(door.angle() == 0.0f);
}

TEST_CASE("interacting during the movement reverses it at once") {
    Door door;
    door.game.send(door.interact);
    CHECK(door.ticks_until_event(10) == 0);
    const float halfway = door.angle();
    CHECK(halfway == doctest::Approx(30.0f));

    door.game.send(door.interact);
    door.game.tick();
    CHECK(door.angle() < halfway);
    CHECK(door.ticks_until_event(120) > 0);
    CHECK(door.game.emitted().front().event == door.closed);
}

TEST_CASE("a lock stops the movement and unlocking resumes it") {
    Door door;
    door.game.send(door.interact);
    CHECK(door.ticks_until_event(10) == 0);
    const float stopped = door.angle();

    door.game.send(door.lock_event);
    CHECK(door.game.world().has(door.entity, door.lock));
    CHECK(door.ticks_until_event(60) == 0);
    door.game.send(door.interact); // ignored while locked
    door.game.send(door.lock_event);
    CHECK(door.angle() == stopped);

    door.game.send(door.unlock);
    CHECK_FALSE(door.game.world().has(door.entity, door.lock));
    CHECK(door.ticks_until_event(120) == 20);
    CHECK(door.game.emitted().front().event == door.opened);
}

TEST_CASE("events leave entities without the required components alone") {
    runtime::Game game(script::load_script(R"(
        register.component("t:flag", { on = false })
        register.component("t:other", {})
        register.entity("t:thing", { components = { ["t:other"] = {} } })
        register.system("t:flip", { on = "t:go", with = { f = "t:flag" },
            run = behavior.toggle { field = "f.on" } })
    )"),
                       1);
    const ecs::Entity thing = game.spawn(0);
    game.send(0);
    CHECK_FALSE(game.world().has(thing, 0));
}

TEST_CASE("a targeted event reaches only its target") {
    Door door;
    const ecs::Entity other = door.game.spawn(0);
    const auto moving = [&](ecs::Entity entity) {
        const content::ComponentType &type =
            door.game.content().components[door.swing];
        const std::size_t field = find_named(type.fields, "moving").value();
        return door.game.world().value(entity, door.swing, field) != 0.0f;
    };
    door.game.send(door.interact, other);
    CHECK(moving(other));
    CHECK_FALSE(moving(door.entity));

    door.game.send(door.lock_event, door.entity);
    CHECK(door.game.world().has(door.entity, door.lock));
    CHECK_FALSE(door.game.world().has(other, door.lock));

    door.game.send(door.interact, door.entity); // the system excludes locked
    CHECK_FALSE(moving(door.entity));

    REQUIRE(door.game.world().destroy(other));
    const ecs::Entity reused = door.game.spawn(0);
    door.game.send(door.interact, other); // stale handle
    CHECK_FALSE(moving(reused));
}

TEST_CASE("systems run in registration order") {
    const char *header = R"(
        register.component("t:flag", { on = false })
        register.component("t:mark", {})
        register.entity("t:thing", { components = { ["t:flag"] = {} } })
    )";
    const char *add = R"(register.system("t:add", { on = "t:go",
        with = { f = "t:flag" }, run = behavior.add("t:mark") }))";
    const char *remove = R"(register.system("t:remove", { on = "t:go",
        with = { f = "t:flag" }, run = behavior.remove("t:mark") }))";
    for (const bool add_first : {true, false}) {
        runtime::Game game(script::load_script(std::string(header) +
                                               (add_first ? add : remove) +
                                               (add_first ? remove : add)),
                           1);
        const ecs::Entity thing = game.spawn(0);
        game.send(0);
        CHECK(game.world().has(thing, 1) == !add_first);
    }
}

TEST_CASE("ticks and events do not allocate, even after growth") {
    Door door(2);
    std::vector<ecs::Entity> others;
    for (int i = 0; i < 4; ++i) {
        others.push_back(door.game.spawn(0));
    }

    const long before = allocations;
    std::size_t events = 0;
    door.game.send(door.interact);
    for (int i = 0; i < 40; ++i) {
        door.game.tick();
        events += door.game.emitted().size();
    }
    door.game.send(door.lock_event);
    door.game.send(door.unlock);
    door.game.send(door.lock_event, door.entity);
    door.game.send(door.unlock, door.entity);
    for (const ecs::Entity entity : others) {
        door.game.world().destroy(entity).value();
    }
    for (int i = 0; i < 4; ++i) {
        door.game.spawn(0);
    }
    const long after = allocations;

    CHECK(events == 5);
    CHECK(after == before);
}
