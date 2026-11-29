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
    ecs::ComponentId rotation;
    content::EventId interact, lock_event, unlock, opened, closed, rang;
    ecs::Entity entity;

    explicit Door(std::uint32_t capacity = 4)
        : game(script::load_packages("tests/fixtures/door/packages"),
               capacity) {
        rotation =
            find_named(game.content().components, "base:rotation").value();
        interact = event("base:interact");
        lock_event = event("base:lock");
        unlock = event("base:unlock");
        opened = event("base:opened");
        closed = event("base:closed");
        rang = event("base:rang");
        entity = spawn("base:door");
    }

    ecs::Entity spawn(const char *type) {
        return game.spawn(find_named(game.content().entities, type).value());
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

    std::string_view state(ecs::Entity of) { return game.state(of).value(); }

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

// Content with one entity type, "t:thing", whose machine has `states`.
content::Content thing(const std::string &states,
                       const std::string &rest = "") {
    return script::load_script(
        "register.machine('t:m', { initial = 'a', states = " + states +
        " }) register.entity('t:thing', { components = {}, machine = 't:m' "
        "}) " +
        rest);
}

content::EventId named(const content::Content &content,
                       const std::string &name) {
    for (content::EventId i = 0; i < content.events.size(); ++i) {
        if (content.events[i] == name) {
            return i;
        }
    }
    FAIL("unknown event ", name);
    return 0;
}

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
    CHECK(door.state(door.entity) == "locked_opening");
    CHECK(door.ticks_until_event(60) == 0);
    door.game.send(door.interact); // ignored while locked
    door.game.send(door.lock_event);
    CHECK(door.angle() == stopped);

    door.game.send(door.unlock);
    CHECK(door.state(door.entity) == "opening");
    CHECK(door.ticks_until_event(120) == 20);
    CHECK(door.game.emitted().front().event == door.opened);
}

TEST_CASE("unlocking a door at rest does not announce it again") {
    Door door;
    door.game.send(door.interact);
    CHECK(door.ticks_until_event(120) == 30);
    door.game.send(door.lock_event);
    door.game.send(door.unlock);
    CHECK(door.state(door.entity) == "open");
    CHECK(door.ticks_until_event(60) == 0);
}

TEST_CASE("events leave entities whose state does not accept them alone") {
    Door door;
    const ecs::Entity bell = door.spawn("base:bell");
    door.game.send(door.unlock);
    CHECK(door.state(door.entity) == "closed");
    door.game.send(door.interact);
    CHECK(door.state(bell) == "quiet");
}

TEST_CASE("a targeted event reaches only its target") {
    Door door;
    const ecs::Entity other = door.spawn("base:door");
    door.game.send(door.interact, other);
    CHECK(door.state(other) == "opening");
    CHECK(door.state(door.entity) == "closed");

    door.game.send(door.lock_event, door.entity);
    CHECK(door.state(door.entity) == "locked_closed");
    CHECK(door.state(other) == "opening");

    REQUIRE(door.game.world().destroy(other));
    const ecs::Entity reused = door.spawn("base:door");
    door.game.send(door.interact, other); // stale handle
    CHECK(door.state(reused) == "closed");
}

TEST_CASE("a rule answers an emitted event on the next tick") {
    Door door;
    const ecs::Entity bell = door.spawn("base:bell");
    door.game.send(door.interact);
    CHECK(door.ticks_until_event(120) == 30);
    CHECK(door.state(bell) == "quiet");
    door.game.tick();
    CHECK(door.state(bell) == "striking");
    CHECK(door.ticks_until_event(120) == 14);
    CHECK(door.game.emitted().front().entity == bell);
    CHECK(door.game.emitted().front().event == door.rang);
}

TEST_CASE("a rule reaches only entities of its type") {
    runtime::Game game(thing("{ a = { on = { ['t:go'] = 'b' } }, b = {} }",
                             "register.entity('t:twin', { components = {}, "
                             "machine = 't:m' }) "
                             "register.rule('t:r', { on = 't:start', "
                             "send = 't:go', to = 't:twin' })"),
                       2);
    const ecs::Entity first = game.spawn(0);
    const ecs::Entity twin = game.spawn(1);
    game.send(named(game.content(), "t:start"));
    game.tick();
    CHECK(game.state(twin) == "a"); // not before the next tick
    game.tick();
    CHECK(game.state(twin) == "b");
    CHECK(game.state(first) == "a");
}

TEST_CASE("the same event emitted twice in a tick reaches the rules once") {
    // each delivery of t:go steps the counter once
    runtime::Game game(
        thing("{ a = { on = { ['t:fire'] = 'b' } }, "
              "b = { emit = 't:out' } }",
              "register.machine('t:count', { initial = 's0', states = { "
              "s0 = { on = { ['t:go'] = 's1' } }, "
              "s1 = { on = { ['t:go'] = 's2' } }, s2 = {} } }) "
              "register.entity('t:counter', { components = {}, "
              "machine = 't:count' }) "
              "register.rule('t:r', { on = 't:out', send = 't:go', "
              "to = 't:counter' })"),
        3);
    game.spawn(0);
    game.spawn(0);
    const ecs::Entity counter = game.spawn(1);
    game.send(named(game.content(), "t:fire"));
    game.tick();
    CHECK(game.emitted().size() == 2); // one per emitting entity
    game.tick();
    game.tick();
    CHECK(game.state(counter) == "s1");
}

TEST_CASE("entities and rules that feed each other advance once per tick") {
    runtime::Game game(
        thing("{ a = { emit = 't:a', on = { ['t:go'] = 'b' } }, "
              "b = { emit = 't:b', on = { ['t:go'] = 'a' } } }",
              "register.rule('t:ra', { on = 't:a', send = 't:go', "
              "to = 't:thing' }) "
              "register.rule('t:rb', { on = 't:b', send = 't:go', "
              "to = 't:thing' })"),
        1);
    const ecs::Entity entity = game.spawn(0);
    game.send(named(game.content(), "t:go"));
    CHECK(game.state(entity) == "b");
    for (int i = 0; i < 10; ++i) {
        game.tick();
        CHECK(game.emitted().size() == 1);
    }
}

TEST_CASE("rules and systems run in registration order") {
    const std::string states = "{ a = { on = { ['t:x'] = 'b', "
                               "['t:y'] = 'c' } }, b = {}, c = {} }";
    const std::string x = "register.rule('t:x', { on = 't:go', send = 't:x', "
                          "to = 't:thing' }) ";
    const std::string y = "register.rule('t:y', { on = 't:go', send = 't:y', "
                          "to = 't:thing' }) ";
    for (const bool x_first : {true, false}) {
        runtime::Game game(thing(states, x_first ? x + y : y + x), 1);
        const ecs::Entity entity = game.spawn(0);
        game.send(named(game.content(), "t:go"));
        game.tick();
        game.tick();
        CHECK(game.state(entity) == (x_first ? "b" : "c"));
    }

    const std::string header =
        "register.component('t:c', { n = 0, ten = 10, twenty = 20, "
        "fast = 6000 }) "
        "register.entity('t:e', { components = { ['t:c'] = {} } }) ";
    const auto system = [](const char *name, const char *to) {
        return std::string("register.system('t:") + name +
               "', { with = { c = 't:c' }, run = behavior.move { "
               "value = 'c.n', to = 'c." +
               to + "', speed = 'c.fast' } }) ";
    };
    const std::string ten = system("ten", "ten");
    const std::string twenty = system("twenty", "twenty");
    for (const bool ten_first : {true, false}) {
        runtime::Game game(
            script::load_script(header +
                                (ten_first ? ten + twenty : twenty + ten)),
            1);
        const ecs::Entity entity = game.spawn(0);
        game.tick();
        // fields are sorted by name: fast, n, ten, twenty
        CHECK(game.world().value(entity, 0, 1) == (ten_first ? 20.0f : 10.0f));
    }
}

TEST_CASE("ticks and events do not allocate, even after growth") {
    Door door(2);
    std::vector<ecs::Entity> others;
    for (int i = 0; i < 4; ++i) {
        others.push_back(door.spawn("base:door"));
    }
    door.spawn("base:bell");

    const long before = allocations;
    std::size_t events = 0;
    door.game.send(door.interact);
    for (int i = 0; i < 60; ++i) {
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
        door.spawn("base:door");
    }
    const long after = allocations;

    // five doors opened and one bell rang
    CHECK(events == 6);
    CHECK(after == before);
}
