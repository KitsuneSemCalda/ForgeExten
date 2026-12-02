#include <doctest/doctest.h>

#include "content/keys.hpp"
#include "render/window.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"

#include <SDL3/SDL_scancode.h>

#include <set>
#include <stdexcept>
#include <string>

using namespace forgeexten;

// Keys as events for the entity a player controls: ADR 0029.

namespace {

const std::string walkers = R"(
register.component("t:walk", { speed = 4, forward = 1, back = -1 })
register.machine("t:walker", {
    with = { pos = "engine:position", walk = "t:walk" },
    initial = "idle",
    states = {
        idle = { on = { ["t:w_down"] = "forward", ["t:s_down"] = "backward" } },
        forward = {
            run = behavior.step { value = "pos.z", by = "walk.forward", speed = "walk.speed" },
            on = { ["t:w_up"] = "idle" },
        },
        backward = {
            run = behavior.step { value = "pos.z", by = "walk.back", speed = "walk.speed" },
            on = { ["t:s_up"] = "idle" },
        },
    },
})
register.entity("t:walker", {
    components = { ["engine:position"] = {}, ["t:walk"] = {} },
    machine = "t:walker",
})
register.controls("t:keys", {
    entity = "t:walker",
    keys = {
        w = { down = "t:w_down", up = "t:w_up" },
        s = { down = "t:s_down", up = "t:s_up" },
        space = { down = "t:w_down" },
    },
})
register.scene("t:field", { entities = {
    { name = "one", type = "t:walker" }, { name = "two", type = "t:walker" } } })
)";

struct Walkers {
    runtime::Game game;
    ecs::ComponentId position;
    ecs::Entity one, two;

    Walkers() : game(script::load_script(walkers), 8) {
        position =
            content::find_named(game.content().components, "engine:position")
                .value();
        game.load(0);
        one = game.spawned()[0];
        two = game.spawned()[1];
    }

    // engine:position has the fields x, y and z
    float z(ecs::Entity entity) {
        return game.world().value(entity, position, 2);
    }
    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) {
            game.tick();
        }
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

} // namespace

TEST_CASE("every key has one name, and the name finds it") {
    std::set<std::string_view> seen;
    for (std::size_t i = 0; i < content::key_count; ++i) {
        CHECK(seen.insert(content::key_names[i]).second);
        CHECK(content::key_from_name(content::key_names[i]) ==
              static_cast<content::Key>(i));
    }
    CHECK(content::key_from_name("f13") == std::nullopt);
    CHECK(content::key_from_name("W") == std::nullopt);
}

TEST_CASE("scancodes become the keys the game can listen to") {
    using content::Key;
    CHECK(render::key_from_scancode(SDL_SCANCODE_A) == Key::a);
    CHECK(render::key_from_scancode(SDL_SCANCODE_W) == Key::w);
    CHECK(render::key_from_scancode(SDL_SCANCODE_Z) == Key::z);
    CHECK(render::key_from_scancode(SDL_SCANCODE_1) == Key::d1);
    CHECK(render::key_from_scancode(SDL_SCANCODE_9) == Key::d9);
    CHECK(render::key_from_scancode(SDL_SCANCODE_0) == Key::d0);
    CHECK(render::key_from_scancode(SDL_SCANCODE_SPACE) == Key::space);
    CHECK(render::key_from_scancode(SDL_SCANCODE_LEFT) == Key::left);
    CHECK(render::key_from_scancode(SDL_SCANCODE_RSHIFT) == Key::shift);
    CHECK(render::key_from_scancode(SDL_SCANCODE_RETURN) == Key::enter);
    CHECK(render::key_from_scancode(SDL_SCANCODE_F1) == std::nullopt);
    CHECK(render::key_from_scancode(-1) == std::nullopt);
}

TEST_CASE("a key held down moves the controlled entity, and letting go stops "
          "it") {
    Walkers w;
    CHECK(w.game.press(content::Key::w, true));
    w.run(60);
    CHECK(w.z(w.one) == doctest::Approx(4.0f)); // 4 a second for one second
    CHECK(w.game.press(content::Key::w, false));
    w.run(60);
    CHECK(w.z(w.one) == doctest::Approx(4.0f));
    CHECK(w.game.state(w.one) == "idle");
    // walking back
    CHECK(w.game.press(content::Key::s, true));
    w.run(30);
    CHECK(w.z(w.one) == doctest::Approx(2.0f));
}

TEST_CASE("only the first entity of the type is controlled") {
    Walkers w;
    w.game.press(content::Key::w, true);
    w.run(10);
    CHECK(w.z(w.one) > 0.0f);
    CHECK(w.z(w.two) == 0.0f);
    CHECK(w.game.controlled() == w.one);
    REQUIRE(w.game.world().destroy(w.one).has_value());
    CHECK(w.game.controlled() == w.two);
    w.game.press(content::Key::w, true);
    w.run(10);
    CHECK(w.z(w.two) > 0.0f);
}

TEST_CASE("a key with no event for that edge, or with none, sends nothing") {
    Walkers w;
    CHECK_FALSE(w.game.press(content::Key::q, true)); // not in the controls
    CHECK_FALSE(w.game.press(content::Key::space, false)); // down only
    CHECK(w.game.press(content::Key::space, true));
    w.run(1);
    CHECK(w.game.state(w.one) == "forward");
}

TEST_CASE("without a controlled entity or without controls nothing is sent") {
    Walkers w;
    REQUIRE(w.game.world().destroy(w.one).has_value());
    REQUIRE(w.game.world().destroy(w.two).has_value());
    CHECK(w.game.controlled() == std::nullopt);
    CHECK_FALSE(w.game.press(content::Key::w, true));

    runtime::Game bare(script::load_script("register.component('t:c', {})"), 4);
    CHECK(bare.controlled() == std::nullopt);
    CHECK_FALSE(bare.press(content::Key::w, true));
}

TEST_CASE("controls are checked at boot") {
    const std::string base = R"(
register.machine("t:m", { initial = "a", states = { a = { on = { ["t:go"] = "b" } }, b = {} } })
register.entity("t:e", { components = {}, machine = "t:m" })
register.entity("t:bare", { components = {} })
)";
    const auto fails = [&](const std::string &script, const std::string &text) {
        const std::string error = error_of(base + script);
        CAPTURE(error);
        return error.find(text) != std::string::npos;
    };
    CHECK(error_of(base + "register.controls('t:k', { entity = 't:e', keys = "
                          "{ w = { down = 't:go' } } })")
              .empty());
    CHECK(fails("register.controls('t:k', { entity = 't:nobody', keys = "
                "{ w = { down = 't:go' } } })",
                "unknown entity"));
    CHECK(fails("register.controls('t:k', { entity = 't:bare', keys = "
                "{ w = { down = 't:go' } } })",
                "has no machine"));
    CHECK(fails("register.controls('t:k', { entity = 't:e', keys = "
                "{ f13 = { down = 't:go' } } })",
                "unknown key 'f13'"));
    CHECK(fails("register.controls('t:k', { entity = 't:e', keys = "
                "{ w = {} } })",
                "needs down or up"));
    CHECK(fails("register.controls('t:k', { entity = 't:e', keys = {} })",
                "needs at least one key"));
    CHECK(fails("register.controls('t:k', { entity = 't:e', keys = "
                "{ w = { down = 't:nobody_hears' } } })",
                "hears 't:nobody_hears'"));
    CHECK(fails("register.controls('t:k', { entity = 't:e', keys = "
                "{ w = { down = 't:go', jump = 't:go' } } })",
                "jump"));
    CHECK(fails("register.controls('t:k', { entity = 't:e', keys = "
                "{ w = { down = 't:go' } } }) register.controls('t:j', { "
                "entity = 't:e', keys = { w = { down = 't:go' } } })",
                "only one set of controls"));
}
