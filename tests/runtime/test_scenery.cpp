#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "script/script.hpp"

#include <cmath>
#include <string>
#include <vector>

using namespace forgeexten;

// Scenery: things kept as a bit a cell until something touches them (ADR 0043).

namespace {

// A hero chops trees; a cart only bumps into them. Struck, a tree is an entity
// that falls (leaving its cell empty) or stands back, as it is told.
const std::string forest = R"(
register.machine("t:tree_logic", {
    initial = "struck",
    states = {
        struck = { on = { ["t:chopped"] = "hit" } },
        hit = { on = { ["t:fell"] = "gone", ["t:stay"] = "back" } },
        gone = { destroy = true },
        back = { settle = true },
    },
})
register.machine("t:idle", { initial = "a", states = { a = {} } })
register.entity("t:struck_tree", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.5, solid = 1, fixed = 1 } },
    machine = "t:tree_logic",
})
register.entity("t:hero", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.5, solid = 1 } },
    machine = "t:idle",
})
register.entity("t:cart", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.5, solid = 1 } },
})
register.scenery("t:tree", { radius = 0.5, cell = 4, solid = true, becomes = "t:struck_tree" })
register.contact("t:chop", { a = "t:hero", b = "t:tree", event = "t:chopped" })
register.scene("t:wood", { scenery = {
    { type = "t:tree", x = -100, y = 2, z = 0, width = 200, depth = 100, density = 0.25, seed = 7 },
} })
)";

struct Wood {
    runtime::Game game;
    ecs::ComponentId position;

    explicit Wood(const std::string &source = forest)
        : game(script::load_script(source), 8) {
        position = content::find_named(game.content().components,
                                       content::position_component)
                       .value();
        game.load(0);
    }
    const runtime::Scenery &layer() { return game.scenery().at(0); }
    // the first cell with a piece
    std::uint32_t tree() {
        for (std::uint32_t cell = 0; cell < layer().cells(); ++cell) {
            if (layer().has(cell)) {
                return cell;
            }
        }
        FAIL("no tree");
        return 0;
    }
    // puts a body 0.6 m from the piece of a cell: they overlap by 0.4
    ecs::Entity beside(const char *type, std::uint32_t cell) {
        const ecs::Entity entity = game.spawn(
            content::find_named(game.content().entities, type).value());
        const auto at = layer().position(cell);
        game.world().value(entity, position, 0) = at[0] + 0.6f;
        game.world().value(entity, position, 2) = at[1];
        return entity;
    }
    float x(ecs::Entity entity) {
        return game.world().value(entity, position, 0);
    }
    content::EventId event(const char *name) {
        const auto &events = game.content().events;
        for (content::EventId i = 0; i < events.size(); ++i) {
            if (events[i] == name) {
                return i;
            }
        }
        FAIL("no event " << name);
        return 0;
    }
    // chops the tree of a cell: it is an entity after one tick, and hit after
    // the contact of the next
    ecs::Entity chop(std::uint32_t cell) {
        const ecs::Entity hero = beside("t:hero", cell);
        game.tick();
        REQUIRE(game.spawned().size() == 1);
        const ecs::Entity tree = game.spawned()[0];
        game.tick();
        REQUIRE(game.state(tree) == "hit");
        REQUIRE(game.world().destroy(hero));
        return tree;
    }
};

} // namespace

TEST_CASE("a layer of scenery is what its seed makes, each piece inside its "
          "cell") {
    Wood one, two;
    const runtime::Scenery &layer = one.layer();
    CHECK(layer.columns() == 50);
    CHECK(layer.rows() == 25);
    std::uint32_t pieces = 0;
    for (std::uint32_t cell = 0; cell < layer.cells(); ++cell) {
        CHECK(layer.has(cell) == two.layer().has(cell));
        CHECK(layer.has(cell) == layer.generated(cell));
        pieces += layer.has(cell) ? 1u : 0u;
        const auto at = layer.position(cell);
        const float left = -100.0f + 4.0f * static_cast<float>(cell % 50);
        const float near = 4.0f * static_cast<float>(cell / 50);
        CHECK(at[0] >= left + 0.5f);
        CHECK(at[0] <= left + 3.5f);
        CHECK(at[1] >= near + 0.5f);
        CHECK(at[1] <= near + 3.5f);
    }
    // a quarter of 1250 cells, give or take
    CHECK(pieces > 250);
    CHECK(pieces < 375);
}

TEST_CASE("solid scenery pushes a body out, and stays as it is") {
    Wood wood;
    const std::uint32_t cell = wood.tree();
    const auto at = wood.layer().position(cell);
    const ecs::Entity cart = wood.beside("t:cart", cell);
    wood.game.tick();
    CHECK(wood.x(cart) == doctest::Approx(at[0] + 1.0f));
    CHECK(wood.layer().has(cell));
    CHECK(wood.game.spawned().empty());
    CHECK(wood.game.touches().empty());
}

TEST_CASE("a piece touched by a type that has a contact with it becomes an "
          "entity") {
    Wood wood;
    const std::uint32_t cell = wood.tree();
    const auto at = wood.layer().position(cell);
    const ecs::Entity hero = wood.beside("t:hero", cell);
    wood.game.tick();
    CHECK_FALSE(wood.layer().has(cell));
    CHECK(wood.x(hero) == doctest::Approx(at[0] + 0.6f)); // not pushed yet
    REQUIRE(wood.game.spawned().size() == 1);
    const ecs::Entity tree = wood.game.spawned()[0];
    CHECK(wood.game.name(tree) == "t:struck_tree");
    CHECK(wood.x(tree) == at[0]);
    CHECK(wood.game.world().value(tree, wood.position, 1) == 2.0f);
    wood.game.tick(); // now they are two bodies that touch
    CHECK(wood.game.state(tree) == "hit");
    CHECK(wood.x(hero) == doctest::Approx(at[0] + 1.0f));
    CHECK(wood.game.spawned().empty()); // made once
}

TEST_CASE("what settles gives the cell its piece back, and what is destroyed "
          "does not") {
    for (const bool settles : {true, false}) {
        CAPTURE(settles);
        Wood wood;
        const std::uint32_t cell = wood.tree();
        const ecs::Entity tree = wood.chop(cell);
        wood.game.send(wood.event(settles ? "t:stay" : "t:fell"), tree);
        wood.game.tick();
        CHECK_FALSE(wood.game.world().alive(tree));
        CHECK(wood.layer().has(cell) == settles);
    }
}

TEST_CASE("a saved game keeps the cells that changed and where the entities "
          "came from") {
    Wood wood;
    const std::uint32_t first = wood.tree();
    wood.game.send(wood.event("t:fell"), wood.chop(first));
    wood.game.tick(); // the first cell is empty for good
    const std::uint32_t second = wood.tree();
    const ecs::Entity tree = wood.chop(second);
    const std::vector<std::uint8_t> saved = wood.game.save();

    runtime::Game later(script::load_script(forest), 8);
    const auto restored = later.restore(saved);
    REQUIRE_MESSAGE(restored.has_value(), restored.error());
    const runtime::Scenery &layer = later.scenery().at(0);
    CHECK_FALSE(layer.has(first));
    CHECK_FALSE(layer.has(second));
    for (std::uint32_t cell = 0; cell < layer.cells(); ++cell) {
        CHECK(layer.has(cell) == wood.layer().has(cell));
    }
    CHECK(later.save() == saved);
    later.send(wood.event("t:stay"), tree);
    later.tick();
    CHECK(later.scenery().at(0).has(second));

    // a save that is cut anywhere is refused, and does not crash
    for (std::size_t size = 0; size < saved.size(); ++size) {
        runtime::Game fresh(script::load_script(forest), 8);
        CHECK_FALSE(fresh.restore({saved.data(), size}).has_value());
    }
}

TEST_CASE("scenery is checked at boot") {
    const auto fails = [](const std::string &script, const std::string &text) {
        try {
            script::load_script(script);
        } catch (const std::exception &error) {
            const bool found =
                std::string(error.what()).find(text) != std::string::npos;
            CHECK_MESSAGE(found, error.what());
            return;
        }
        FAIL_CHECK("loaded: " << script);
    };
    fails("register.scenery('t:a', { radius = 1, cell = 1 })", "twice the "
                                                               "radius");
    fails("register.scenery('t:a', { cell = 2, becomes = 't:none' })",
          "unknown entity");
    fails("register.entity('t:e', { components = {} })"
          "register.scenery('t:a', { cell = 2, becomes = 't:e' })",
          "needs engine:body");
    const std::string body =
        "register.entity('t:e', { components = { ['engine:position'] = {}, "
        "['engine:body'] = {} } })";
    fails(body + "register.scenery('t:a', { cell = 2 })"
                 "register.contact('t:c', { a = 't:e', b = 't:a', event = "
                 "'t:x' })",
          "needs becomes");
    fails(body + "register.scenery('t:a', { cell = 2, becomes = 't:e' })"
                 "register.contact('t:c', { a = 't:a', b = 't:a', event = "
                 "'t:x' })",
          "do not touch");
    fails("register.scene('t:s', { scenery = { { type = 't:none', width = 1, "
          "depth = 1, density = 1 } } })",
          "unknown scenery");
    fails("register.scenery('t:a', { cell = 1 })"
          "register.scene('t:s', { scenery = { { type = 't:a', width = 400000, "
          "depth = 400000, density = 1 } } })",
          "cells");
    fails("register.scenery('t:a', { cell = 1 })"
          "register.scene('t:s', { scenery = { { type = 't:a', width = 4, "
          "depth = 4, density = 2 } } })",
          "density");
    fails("register.machine('t:m', { initial = 'a', states = { a = { destroy = "
          "true, settle = true } } })",
          "both destroy and settle");
}
