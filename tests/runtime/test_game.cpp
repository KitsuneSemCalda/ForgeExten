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
// nothrow too, so that whatever a library allocates matches the delete below
void *operator new(std::size_t size, const std::nothrow_t &) noexcept {
    ++allocations;
    return std::malloc(size > 0 ? size : 1);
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

namespace {

content::EventId event_named(runtime::Game &game, const std::string &name) {
    for (content::EventId i = 0; i < game.content().events.size(); ++i) {
        if (game.content().events[i] == name) {
            return i;
        }
    }
    FAIL("unknown event ", name);
    return 0;
}

} // namespace

TEST_CASE("a rule answers an emitted event in the same tick") {
    Door door;
    const ecs::Entity bell = door.spawn("base:bell");
    door.game.send(door.interact);
    CHECK(door.state(bell) == "quiet");
    CHECK(door.ticks_until_event(120) == 30);
    // told on the tick the door opened; it starts to move on the next one
    CHECK(door.state(bell) == "striking");
    CHECK(door.ticks_until_event(120) == 15);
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
    CHECK(game.state(twin) == "a"); // from outside: not before a tick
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

TEST_CASE(
    "entities and rules that feed each other stop at a repeat each tick") {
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
    game.tick();
    const long before = allocations;
    for (int i = 0; i < 100; ++i) {
        game.tick();
        // to a and back to b, and the repeated t:b waits for the next tick
        CHECK(game.state(entity) == "b");
        CHECK(game.emitted().size() == 2);
    }
    const long after = allocations;
    CHECK(after == before);
}

TEST_CASE("a repeated event reaches the rules next tick, with its value") {
    runtime::Game game(script::load_script(R"(
        register.component('t:v', { kept = 0, small = 3, big = 7 })
        register.machine('t:send', { with = { v = 't:v' }, initial = 'a',
            states = {
                a = { on = { ['t:go'] = 'b' } },
                b = { emit = { name = 't:hit', carry = 'v.small' },
                      on = { ['t:again'] = 'c' } },
                c = { emit = { name = 't:hit', carry = 'v.big' } } } })
        register.machine('t:hear', { with = { v = 't:v' }, initial = 'a',
            states = {
                a = { on = { ['t:heard'] = { to = 'b', store = 'v.kept' } } },
                b = { on = { ['t:heard'] = { to = 'a', store = 'v.kept' } } } } })
        register.entity('t:sender', { components = { ['t:v'] = {} },
            machine = 't:send' })
        register.entity('t:ear', { components = { ['t:v'] = {} },
            machine = 't:hear' })
        register.rule('t:r1', { on = 't:hit', send = 't:heard', to = 't:ear' })
        register.rule('t:r2', { on = 't:hit', send = 't:again', to = 't:sender' })
    )"),
                       2);
    const ecs::Entity sender = game.spawn(0);
    const ecs::Entity ear = game.spawn(1);
    game.send(event_named(game, "t:go"), sender);
    game.tick();
    CHECK(game.state(sender) == "c");
    // fields are sorted by name: big, kept, small
    CHECK(game.world().value(ear, 0, 1) == 3.0f);
    game.tick();
    CHECK(game.world().value(ear, 0, 1) == 7.0f);
    CHECK(game.state(ear) == "a");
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

TEST_CASE("a rule spawns one entity at the end of the tick, even when two "
          "emit") {
    runtime::Game game(
        thing("{ a = { on = { ['t:fire'] = 'b' } }, "
              "b = { emit = 't:out' } }",
              "register.entity('t:child', { components = {} }) "
              "register.rule('t:r', { on = 't:out', spawn = 't:child' })"),
        2);
    game.spawn(0);
    game.spawn(0);
    game.send(named(game.content(), "t:fire"));
    CHECK(game.spawned().empty());
    game.tick();
    REQUIRE(game.spawned().size() == 1);
    CHECK(game.name(game.spawned().front()) == "t:child");
    CHECK_FALSE(game.named(game.spawned().front()));
    game.tick();
    CHECK(game.spawned().empty());
}

TEST_CASE("a destroy state announces itself and the entity is gone") {
    runtime::Game game(
        thing("{ a = { on = { ['t:die'] = 'b' } }, "
              "b = { emit = 't:gone', destroy = true } }",
              "register.entity('t:heir', { components = {} }) "
              "register.rule('t:r', { on = 't:gone', spawn = 't:heir' })"),
        2);
    const ecs::Entity entity = game.spawn(0);
    game.send(named(game.content(), "t:die"));
    CHECK(game.world().alive(entity)); // not before the end of the tick
    game.tick();
    CHECK_FALSE(game.world().alive(entity));
    CHECK(game.destroyed() == std::vector<ecs::Entity>{entity});
    CHECK(game.emitted().size() == 1);
    CHECK(game.name(entity) == "t:thing");
    CHECK(game.spawned().size() == 1); // the rule heard it
}

TEST_CASE("a rule adds a scene to the world, and its events count from there") {
    runtime::Game game(
        thing("{ a = { on = { ['t:go'] = 'b' } }, b = {} }",
              "register.scene('t:first', { entities = { { name = 'old', "
              "type = 't:thing' } }, events = { { tick = 2, "
              "name = 't:more' } } }) "
              "register.scene('t:next', { entities = { { name = 'new', "
              "type = 't:thing' } }, events = { { tick = 1, name = 't:go', "
              "target = 'new' } } }) "
              "register.rule('t:r', { on = 't:more', scene = 't:next' })"),
        1);
    game.load(0);
    const ecs::Entity old = game.spawned().front();
    CHECK(game.name(old) == "old");
    CHECK(game.named(old));

    for (int i = 0; i < 3; ++i) {
        game.tick(); // ticks 0, 1, 2: the event is sent on tick 2
    }
    REQUIRE(game.sent().size() == 1); // and the rule answers on it
    REQUIRE(game.spawned().size() == 1);
    const ecs::Entity added = game.spawned().front();
    CHECK(game.name(added) == "new");
    CHECK(game.world().alive(old));
    CHECK(game.now() == 3);

    game.tick(); // tick 3
    CHECK(game.state(added) == "a");
    game.tick(); // tick 4: one tick after the scene entered
    CHECK(game.state(added) == "b");
    CHECK(game.state(old) == "a");

    game.load(1); // entering again adds again, without the name
    CHECK_FALSE(game.named(game.spawned().back()));
}

TEST_CASE("a late world catches up only a bounded number of steps") {
    using namespace std::chrono_literals;
    const std::chrono::steady_clock::time_point start{};
    const auto next = runtime::next_step(start, start);
    CHECK(next > start + 16ms);
    CHECK(next < start + 17ms);
    CHECK(runtime::next_step(start, start + 200ms) == next);
    CHECK(runtime::next_step(start, start + 10s) == start + 10s);
}

TEST_CASE("a tick is told as the time the world has run") {
    CHECK(runtime::world_time(0).minutes == 0);
    CHECK(runtime::world_time(59).seconds == 0);
    CHECK(runtime::world_time(1621).seconds == 27);
    CHECK(runtime::world_time(3600).minutes == 1);
    CHECK(runtime::world_time(3600).seconds == 0);
    // minutes keep counting, the world has no end
    CHECK(runtime::world_time(75 * 3600 + 180).minutes == 75);
    CHECK(runtime::world_time(75 * 3600 + 180).seconds == 3);
}

TEST_CASE("every entity tells what it is doing, tick by tick") {
    runtime::Game game(script::load_script(R"(
        register.component('t:v', { done = 0, there = 1, pace = 15, name = '' })
        register.machine('t:walk', { with = { v = 't:v' }, initial = 'going',
            states = {
                going = { run = behavior.move { value = 'v.done',
                    to = 'v.there', speed = 'v.pace' }, done = 'arrived' },
                arrived = {} } })
        register.entity('t:ana', {
            components = { ['t:v'] = { name = 'Ana' } }, machine = 't:walk' })
        register.activity('t:walk', 'going', '{name} walks ({done%}%).')
    )"),
                       2);
    game.spawn(0);
    std::vector<runtime::Doing> doing;
    doing.reserve(2);
    const auto told = [&] {
        game.doing(doing);
        std::string all;
        for (const runtime::Doing &one : doing) {
            fmt::memory_buffer line;
            game.describe(one, line);
            all.append(line.data(), line.size());
        }
        return all;
    };
    game.tick();
    CHECK(told() == "Ana walks (25%).");
    game.tick();
    CHECK(told() == "Ana walks (50%).");
    game.tick();
    const long before = allocations;
    game.doing(doing);
    const long after = allocations;
    CHECK(after == before);
    game.tick();
    CHECK(told().empty()); // a state without a sentence says nothing
}

TEST_CASE("an event line stands for what its entity was doing that tick") {
    runtime::Game game(script::load_script(R"(
        register.machine('t:m', { initial = 'a', states = {
            a = { on = { ['t:go'] = 'b' } },
            b = { emit = 't:went', on = { ['t:go'] = 'c' } },
            c = { emit = 't:hush' } } })
        register.entity('t:e', { components = {}, machine = 't:m' })
        register.message('t:went', 'went')
        register.message('t:hush', '')
        register.activity('t:m', 'b', 'there')
        register.activity('t:m', 'c', 'quiet')
    )"),
                       2);
    const ecs::Entity entity = game.spawn(0);
    std::vector<runtime::Doing> doing;
    doing.reserve(2);
    game.send(event_named(game, "t:go"), entity);
    game.tick();
    game.doing(doing);
    CHECK(doing.empty()); // "went" was said
    game.tick();
    game.doing(doing);
    CHECK(doing.size() == 1); // "there"
    game.send(event_named(game, "t:go"), entity);
    game.tick();
    game.doing(doing);
    CHECK(doing.size() == 1); // a hidden event says nothing, so "quiet" does
}

TEST_CASE("a calendar tells the date of a tick in the content's words") {
    const auto date = [](std::uint64_t tick, const std::string &extra) {
        const content::Content content = script::load_script(
            "register.calendar('t:years', { ticks_per_day = 24, "
            "days_per_year = 365" +
            extra + " })");
        REQUIRE(content.calendar.has_value());
        fmt::memory_buffer out;
        runtime::write_date(*content.calendar, tick, out);
        return std::string(out.data(), out.size());
    };
    CHECK(date(0, "") == "year 1, day 1, 00h");
    CHECK(date(675, "") == "year 1, day 29, 03h");
    CHECK(date(24 * 365, "") == "year 2, day 1, 00h");
    CHECK(date(675, ", text = 'dia {day} do ano {year}'") == "dia 29 do ano 1");
    // the hour is a 24th of a day, however many ticks that is
    const content::Content fine = script::load_script(
        "register.calendar('t:c', { ticks_per_day = 48, days_per_year = 2 })");
    fmt::memory_buffer out;
    runtime::write_date(*fine.calendar, 48 * 2 + 30, out);
    CHECK(std::string(out.data(), out.size()) == "year 2, day 1, 15h");
}

TEST_CASE("creating and destroying within capacity does not allocate") {
    // each entity lives one tick and its end creates the next one
    runtime::Game game(script::load_script(R"(
        register.component("t:c", { n = 1 })
        register.machine("t:m", { initial = "a", states = {
            a = { on = { ["t:never"] = "a" }, run = behavior.move {
                value = "c.n", to = "c.n", speed = "c.n" }, done = "b" },
            b = { emit = "t:gone", destroy = true },
        }, with = { c = "t:c" } })
        register.entity("t:e", { components = { ["t:c"] = { n = 1 } },
            machine = "t:m" })
        register.rule("t:again", { on = "t:gone", spawn = "t:e" })
    )"),
                       4);
    game.spawn(0);
    const long before = allocations;
    int born = 0;
    for (int i = 0; i < 1000; ++i) {
        game.tick();
        born += static_cast<int>(game.spawned().size());
    }
    const long after = allocations;
    CHECK(born > 400);
    CHECK(after == before);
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

namespace {

// A counter that climbs by one a tick, in a machine with conditions.
content::Content counter(const std::string &states, int start = 0) {
    return script::load_script(
        "register.component('t:v', { n = " + std::to_string(start) +
        ", two = 2, five = 5, far = 100, rate = 60 })"
        "register.machine('t:m', { with = { v = 't:v' }, initial = 'a', "
        "states = " +
        states +
        " }) register.entity('t:e', { components = { ['t:v'] = {} }, "
        "machine = 't:m' })");
}

const std::string climb =
    "run = behavior.move { value = 'v.n', to = 'v.far', speed = 'v.rate' }";

} // namespace

TEST_CASE("a condition is checked before run, and its bound is inclusive") {
    runtime::Game game(
        counter("{ a = { " + climb +
                ", when = { { value = 'v.n', at_least = 'v.two', to = 'b' } } "
                "}, b = {} }"),
        4);
    const ecs::Entity entity = game.spawn(0);
    game.tick();
    game.tick(); // n reaches 2 after the conditions were looked at
    CHECK(game.state(entity) == "a");
    game.tick();
    CHECK(game.state(entity) == "b");
    CHECK(game.world().value(entity, 0, 2) == 2.0f); // n: run did not happen
}

TEST_CASE("the first condition that holds wins, and a chain runs at once") {
    runtime::Game game(
        counter("{ a = { when = { "
                "{ value = 'v.n', at_least = 'v.five', to = 'c' }, "
                "{ value = 'v.n', at_most = 'v.two', to = 'b' }, "
                "{ value = 'v.n', at_most = 'v.five', to = 'c' } } }, "
                "b = { emit = 't:b', when = { "
                "{ value = 'v.n', at_most = 'v.two', to = 'c' } } }, "
                "c = {} }",
                2),
        4);
    const ecs::Entity entity = game.spawn(0);
    game.tick();
    CHECK(game.state(entity) == "c");
    REQUIRE(game.emitted().size() == 1); // by way of b, not straight to c
    CHECK(game.content().events[game.emitted().front().event] == "t:b");
}

TEST_CASE("conditions that lead to each other do not allocate or run away") {
    runtime::Game game(
        counter("{ a = { emit = 't:a', when = { "
                "{ value = 'v.n', at_most = 'v.two', to = 'b' } } }, "
                "b = { emit = 't:b', when = { "
                "{ value = 'v.n', at_most = 'v.two', to = 'a' } } } }"),
        4);
    const ecs::Entity entity = game.spawn(0);
    game.tick();
    const long before = allocations;
    for (int i = 0; i < 100; ++i) {
        game.tick();
    }
    const long after = allocations;
    CHECK(after == before);
    CHECK(game.emitted().size() == 2);
    // as many states as the machine has: to b, back to a, and stop
    CHECK(game.state(entity) == "a");
}

namespace {

// Two senders that carry their `n` to one listener, which keeps it.
const char *const carrying = R"lua(
register.component('t:v', { kept = 0, n = 0, name = '', ok = true })
register.machine('t:send', { with = { v = 't:v' }, initial = 'a', states = {
    a = { on = { ['t:go'] = 'b' } },
    b = { emit = { name = 't:hit', carry = 'v.n' } } } })
register.machine('t:hear', { with = { v = 't:v' }, initial = 'a', states = {
    a = { on = { ['t:heard'] = { to = 'b', store = 'v.kept' } } },
    b = { emit = 't:got' } } })
register.entity('t:weak', { components = { ['t:v'] = { n = 3 } },
    machine = 't:send' })
register.entity('t:strong', { components = { ['t:v'] = { n = 7.9 } },
    machine = 't:send' })
register.entity('t:ear', { components = { ['t:v'] = { kept = -1 } },
    machine = 't:hear' })
register.rule('t:r', { on = 't:hit', send = 't:heard', to = 't:ear' })
)lua";

} // namespace

TEST_CASE("an event carries a number, the largest of those in a tick") {
    runtime::Game game(script::load_script(carrying), 8);
    game.spawn(1); // strong first, so that order does not decide
    game.spawn(0);
    const ecs::Entity ear = game.spawn(2);
    game.send(event_named(game, "t:go"));
    game.tick();
    const long before = allocations;
    game.tick(); // the rule delivers
    const long after = allocations;
    CHECK(after == before);
    CHECK(game.state(ear) == "b");
    CHECK(game.world().value(ear, 0, 0) == 7.9f); // kept
}

TEST_CASE("an event from outside carries nothing, so the field stays") {
    runtime::Game game(script::load_script(carrying), 4);
    const ecs::Entity ear = game.spawn(2);
    game.send(event_named(game, "t:heard"), ear);
    CHECK(game.state(ear) == "b");
    CHECK(game.world().value(ear, 0, 0) == -1.0f);
}

TEST_CASE("a message is filled from the entity, even one that is gone") {
    runtime::Game game(
        script::load_script(
            std::string(carrying) +
            "register.machine('t:life', { initial = 'a', states = { "
            "a = { on = { ['t:die'] = 'b' } }, "
            "b = { emit = 't:died', destroy = true } } }) "
            "register.entity('t:man', { components = { ['t:v'] = "
            "{ name = 'Ana', n = 47.9 } }, machine = 't:life' }) "
            "register.message('t:died', '{name}, {n} ({ok}).')"),
        4);
    const ecs::Entity man = game.spawn(3);
    game.send(event_named(game, "t:die"));
    game.tick();
    fmt::memory_buffer line;
    CHECK_FALSE(game.world().has(man, 0));
    REQUIRE(game.emitted().size() == 1);
    REQUIRE(game.describe(game.emitted().front(), line));
    CHECK(std::string(line.data(), line.size()) == "Ana, 47 (true).");
}

namespace {

// A purse, a price and a magazine, in a machine whose states change them.
// Fields are sorted by name: ammo 0, cap 1, coins 2, price 3.
content::Content effects(const std::string &states) {
    return script::load_script(
        "register.component('t:p', { coins = 10, price = -3, cap = 8, "
        "ammo = 0 })"
        "register.machine('t:m', { with = { p = 't:p' }, initial = 'a', "
        "states = " +
        states +
        " }) register.entity('t:e', { components = { ['t:p'] = {} }, "
        "machine = 't:m' })");
}

constexpr std::uint32_t ammo = 0;
constexpr std::uint32_t coins = 2;

const std::string pay =
    "run = behavior.add { value = 'p.coins', by = 'p.price' }";

} // namespace

TEST_CASE("add changes a value once and done is followed in the same tick") {
    runtime::Game game(effects("{ a = { " + pay + ", done = 'b' }, b = {} }"),
                       4);
    const ecs::Entity entity = game.spawn(0);
    game.tick();
    CHECK(game.state(entity) == "b");
    CHECK(game.world().value(entity, 0, coins) == 7.0f); // the price is -3
    game.tick();
    CHECK(game.world().value(entity, 0, coins) == 7.0f);
}

TEST_CASE("set copies one field into another") {
    runtime::Game game(
        effects("{ a = { run = behavior.set { value = 'p.ammo', to = 'p.cap' "
                "}, done = 'b' }, b = {} }"),
        4);
    const ecs::Entity entity = game.spawn(0);
    game.tick();
    CHECK(game.state(entity) == "b");
    CHECK(game.world().value(entity, 0, ammo) == 8.0f);
}

TEST_CASE("each set or add costs its state and a tick") {
    runtime::Game game(effects("{ a = { " + pay + ", done = 'b' }, b = { " +
                               pay + ", done = 'c' }, c = {} }"),
                       4);
    const ecs::Entity entity = game.spawn(0);
    game.tick();
    CHECK(game.state(entity) == "b");
    CHECK(game.world().value(entity, 0, coins) == 7.0f);
    game.tick();
    CHECK(game.state(entity) == "c");
    CHECK(game.world().value(entity, 0, coins) == 4.0f);
}

TEST_CASE("a condition that holds on entry skips the set or add of the state") {
    runtime::Game game(
        effects("{ a = { " + pay + ", done = 'b' }, b = { " + pay +
                ", done = 'd', when = { { value = 'p.coins', at_most = "
                "'p.cap', to = 'c' } } }, c = {}, d = {} }"),
        4);
    const ecs::Entity entity = game.spawn(0);
    game.tick();
    CHECK(game.state(entity) == "c"); // 7 is at most 8 as b is entered
    CHECK(game.world().value(entity, 0, coins) == 7.0f); // b did not pay
}

TEST_CASE("states that set and add in a loop do not allocate") {
    runtime::Game game(effects("{ a = { " + pay + ", done = 'b' }, b = { " +
                               pay + ", done = 'a' } }"),
                       4);
    const ecs::Entity entity = game.spawn(0);
    game.tick();
    const long before = allocations;
    for (int i = 0; i < 100; ++i) {
        game.tick();
    }
    const long after = allocations;
    CHECK(after == before);
    CHECK(game.world().value(entity, 0, coins) == 10.0f - 3.0f * 101.0f);
}

TEST_CASE("rules that reach one entity do not allocate in the loop") {
    const std::string script = R"(
register.component("t:aim", { target = 0, gen = 0, tick = 0, one = 1 })
register.component("t:hp", { left = 3 })
register.machine("t:hero_logic", {
    with = { aim = "t:aim" },
    initial = "a",
    states = {
        a = { emit = { name = "t:swung", carry = "aim.target", carry2 = "aim.gen" },
              run = behavior.add { value = "aim.tick", by = "aim.one" }, done = "b" },
        b = { run = behavior.add { value = "aim.tick", by = "aim.one" }, done = "a" },
    },
})
register.machine("t:wolf_logic", {
    initial = "idle",
    states = { idle = { on = { ["t:struck"] = "hurt" } }, hurt = { on = { ["t:struck"] = "idle" } } },
})
register.machine("t:hen_logic", {
    initial = "a",
    states = { a = { emit = "t:laid", on = { ["t:pong"] = "b" } }, b = { emit = "t:laid", on = { ["t:pong"] = "a" } } },
})
register.entity("t:hero", { components = { ["engine:self"] = {}, ["t:aim"] = {} }, machine = "t:hero_logic" })
register.entity("t:wolf", { components = { ["engine:self"] = {}, ["engine:position"] = {} }, machine = "t:wolf_logic" })
register.entity("t:hen", { components = { ["engine:position"] = {} }, machine = "t:hen_logic" })
register.entity("t:egg", { components = { ["engine:position"] = {} } })
register.rule("t:hit", { on = "t:swung", send = "t:struck", to = "carried" })
register.rule("t:answer", { on = "t:laid", send = "t:pong", to = "emitter" })
register.scene("t:field", { entities = {
    { name = "hero", type = "t:hero" }, { name = "wolf", type = "t:wolf" }, { name = "hen", type = "t:hen" } } })
)";
    runtime::Game game(script::load_script(script), 8);
    game.load(0);
    const ecs::Entity hero = game.spawned()[0];
    const ecs::Entity wolf = game.spawned()[1];
    const auto self =
        find_named(game.content().components, "engine:self").value();
    const auto aim = find_named(game.content().components, "t:aim").value();
    // fields have no order of their own: find the one by its name
    const auto target =
        find_named(game.content().components[aim].fields, "target").value();
    const auto gen =
        find_named(game.content().components[aim].fields, "gen").value();
    game.world().value(hero, aim, target) = game.world().value(wolf, self, 0);
    game.world().value(hero, aim, gen) = game.world().value(wolf, self, 1);
    game.tick();
    const long before = allocations;
    bool hurt = false;
    bool idle = false;
    for (int i = 0; i < 200; ++i) {
        game.tick();
        hurt = hurt || game.state(wolf) == "hurt";
        idle = idle || game.state(wolf) == "idle";
    }
    CHECK(allocations == before);
    CHECK(hurt); // every swing reached the wolf, and nobody else
    CHECK(idle);
}

TEST_CASE("step adds its rate each tick and is never done") {
    // coins move by price * cap per second: -3 * 8 = -24 a second
    runtime::Game game(
        effects("{ a = { run = behavior.step { value = 'p.coins', by = "
                "'p.price', speed = 'p.cap' }, done = 'b' }, b = {} }"),
        4);
    const ecs::Entity entity = game.spawn(0);
    for (int i = 1; i <= 120; ++i) {
        game.tick();
        CHECK(game.state(entity) == "a");
        CHECK(game.world().value(entity, 0, coins) ==
              doctest::Approx(10.0f - 0.4f * static_cast<float>(i)));
    }
}

TEST_CASE("a state that steps needs no done, and an event ends it") {
    runtime::Game game(
        script::load_script(
            "register.component('t:p', { coins = 10, price = -3, cap = 8 })"
            "register.machine('t:m', { with = { p = 't:p' }, initial = 'a', "
            "states = { a = { run = behavior.step { value = 'p.coins', by = "
            "'p.price', speed = 'p.cap' }, on = { ['t:stop'] = 'b' } }, "
            "b = {} } })"
            "register.entity('t:e', { components = { ['t:p'] = {} }, "
            "machine = 't:m' })"),
        4);
    const ecs::Entity entity = game.spawn(0);
    const auto stop = [&] {
        for (content::EventId i = 0; i < game.content().events.size(); ++i) {
            if (game.content().events[i] == "t:stop") {
                return i;
            }
        }
        return content::EventId{0};
    }();
    const auto coins_field =
        find_named(game.content().components[0].fields, "coins").value();
    game.tick();
    game.tick();
    game.send(stop, entity);
    const float stopped = game.world().value(entity, 0, coins_field);
    game.tick();
    CHECK(game.state(entity) == "b");
    CHECK(game.world().value(entity, 0, coins_field) == stopped);
}

TEST_CASE("a system can step") {
    runtime::Game game(
        script::load_script(
            "register.component('t:p', { coins = 0, one = 1, cap = 60 })"
            "register.system('t:s', { with = { p = 't:p' }, run = "
            "behavior.step { value = 'p.coins', by = 'p.one', speed = "
            "'p.cap' } })"
            "register.machine('t:m', { with = { p = 't:p' }, initial = 'a', "
            "states = { a = {} } })"
            "register.entity('t:e', { components = { ['t:p'] = {} }, "
            "machine = 't:m' })"),
        4);
    const ecs::Entity entity = game.spawn(0);
    const auto coins_field =
        find_named(game.content().components[0].fields, "coins").value();
    for (int i = 0; i < 30; ++i) {
        game.tick();
    }
    CHECK(game.world().value(entity, 0, coins_field) ==
          doctest::Approx(30.0f)); // 60 a second, 1 per tick
}

TEST_CASE("bodies, contacts and pushing do not allocate in the loop") {
    const std::string script = R"(
register.machine("t:m", { initial = "a", states = {
    a = { on = { ["t:touched"] = "b" } }, b = { on = { ["t:touched"] = "a" } } } })
register.entity("t:wolf", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1 } },
    machine = "t:m",
})
register.entity("t:crate", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1, solid = 1 } },
})
register.contact("t:bump", { a = "t:wolf", b = "t:wolf", event = "t:touched" })
register.scene("t:s", { entities = {
    { name = "a", type = "t:wolf" },
    { name = "b", type = "t:wolf", values = { ["engine:position"] = { x = 0.5 } } },
    { name = "c", type = "t:crate", values = { ["engine:position"] = { x = 9 } } },
    { name = "d", type = "t:crate", values = { ["engine:position"] = { x = 9.5 } } },
} })
)";
    runtime::Game game(script::load_script(script), 8);
    game.load(0);
    game.tick();
    const long before = allocations;
    for (int i = 0; i < 200; ++i) {
        game.tick();
        CHECK(game.touches().size() == 1);
    }
    CHECK(allocations == before);
}
