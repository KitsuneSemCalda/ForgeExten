#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "script/script.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace forgeexten;

// Entities with values of their own, and rules that reach one entity: ADR 0027.

namespace {

content::EventId event_of(const runtime::Game &game, const std::string &name) {
    const auto &events = game.content().events;
    const auto found = std::ranges::find(events, name);
    REQUIRE(found != events.end());
    return static_cast<content::EventId>(found - events.begin());
}

// A hero that swings at whoever its aim names, and wolves that get hurt.
const std::string arena = R"(
register.component("t:aim", { target = 0, gen = 0 })
register.component("t:hp", { left = 3 })
register.component("t:place", { speed = 1 })

register.machine("t:hero_logic", {
    with = { aim = "t:aim" },
    initial = "ready",
    states = {
        ready = { on = { ["t:go"] = "swing" } },
        swing = { emit = { name = "t:swung", carry = "aim.target", carry2 = "aim.gen" } },
    },
})
register.machine("t:wolf_logic", {
    with = { hp = "t:hp" },
    initial = "idle",
    states = {
        idle = { on = { ["t:struck"] = "hurt" } },
        hurt = {},
    },
})
register.entity("t:hero", {
    components = { ["engine:self"] = {}, ["t:aim"] = {} },
    machine = "t:hero_logic",
})
register.entity("t:wolf", {
    components = { ["engine:self"] = {}, ["t:hp"] = {}, ["engine:position"] = {} },
    machine = "t:wolf_logic",
})
register.rule("t:hit", { on = "t:swung", send = "t:struck", to = "carried" })
register.scene("t:field", { entities = {
    { name = "hero", type = "t:hero" },
    { name = "hero2", type = "t:hero" },
    { name = "w1", type = "t:wolf", values = { ["engine:position"] = { x = 12, z = 4 } } },
    { name = "w2", type = "t:wolf", values = { ["t:hp"] = { left = 9 } } },
} })
)";

struct Arena {
    runtime::Game game;
    ecs::ComponentId self, aim, hp, position;
    std::size_t target_field, gen_field; // fields have no order of their own
    ecs::Entity hero, hero2, w1, w2;
    content::EventId go;

    explicit Arena(const std::string &script = arena)
        : game(script::load_script(script), 16) {
        const auto &components = game.content().components;
        self = content::find_named(components, "engine:self").value();
        aim = content::find_named(components, "t:aim").value();
        hp = content::find_named(components, "t:hp").value();
        target_field =
            content::find_named(components[aim].fields, "target").value();
        gen_field = content::find_named(components[aim].fields, "gen").value();
        position = content::find_named(components, "engine:position").value();
        go = event_of(game, "t:go");
        game.load(0);
        const auto &made = game.spawned();
        REQUIRE(made.size() == 4);
        hero = made[0];
        hero2 = made[1];
        w1 = made[2];
        w2 = made[3];
    }

    float id_of(ecs::Entity entity) {
        return game.world().value(entity, self, 0);
    }
    // engine:self has the fields id and gen, in that order
    float gen_of(ecs::Entity entity) {
        return game.world().value(entity, self, 1);
    }
    void aim_at(ecs::Entity who, ecs::Entity target) {
        aim_raw(who, id_of(target), gen_of(target));
    }
    float aim_id(ecs::Entity who) {
        return game.world().value(who, aim, target_field);
    }
    float aim_gen(ecs::Entity who) {
        return game.world().value(who, aim, gen_field);
    }
    void aim_raw(ecs::Entity who, float id, float gen) {
        game.world().value(who, aim, target_field) = id;
        game.world().value(who, aim, gen_field) = gen;
    }
};

std::string error_of(const std::string &script) {
    try {
        script::load_script(script);
    } catch (const std::exception &error) {
        return error.what();
    }
    return "";
}

bool failed_with(const std::string &script, const std::string &text) {
    const std::string error = error_of(script);
    CAPTURE(error);
    return error.find(text) != std::string::npos;
}

} // namespace

TEST_CASE(
    "a scene entity has the values it is given and its type's for the rest") {
    Arena arena_;
    auto &world = arena_.game.world();
    CHECK(world.value(arena_.w1, arena_.position, 0) == 12.0f);
    CHECK(world.value(arena_.w1, arena_.position, 2) == 4.0f);
    CHECK(world.value(arena_.w2, arena_.position, 0) == 0.0f);
    CHECK(world.value(arena_.w1, arena_.hp, 0) == 3.0f);
    CHECK(world.value(arena_.w2, arena_.hp, 0) == 9.0f);
}

TEST_CASE("every entity with engine:self knows its own index") {
    Arena arena_;
    CHECK(arena_.id_of(arena_.hero) == static_cast<float>(arena_.hero.index));
    CHECK(arena_.id_of(arena_.w2) == static_cast<float>(arena_.w2.index));
    CHECK(arena_.id_of(arena_.w1) != arena_.id_of(arena_.w2));
    // an entity made by a rule has one too
    const ecs::Entity made = arena_.game.spawn(
        content::find_named(arena_.game.content().entities, "t:wolf").value());
    CHECK(arena_.id_of(made) == static_cast<float>(made.index));
}

TEST_CASE("an event that carries an id reaches that entity and no other") {
    Arena a;
    a.aim_at(a.hero, a.w2);
    a.game.send(a.go, a.hero);
    a.game.tick();
    CHECK(a.game.state(a.w2) == "hurt");
    CHECK(a.game.state(a.w1) == "idle");
    CHECK(a.game.state(a.hero) == "swing");
}

TEST_CASE("two entities that emit the same event in one tick each reach their "
          "own target") {
    Arena a;
    a.aim_at(a.hero, a.w1);
    a.aim_at(a.hero2, a.w2);
    a.game.send(a.go, a.hero);
    a.game.send(a.go, a.hero2);
    a.game.tick();
    CHECK(a.game.state(a.w1) == "hurt");
    CHECK(a.game.state(a.w2) == "hurt");
}

TEST_CASE("an id that names nobody reaches nobody") {
    const float values[] = {-1.0f,
                            0.5f,
                            1.0e9f,
                            16777216.0f,
                            std::numeric_limits<float>::infinity(),
                            std::numeric_limits<float>::quiet_NaN(),
                            1000.0f}; // below capacity, never created
    for (const float value : values) {
        CAPTURE(value);
        Arena a;
        a.aim_raw(a.hero, value, 1.0f);
        a.game.send(a.go, a.hero);
        a.game.tick();
        CHECK(a.game.state(a.w1) == "idle");
        CHECK(a.game.state(a.w2) == "idle");
    }
}

TEST_CASE("an id left by a destroyed entity reaches nobody, not even the new "
          "owner of its index") {
    Arena a;
    a.aim_at(a.hero, a.w1); // the id and the generation of the wolf
    REQUIRE(a.game.world().destroy(a.w1).has_value());
    a.game.send(a.go, a.hero);
    a.game.tick();
    CHECK(a.game.state(a.w2) == "idle");
    CHECK(a.game.world().find(a.w1.index) == std::nullopt);

    // the index comes back to a new wolf, which the old aim does not hit
    const ecs::Entity made = a.game.spawn(
        content::find_named(a.game.content().entities, "t:wolf").value());
    REQUIRE(made.index == a.w1.index);
    REQUIRE(a.id_of(made) == a.aim_id(a.hero));
    CHECK(a.gen_of(made) != a.aim_gen(a.hero));
    a.game.send(a.go, a.hero); // the hero is in swing: it ignores go
    a.aim_raw(a.hero, a.aim_id(a.hero), a.aim_gen(a.hero));
    a.game.tick();
    CHECK(a.game.state(made) == "idle");
}

TEST_CASE("an id with the generation of the live entity reaches it after the "
          "index is reused") {
    Arena a;
    REQUIRE(a.game.world().destroy(a.w1).has_value());
    const ecs::Entity made = a.game.spawn(
        content::find_named(a.game.content().entities, "t:wolf").value());
    REQUIRE(made.index == a.w1.index);
    a.aim_at(a.hero, made);
    a.game.send(a.go, a.hero);
    a.game.tick();
    CHECK(a.game.state(made) == "hurt");
}

TEST_CASE("an event from outside, with no emitter, does not reach by id") {
    Arena a;
    a.aim_at(a.hero, a.w2);
    // the swing is sent as if from a scene: no entity emitted it
    a.game.send(event_of(a.game, "t:swung"));
    a.game.tick();
    CHECK(a.game.state(a.w2) == "idle");
}

namespace {

const std::string echo = R"(
register.machine("t:echo_logic", {
    initial = "quiet",
    states = {
        quiet = { on = { ["t:ping"] = "pinged", ["t:pong"] = "answered" } },
        pinged = { emit = "t:ping_out", on = { ["t:pong"] = "answered" } },
        answered = {},
    },
})
register.entity("t:echo", { components = {}, machine = "t:echo_logic" })
register.rule("t:reply", { on = "t:ping_out", send = "t:pong", to = "emitter" })
register.scene("t:s", { entities = { { name = "a", type = "t:echo" }, { name = "b", type = "t:echo" } } })
)";

} // namespace

TEST_CASE("a rule can answer the entity that emitted the event, and only it") {
    runtime::Game game(script::load_script(echo), 8);
    game.load(0);
    const ecs::Entity a = game.spawned()[0];
    const ecs::Entity b = game.spawned()[1];
    const auto ping = event_of(game, "t:ping");
    game.send(ping, a); // a is in pinged and emits ping_out
    game.tick();
    CHECK(game.state(a) == "answered");
    CHECK(game.state(b) == "quiet");
}

TEST_CASE("an entity reached by its own emission takes one step a tick, not an "
          "endless chain") {
    const std::string loop = R"(
register.machine("t:loop_logic", {
    initial = "a",
    states = {
        a = { on = { ["t:go"] = "b" } },
        b = { emit = "t:x", on = { ["t:x"] = "c" } },
        c = { emit = "t:x", on = { ["t:x"] = "b" } },
    },
})
register.entity("t:looper", { components = {}, machine = "t:loop_logic" })
register.rule("t:again", { on = "t:x", send = "t:x", to = "emitter" })
register.scene("t:s", { entities = { { name = "l", type = "t:looper" } } })
)";
    runtime::Game game(script::load_script(loop), 4);
    game.load(0);
    const ecs::Entity entity = game.spawned()[0];
    game.send(event_of(game, "t:go"), entity);
    game.tick();
    CHECK(game.state(entity) == "c");
    game.tick();
    CHECK(game.state(entity) == "b");
    game.tick();
    CHECK(game.state(entity) == "c");
}

namespace {

const std::string nest = R"(
register.component("t:brood", { size = 1 })
register.machine("t:hen_logic", {
    initial = "sitting",
    states = {
        sitting = { on = { ["t:lay"] = "laid" } },
        laid = { emit = "t:laid", on = { ["t:lay"] = "laid_again" } },
        laid_again = {},
    },
})
register.machine("t:egg_logic", { initial = "whole", states = { whole = {} } })
register.entity("t:hen", {
    components = { ["engine:position"] = {} },
    machine = "t:hen_logic",
})
register.entity("t:egg", {
    components = { ["engine:position"] = {} },
    machine = "t:egg_logic",
})
register.rule("t:nests", { on = "t:laid", spawn = "t:egg", at = "emitter" })
register.scene("t:s", { entities = {
    { name = "red", type = "t:hen", values = { ["engine:position"] = { x = 1, y = 2, z = 3 } } },
    { name = "grey", type = "t:hen", values = { ["engine:position"] = { x = -7, z = 9 } } },
} })
)";

} // namespace

TEST_CASE(
    "a spawn at the emitter appears where each emitter is, one for each") {
    runtime::Game game(script::load_script(nest), 8);
    game.load(0);
    const ecs::Entity red = game.spawned()[0];
    const ecs::Entity grey = game.spawned()[1];
    const auto lay = event_of(game, "t:lay");
    const auto position =
        content::find_named(game.content().components, "engine:position")
            .value();
    game.send(lay, red);
    game.send(lay, grey);
    game.tick();
    REQUIRE(game.spawned().size() == 2);
    const ecs::Entity first = game.spawned()[0];
    const ecs::Entity second = game.spawned()[1];
    auto &world = game.world();
    CHECK(world.value(first, position, 0) == 1.0f);
    CHECK(world.value(first, position, 1) == 2.0f);
    CHECK(world.value(first, position, 2) == 3.0f);
    CHECK(world.value(second, position, 0) == -7.0f);
    CHECK(world.value(second, position, 2) == 9.0f);
}

TEST_CASE("a spawn rule without at still makes one entity however many emit") {
    std::string script = nest;
    script.replace(script.find(", at = \"emitter\""),
                   std::string(", at = \"emitter\"").size(), "");
    runtime::Game game(script::load_script(script), 8);
    game.load(0);
    const auto lay = event_of(game, "t:lay");
    game.send(lay, game.spawned()[0]);
    game.send(lay, game.spawned()[1]);
    game.tick();
    CHECK(game.spawned().size() == 1);
}

TEST_CASE("rules that reach an entity are checked at boot") {
    CHECK(failed_with(
        R"(
register.machine("t:m", { initial = "a", states = { a = { on = { ["t:go"] = "b" } }, b = { emit = "t:swung" } } })
register.entity("t:e", { components = { ["engine:self"] = {} }, machine = "t:m" })
register.rule("t:r", { on = "t:swung", send = "t:struck", to = "carried" })
)",
        "without carry2"));
    CHECK(failed_with(
        R"(
register.component("t:c", { n = 1 })
register.machine("t:m", { with = { c = "t:c" }, initial = "a", states = { a = { on = { ["t:go"] = "b" } }, b = { emit = { name = "t:swung", carry = "c.n" } } } })
register.entity("t:e", { components = { ["engine:self"] = {}, ["t:c"] = {} }, machine = "t:m" })
register.rule("t:r", { on = "t:swung", send = "t:struck", to = "carried" })
)",
        "an id needs its generation"));
    CHECK(failed_with(
        R"(
register.component("t:c", { n = 1 })
register.machine("t:m", { with = { c = "t:c" }, initial = "a", states = { a = { on = { ["t:go"] = "b" } }, b = { emit = { name = "t:swung", carry = "c.n", carry2 = "c.n" } } } })
register.entity("t:e", { components = { ["t:c"] = {} }, machine = "t:m" })
register.rule("t:r", { on = "t:swung", send = "t:struck", to = "carried" })
)",
        "no entity has engine:self"));
    CHECK(failed_with(
        R"(
register.rule("t:r", { on = "t:never", send = "t:struck", to = "emitter" })
)",
        "no entity emits"));
    CHECK(failed_with(
        R"(
register.machine("t:m", { initial = "a", states = { a = { on = { ["t:go"] = "b" } }, b = { emit = "t:laid" } } })
register.entity("t:e", { components = { ["engine:position"] = {} }, machine = "t:m" })
register.entity("t:egg", { components = {} })
register.rule("t:r", { on = "t:laid", spawn = "t:egg", at = "emitter" })
)",
        "t:egg needs engine:position"));
    CHECK(failed_with(
        R"(
register.machine("t:m", { initial = "a", states = { a = { on = { ["t:go"] = "b" } }, b = { emit = "t:laid" } } })
register.entity("t:e", { components = {}, machine = "t:m" })
register.entity("t:egg", { components = { ["engine:position"] = {} } })
register.rule("t:r", { on = "t:laid", spawn = "t:egg", at = "emitter" })
)",
        "t:e emits 't:laid' and needs engine:position"));
}

TEST_CASE("the keys of rules and scene values are checked") {
    const std::string base = R"(
register.component("t:c", { n = 1 })
register.entity("t:e", { components = { ["t:c"] = {}, ["engine:self"] = {} } })
register.entity("t:bare", { components = {} })
)";
    CHECK(failed_with(base + "register.rule('t:r', { on = 't:x', spawn = "
                             "'t:e', at = 'nobody' })",
                      "must be \"emitter\""));
    CHECK(failed_with(base + "register.rule('t:r', { on = 't:x', send = 't:y', "
                             "to = 't:e', at = 'emitter' })",
                      ".at only goes with spawn"));
    CHECK(failed_with(
        base + "register.scene('t:s', { entities = { { name = 'a', type = "
               "'t:bare', values = { ['t:c'] = { n = 2 } } } } })",
        "t:bare has no t:c"));
    CHECK(failed_with(
        base + "register.scene('t:s', { entities = { { name = 'a', type = "
               "'t:e', values = { ['t:c'] = { m = 2 } } } } })",
        "unknown key 'm'"));
    CHECK(failed_with(
        base + "register.scene('t:s', { entities = { { name = 'a', type = "
               "'t:e', values = { ['engine:self'] = { id = 2 } } } } })",
        "the engine sets engine:self"));
    CHECK(error_of(base +
                   "register.scene('t:s', { entities = { { name = 'a', "
                   "type = 't:e', values = { ['t:c'] = { n = 2 } } } } })")
              .empty());
}

TEST_CASE("a scene value cannot make a speed zero") {
    const std::string script = R"(
register.component("t:c", { n = 1, goal = 5, speed = 1 })
register.machine("t:m", {
    with = { c = "t:c" },
    initial = "a",
    states = { a = { run = behavior.move { value = "c.n", to = "c.goal", speed = "c.speed" } } },
})
register.entity("t:e", { components = { ["t:c"] = {} }, machine = "t:m" })
)";
    CHECK(error_of(script + "register.scene('t:s', { entities = { { name = "
                            "'a', type = 't:e' } } })")
              .empty());
    CHECK(failed_with(
        script + "register.scene('t:s', { entities = { { name = 'a', type = "
                 "'t:e', values = { ['t:c'] = { speed = 0 } } } } })",
        "must be greater than zero"));
}

namespace {

// A target is found by content alone: a wolf calls with its id and generation,
// a rule hands them to the hero, which stores both and swings at it.
const std::string hunt = R"(
register.component("t:aim", { target = 0, gen = 0 })
register.machine("t:hero_logic", {
    with = { aim = "t:aim" },
    initial = "ready",
    states = {
        ready = { on = { ["t:found"] = { to = "aimed", store = "aim.target", store2 = "aim.gen" } } },
        aimed = { on = { ["t:go"] = "swing" } },
        swing = { emit = { name = "t:swung", carry = "aim.target", carry2 = "aim.gen" } },
    },
})
register.machine("t:wolf_logic", {
    with = { self = "engine:self" },
    initial = "idle",
    states = {
        idle = { on = { ["t:call"] = "calling", ["t:struck"] = "hurt" } },
        calling = { emit = { name = "t:spotted", carry = "self.id", carry2 = "self.gen" },
                    on = { ["t:struck"] = "hurt" } },
        hurt = {},
    },
})
register.entity("t:hero", { components = { ["engine:self"] = {}, ["t:aim"] = {} }, machine = "t:hero_logic" })
register.entity("t:wolf", { components = { ["engine:self"] = {} }, machine = "t:wolf_logic" })
register.rule("t:spot", { on = "t:spotted", send = "t:found", to = "t:hero" })
register.rule("t:hit", { on = "t:swung", send = "t:struck", to = "carried" })
register.scene("t:field", { entities = {
    { name = "hero", type = "t:hero" }, { name = "w1", type = "t:wolf" }, { name = "w2", type = "t:wolf" } } })
)";

} // namespace

TEST_CASE("content alone can learn the id and generation of a target and hit "
          "it") {
    runtime::Game game(script::load_script(hunt), 8);
    game.load(0);
    const ecs::Entity hero = game.spawned()[0];
    const ecs::Entity w1 = game.spawned()[1];
    const ecs::Entity w2 = game.spawned()[2];
    game.send(event_of(game, "t:call"), w1);
    game.send(event_of(game, "t:call"), w2);
    game.tick();
    CHECK(game.state(hero) == "aimed");
    game.send(event_of(game, "t:go"), hero);
    game.tick();
    // the largest id wins, with the generation that goes with it
    CHECK(game.state(w2) == "hurt");
    CHECK(game.state(w1) == "calling");
}
