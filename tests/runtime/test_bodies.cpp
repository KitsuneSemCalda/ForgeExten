#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "script/script.hpp"

#include <cmath>
#include <limits>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace forgeexten;

// Round bodies on the ground: contacts that carry ids, and solid bodies that
// push each other apart (ADR 0030).

namespace {

content::EventId event_of(const runtime::Game &game, const std::string &name) {
    const auto &events = game.content().events;
    for (content::EventId i = 0; i < events.size(); ++i) {
        if (events[i] == name) {
            return i;
        }
    }
    FAIL("no event " << name);
    return 0;
}

const std::string skirmish = R"(
register.component("t:aim", { target = 0, gen = 0 })
register.machine("t:hero_logic", {
    with = { aim = "t:aim" },
    initial = "free",
    states = {
        free = { on = { ["t:touched"] = { to = "met", store = "aim.target", store2 = "aim.gen" } } },
        met = { on = { ["t:go"] = "swing" } },
        swing = { emit = { name = "t:swung", carry = "aim.target", carry2 = "aim.gen" } },
    },
})
register.machine("t:wolf_logic", {
    initial = "idle",
    states = {
        idle = { on = { ["t:touched"] = "met", ["t:struck"] = "hurt" } },
        met = { on = { ["t:struck"] = "hurt" } },
        hurt = {},
    },
})
register.entity("t:hero", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1 }, ["t:aim"] = {} },
    machine = "t:hero_logic",
})
register.entity("t:wolf", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1 }, ["engine:self"] = {} },
    machine = "t:wolf_logic",
})
register.contact("t:bump", { a = "t:hero", b = "t:wolf", event = "t:touched" })
register.rule("t:hit", { on = "t:swung", send = "t:struck", to = "carried" })
register.scene("t:field", { entities = {
    { name = "hero", type = "t:hero" },
    { name = "near", type = "t:wolf", values = { ["engine:position"] = { x = 1.5 } } },
    { name = "far", type = "t:wolf", values = { ["engine:position"] = { x = 10 } } },
    { name = "edge", type = "t:wolf", values = { ["engine:position"] = { z = 2 } } },
} })
)";

struct Skirmish {
    runtime::Game game;
    ecs::ComponentId aim, position;
    std::size_t target_field, gen_field;
    ecs::Entity hero, near, far, edge;

    Skirmish() : game(script::load_script(skirmish), 8) {
        const auto &components = game.content().components;
        aim = content::find_named(components, "t:aim").value();
        position = content::find_named(components, "engine:position").value();
        target_field =
            content::find_named(components[aim].fields, "target").value();
        gen_field = content::find_named(components[aim].fields, "gen").value();
        game.load(0);
        hero = game.spawned()[0];
        near = game.spawned()[1];
        far = game.spawned()[2];
        edge = game.spawned()[3];
    }
};

} // namespace

TEST_CASE("bodies that overlap are told, with the id and generation of the "
          "other") {
    Skirmish s;
    s.game.tick();
    CHECK(s.game.state(s.hero) == "met");
    CHECK(s.game.state(s.near) == "met");
    CHECK(s.game.world().value(s.hero, s.aim, s.target_field) ==
          static_cast<float>(s.near.index));
    CHECK(s.game.world().value(s.hero, s.aim, s.gen_field) ==
          static_cast<float>(s.near.generation));
    REQUIRE(s.game.touches().size() == 1);
    CHECK(s.game.touches()[0].a == s.hero);
    CHECK(s.game.touches()[0].b == s.near);
}

TEST_CASE("bodies apart, or just touching, are not told") {
    Skirmish s;
    s.game.tick();
    CHECK(s.game.state(s.far) == "idle");
    // the hero and the edge wolf are 2 apart, the sum of the radii
    CHECK(s.game.state(s.edge) == "idle");
}

TEST_CASE("what a contact tells is enough to hit the one that was touched") {
    Skirmish s;
    s.game.tick();
    s.game.send(event_of(s.game, "t:go"), s.hero);
    s.game.tick();
    CHECK(s.game.state(s.near) == "hurt");
    CHECK(s.game.state(s.far) == "idle");
    CHECK(s.game.state(s.edge) == "idle");
}

namespace {

const std::string pushing = R"(
register.entity("t:crate", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1, solid = 1 } },
})
register.entity("t:wall", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1, solid = 1, fixed = 1 } },
})
register.entity("t:ghost", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1 } },
})
register.scene("t:field", { entities = {
    { name = "a", type = "t:crate", values = { ["engine:position"] = { x = 0 } } },
    { name = "b", type = "t:crate", values = { ["engine:position"] = { x = 0.5 } } },
    { name = "wall", type = "t:wall", values = { ["engine:position"] = { x = 10 } } },
    { name = "c", type = "t:crate", values = { ["engine:position"] = { x = 10.5, z = 0 } } },
    { name = "g1", type = "t:ghost", values = { ["engine:position"] = { x = 20 } } },
    { name = "g2", type = "t:ghost", values = { ["engine:position"] = { x = 20.5 } } },
} })
)";

} // namespace

TEST_CASE("solid bodies are pushed apart, a fixed one is not, and others pass "
          "through") {
    runtime::Game game(script::load_script(pushing), 8);
    game.load(0);
    const std::vector<ecs::Entity> made = game.spawned(); // tick clears it
    const auto position =
        content::find_named(game.content().components, "engine:position")
            .value();
    const auto x = [&](std::size_t i) {
        return game.world().value(made[i], position, 0);
    };
    game.tick();
    CHECK(x(1) - x(0) == doctest::Approx(2.0f)); // the radii add up
    CHECK(x(0) + x(1) == doctest::Approx(0.5f)); // each gave way by half
    CHECK(x(2) == 10.0f);                        // the wall stayed
    CHECK(x(3) == doctest::Approx(12.0f));       // the crate took all of it
    CHECK(x(4) == 20.0f);                        // not solid: no push
    CHECK(x(5) == 20.5f);
}

TEST_CASE("bodies at the same place are pushed apart anyway") {
    runtime::Game game(
        script::load_script(
            "register.entity('t:crate', { components = { "
            "['engine:position'] = {}, ['engine:body'] = { solid = 1 } } })"
            "register.scene('t:s', { entities = { { name = 'a', type = "
            "'t:crate' }, { name = 'b', type = 't:crate' } } })"),
        4);
    game.load(0);
    const std::vector<ecs::Entity> made = game.spawned();
    const auto position =
        content::find_named(game.content().components, "engine:position")
            .value();
    game.tick();
    const float a = game.world().value(made[0], position, 0);
    const float b = game.world().value(made[1], position, 0);
    CHECK(std::abs(a - b) == doctest::Approx(1.0f)); // radius 0.5 each
}

TEST_CASE("bodies with no usable radius or place are left alone") {
    const float bad[] = {0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN(),
                         std::numeric_limits<float>::infinity()};
    for (const float radius : bad) {
        CAPTURE(radius);
        Skirmish s;
        const auto body =
            content::find_named(s.game.content().components, "engine:body")
                .value();
        s.game.world().value(s.near, body, 0) = radius;
        s.game.world().value(s.hero, s.position, 0) =
            std::numeric_limits<float>::quiet_NaN();
        s.game.tick();
        CHECK(s.game.touches().empty());
    }
}

namespace {

// n wolves in a square, put by a small generator so that the test is the same
// every time.
std::string crowd(int n, int side) {
    return R"(
register.machine("t:m", { initial = "a", states = { a = { on = { ["t:touched"] = "a" } } } })
register.entity("t:wolf", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1 } },
    machine = "t:m",
})
register.contact("t:bump", { a = "t:wolf", b = "t:wolf", event = "t:touched" })
local list, seed = {}, 12345
local function next_number()
    seed = (seed * 1103515245 + 12345) % 2147483648
    return seed / 2147483648
end
)" + std::string("for i = 1, ") +
           std::to_string(n) + R"( do
    list[i] = { name = "w" .. i, type = "t:wolf", values = { ["engine:position"] =
        { x = next_number() * )" +
           std::to_string(side) + ", z = next_number() * " +
           std::to_string(side) + R"( } } }
end
register.scene("t:s", { entities = list })
)";
}

} // namespace

TEST_CASE("the touches found are the pairs that overlap, no more and no less") {
    for (const auto &[n, side] :
         {std::pair{150, 30}, std::pair{1000, 100},
          std::pair{600, 8}}) { // the last is past the limit
        CAPTURE(n);
        runtime::Game game(script::load_script(crowd(n, side)), 4); // grows
        game.load(0);
        const std::vector<ecs::Entity> made = game.spawned();
        const auto position =
            content::find_named(game.content().components, "engine:position")
                .value();
        game.tick();
        std::size_t brute = 0;
        for (std::size_t i = 0; i < made.size(); ++i) {
            for (std::size_t j = i + 1; j < made.size(); ++j) {
                const float dx = game.world().value(made[i], position, 0) -
                                 game.world().value(made[j], position, 0);
                const float dz = game.world().value(made[i], position, 2) -
                                 game.world().value(made[j], position, 2);
                brute += dx * dx + dz * dz < 4.0f;
            }
        }
        CHECK(brute > 0);
        const std::size_t limit = 8 * std::size_t{game.world().capacity()};
        if (brute <= limit) {
            CHECK(game.touches().size() == brute);
        } else {
            // a crowd past the limits loses touches, and only touches
            CHECK(game.touches().size() > 0);
            CHECK(game.touches().size() <= limit);
        }
    }
}

TEST_CASE(
    "a crowd past the limit loses touches and does not grow its storage") {
    std::string script = R"(
register.machine("t:m", { initial = "a", states = { a = { on = { ["t:touched"] = "a" } } } })
register.entity("t:wolf", { components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1 } }, machine = "t:m" })
register.contact("t:bump", { a = "t:wolf", b = "t:wolf", event = "t:touched" })
local list = {}
for i = 1, 120 do list[i] = { name = "w" .. i, type = "t:wolf" } end
register.scene("t:s", { entities = list })
)";
    runtime::Game game(script::load_script(script), 128);
    game.load(0);
    const std::size_t capacity = game.world().capacity();
    game.tick();
    // 120 bodies in one place make 7140 pairs, more than 8 for each body
    CHECK(game.touches().size() <= 8 * capacity);
    CHECK(game.touches().size() >= 7 * capacity);
    CHECK(game.touches().size() < 7140);
}

TEST_CASE("bodies and contacts are checked at boot") {
    const auto fails = [](const std::string &script, const std::string &text) {
        try {
            script::load_script(script);
        } catch (const std::exception &error) {
            return std::string(error.what()).find(text) != std::string::npos;
        }
        return false;
    };
    const std::string hearing =
        "register.machine('t:m', { initial = 'a', states = { a = { on = { "
        "['t:touched'] = 'a' } } } })";
    const std::string body =
        "register.entity('t:b', { components = { ['engine:position'] = {}, "
        "['engine:body'] = {} }, machine = 't:m' })";
    CHECK(fails("register.entity('t:b', { components = { ['engine:body'] = "
                "{} } })",
                "needs engine:position"));
    CHECK(fails(hearing + body +
                    "register.contact('t:c', { a = 't:b', b = 't:nobody', "
                    "event = 't:touched' })",
                "unknown entity"));
    CHECK(fails(hearing + body +
                    "register.entity('t:plain', { components = { "
                    "['engine:position'] = {} } })"
                    "register.contact('t:c', { a = 't:b', b = 't:plain', "
                    "event = 't:touched' })",
                "t:plain has no engine:body"));
    CHECK(fails("register.machine('t:m', { initial = 'a', states = { a = {} } "
                "})" +
                    body +
                    "register.contact('t:c', { a = 't:b', b = 't:b', event = "
                    "'t:touched' })",
                "hears 't:touched'"));
    CHECK_FALSE(fails(hearing + body +
                          "register.contact('t:c', { a = 't:b', b = 't:b', "
                          "event = 't:touched' })",
                      "anything"));
}

TEST_CASE("every pair of bodies that overlap is told once, anywhere on the "
          "grid") {
    const std::string rocks = R"(
register.component("t:count", { n = 0 })
register.machine("t:rock_logic", {
    initial = "still",
    states = { still = { on = { ["t:clacked"] = "still" } } },
})
register.entity("t:rock", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.5 } },
    machine = "t:rock_logic",
})
register.contact("t:clack", { a = "t:rock", b = "t:rock", event = "t:clacked" })
)";
    constexpr std::uint32_t count = 200;
    // a small world has a small table, which rows of cells wrap around
    runtime::Game game(script::load_script(rocks), count);
    const auto position = content::find_named(game.content().components,
                                              content::position_component)
                              .value();
    std::mt19937 random(5);
    std::uniform_real_distribution<float> part(-12.0f, 12.0f);
    std::vector<ecs::Entity> made;
    for (std::uint32_t i = 0; i < count; ++i) {
        made.push_back(game.spawn(0));
    }
    // few rows of cells wrap around, so many layouts are tried
    for (int layout = 0; layout < 50; ++layout) {
        std::vector<std::pair<float, float>> at;
        for (std::uint32_t i = 0; i < count; ++i) {
            at.emplace_back(part(random), part(random));
            game.world().value(made[i], position, 0) = at[i].first;
            game.world().value(made[i], position, 2) = at[i].second;
        }
        std::set<std::pair<std::uint32_t, std::uint32_t>> expected, told;
        for (std::uint32_t i = 0; i < count; ++i) {
            for (std::uint32_t j = i + 1; j < count; ++j) {
                if (std::hypot(at[i].first - at[j].first,
                               at[i].second - at[j].second) < 1.0f) {
                    expected.emplace(made[i].index, made[j].index);
                }
            }
        }
        REQUIRE(expected.size() > 20);
        game.tick();
        for (const auto &touch : game.touches()) {
            told.emplace(std::minmax(touch.a.index, touch.b.index));
        }
        CHECK(told == expected);
        CHECK(game.touches().size() == expected.size());
    }
}

TEST_CASE("fixed bodies keep telling and pushing as they come, move and go") {
    const std::string yard = R"(
register.machine("t:m", { initial = "a", states = { a = { on = { ["t:touched"] = "a" } } } })
register.entity("t:post", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1, solid = 1, fixed = 1 } },
    machine = "t:m",
})
register.entity("t:ball", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 1, solid = 1 } },
    machine = "t:m",
})
register.contact("t:lean", { a = "t:post", b = "t:post", event = "t:touched" })
register.contact("t:hit", { a = "t:ball", b = "t:post", event = "t:touched" })
)";
    runtime::Game game(script::load_script(yard), 2); // grows
    const auto position = content::find_named(game.content().components,
                                              content::position_component)
                              .value();
    const auto put = [&](std::size_t type, float x) {
        const ecs::Entity entity = game.spawn(type);
        game.world().value(entity, position, 0) = x;
        return entity;
    };
    const auto x = [&](ecs::Entity entity) {
        return game.world().value(entity, position, 0);
    };
    const ecs::Entity one = put(0, 0.0f);
    const ecs::Entity two = put(0, 1.0f);
    for (int tick = 0; tick < 3; ++tick) {
        game.tick();
        // two posts that overlap are told each tick, and neither gives way
        CHECK(game.touches().size() == 1);
        CHECK(x(one) == 0.0f);
        CHECK(x(two) == 1.0f);
    }
    game.world().value(two, position, 0) = 20.0f; // moved from outside
    game.tick();
    CHECK(game.touches().empty());
    const ecs::Entity ball = put(1, 19.0f); // and the world grows
    game.tick();
    CHECK(game.touches().size() == 1);
    CHECK(x(ball) == doctest::Approx(18.0f));
    CHECK(x(two) == 20.0f);
    REQUIRE(game.world().destroy(two));
    game.world().value(ball, position, 0) = 19.0f;
    game.tick();
    CHECK(game.touches().empty()); // nothing is left where the post was
    CHECK(x(ball) == 19.0f);
}

TEST_CASE("touches of moving and fixed bodies are those that overlap") {
    const std::string yard = R"(
register.machine("t:m", { initial = "a", states = { a = { on = { ["t:touched"] = "a" } } } })
register.entity("t:post", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.5, fixed = 1 } },
    machine = "t:m",
})
register.entity("t:ball", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.5 } },
    machine = "t:m",
})
register.contact("t:pp", { a = "t:post", b = "t:post", event = "t:touched" })
register.contact("t:bb", { a = "t:ball", b = "t:ball", event = "t:touched" })
register.contact("t:bp", { a = "t:ball", b = "t:post", event = "t:touched" })
)";
    constexpr std::uint32_t count = 200;
    runtime::Game game(script::load_script(yard), count);
    const auto position = content::find_named(game.content().components,
                                              content::position_component)
                              .value();
    std::mt19937 random(9);
    std::uniform_real_distribution<float> part(-12.0f, 12.0f);
    std::vector<ecs::Entity> made;
    for (std::uint32_t i = 0; i < count; ++i) {
        made.push_back(game.spawn(i % 2)); // none are solid: nothing is pushed
    }
    for (int layout = 0; layout < 50; ++layout) {
        // the posts stay for some layouts, and move in the others
        for (std::uint32_t i = 0; i < count; ++i) {
            if (i % 2 == 1 || layout % 5 == 0) {
                game.world().value(made[i], position, 0) = part(random);
                game.world().value(made[i], position, 2) = part(random);
            }
        }
        std::set<std::pair<std::uint32_t, std::uint32_t>> expected, told;
        for (std::uint32_t i = 0; i < count; ++i) {
            for (std::uint32_t j = i + 1; j < count; ++j) {
                if (std::hypot(game.world().value(made[i], position, 0) -
                                   game.world().value(made[j], position, 0),
                               game.world().value(made[i], position, 2) -
                                   game.world().value(made[j], position, 2)) <
                    1.0f) {
                    expected.emplace(made[i].index, made[j].index);
                }
            }
        }
        game.tick();
        for (const auto &touch : game.touches()) {
            told.emplace(std::minmax(touch.a.index, touch.b.index));
        }
        CHECK(told == expected);
        CHECK(game.touches().size() == expected.size());
    }
}
