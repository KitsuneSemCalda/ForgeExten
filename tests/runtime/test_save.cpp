#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "script/script.hpp"

#include <algorithm>
#include <random>
#include <string>
#include <vector>

using namespace forgeexten;

// Saving a game between ticks and putting it back (ADR 0036).

namespace {

// Everything that tells one game from another, as numbers: for each index the
// generation, whether it lives, its type and state and the values of its
// components. Two games with equal dumps will go on the same way.
std::vector<float> dump(runtime::Game &game) {
    std::vector<float> out;
    out.push_back(static_cast<float>(game.now()));
    for (std::uint32_t i = 0; i < game.world().capacity(); ++i) {
        out.push_back(static_cast<float>(game.world().generation(i)));
        const auto entity = game.world().find(i);
        out.push_back(entity ? 1.0f : 0.0f);
        if (!entity) {
            continue;
        }
        out.push_back(static_cast<float>(game.name(*entity).size()));
        out.push_back(game.named(*entity) ? 1.0f : 0.0f);
        for (std::size_t c = 0; c < game.content().components.size(); ++c) {
            if (!game.world().has(*entity, static_cast<ecs::ComponentId>(c))) {
                continue;
            }
            out.push_back(-1.0f - static_cast<float>(c));
            for (std::size_t f = 0;
                 f < game.content().components[c].fields.size(); ++f) {
                out.push_back(game.world().value(
                    *entity, static_cast<ecs::ComponentId>(c), f));
            }
        }
        out.push_back(game.state(*entity) ? 1.0f : 0.0f);
        if (const auto state = game.state(*entity)) {
            out.push_back(static_cast<float>(state->size()));
        }
    }
    out.push_back(static_cast<float>(game.world().free_order().size()));
    for (const std::uint32_t free : game.world().free_order()) {
        out.push_back(static_cast<float>(free));
    }
    return out;
}

bool same(const std::vector<float> &a, const std::vector<float> &b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](float x, float y) {
               return x == y || (x != x && y != y); // NaN is NaN
           });
}

// A saved game goes on exactly as the one that was saved did.
void goes_on_the_same(const std::string &packages, std::uint32_t capacity,
                      int before, int after, int step) {
    runtime::Game original(script::load_packages(packages), capacity);
    original.load(0);
    for (int i = 0; i < before; ++i) {
        original.tick();
    }
    const std::vector<std::uint8_t> bytes = original.save();
    // the copy starts with less room, so that the storage has to grow
    runtime::Game copy(script::load_packages(packages), 4);
    const auto restored = copy.restore(bytes);
    REQUIRE_MESSAGE(restored.has_value(), (restored ? "" : restored.error()));
    REQUIRE(same(dump(original), dump(copy)));
    for (int i = 0; i < after; ++i) {
        original.tick();
        copy.tick();
        if (i % step == 0) {
            REQUIRE(same(dump(original), dump(copy)));
        }
    }
    CHECK(same(dump(original), dump(copy)));
    // and what it saves is what the original saves
    CHECK(original.save() == copy.save());
}

} // namespace

TEST_CASE("a saved door goes on the way the door did") {
    goes_on_the_same("tests/fixtures/door/packages", 8, 70, 400, 20);
}

TEST_CASE("a saved village goes on the way the village did") {
    goes_on_the_same("tests/fixtures/village/packages", 64, 500, 1500, 100);
}

TEST_CASE("a saved realm goes on the way the realm did") {
    goes_on_the_same("tests/fixtures/realm/packages", 128, 1500, 2500, 250);
}

TEST_CASE("a saved arena goes on, with a player in it, the way the arena did") {
    runtime::Game original(
        script::load_packages("tests/fixtures/arena/packages"), 16);
    original.load(0);
    const auto walker =
        content::find_named(original.content().entities, "arena:walker")
            .value();
    const ecs::Entity player = original.spawn(walker);
    original.press(content::Key::w, true, player);
    for (int i = 0; i < 40; ++i) {
        original.tick();
    }
    const auto bytes = original.save();
    runtime::Game copy(script::load_packages("tests/fixtures/arena/packages"),
                       16);
    REQUIRE(copy.restore(bytes).has_value());
    CHECK(copy.world().find(player.index) == player); // the same handle
    for (int i = 0; i < 100; ++i) {
        original.tick();
        copy.tick();
    }
    CHECK(same(dump(original), dump(copy)));
    // the key goes on being held in the copy as in the original
    original.press(content::Key::w, false, player);
    copy.press(content::Key::w, false, player);
    original.tick();
    copy.tick();
    CHECK(same(dump(original), dump(copy)));
    CHECK(copy.state(player) == "idle");
}

namespace {

const std::string small = R"(
register.component("t:c", { n = 0, one = 1 })
register.machine("t:m", {
    with = { c = "t:c" },
    initial = "a",
    states = {
        a = { run = behavior.add { value = "c.n", by = "c.one" }, done = "b" },
        b = { emit = "t:x", on = { ["t:x"] = "a" } },
    },
})
register.entity("t:e", { components = { ["t:c"] = {} }, machine = "t:m" })
register.rule("t:echo", { on = "t:x", send = "t:x", to = "emitter" })
register.scene("t:s", {
    entities = { { name = "one", type = "t:e" }, { name = "two", type = "t:e" } },
    events = { { tick = 100, name = "t:x", target = "two" } },
})
)";

runtime::Game fresh(std::uint32_t capacity = 4) {
    return runtime::Game(script::load_script(small), capacity);
}

} // namespace

TEST_CASE("what waits for a later tick is saved with the game") {
    runtime::Game original = fresh();
    original.load(0);
    for (int i = 0; i < 30; ++i) {
        original.tick();
    }
    const auto bytes = original.save();
    runtime::Game copy = fresh();
    REQUIRE(copy.restore(bytes).has_value());
    // the event of the scene at tick 100 fires in both, and all that follows
    for (int i = 0; i < 300; ++i) {
        original.tick();
        copy.tick();
        REQUIRE(same(dump(original), dump(copy)));
    }
}

TEST_CASE(
    "an index reused keeps its generation and the order of the free ones") {
    runtime::Game original = fresh(8);
    original.load(0);
    const ecs::Entity first = original.spawned()[0];
    REQUIRE(original.world().destroy(first).has_value());
    const ecs::Entity again = original.spawn(0);
    REQUIRE(again.index == first.index);
    REQUIRE(again.generation != first.generation);
    REQUIRE(original.world().destroy(original.spawned()[1]).has_value());

    runtime::Game copy = fresh(8);
    const auto restored = copy.restore(original.save());
    REQUIRE_MESSAGE(restored.has_value(), (restored ? "" : restored.error()));
    CHECK(copy.world().find(again.index) == again);
    CHECK(copy.world().find(original.spawned()[1].index) == std::nullopt);
    // the next entity made is the same index and generation in both
    const ecs::Entity a = original.spawn(0);
    const ecs::Entity b = copy.spawn(0);
    CHECK(a == b);
    // the old handle is still dead in the copy
    CHECK_FALSE(copy.world().alive(first));
}

TEST_CASE("a saved game is refused for another game, an old version and "
          "something that is not one") {
    runtime::Game original = fresh();
    original.load(0);
    const std::vector<std::uint8_t> bytes = original.save();

    runtime::Game other(
        script::load_script(small +
                            "register.entity('t:extra', { components = {} })"),
        4);
    const auto wrong = other.restore(bytes);
    REQUIRE_FALSE(wrong.has_value());
    CHECK(wrong.error().find("another game") != std::string::npos);

    std::vector<std::uint8_t> old = bytes;
    old[4] = 99;
    runtime::Game a = fresh();
    CHECK_FALSE(a.restore(old).has_value());

    std::vector<std::uint8_t> not_ours = bytes;
    not_ours[0] = 'X';
    runtime::Game b = fresh();
    CHECK(b.restore(not_ours).error().find("not a saved game") !=
          std::string::npos);
    runtime::Game c = fresh();
    CHECK_FALSE(c.restore({}).has_value());
}

TEST_CASE("a game that has run or has entities does not take a saved one") {
    runtime::Game original = fresh();
    original.load(0);
    const auto bytes = original.save();
    runtime::Game with_entities = fresh();
    with_entities.load(0);
    CHECK(with_entities.restore(bytes).error().find("not new") !=
          std::string::npos);
    runtime::Game ran = fresh();
    ran.tick();
    CHECK_FALSE(ran.restore(bytes).has_value());
}

TEST_CASE("a saved game that is cut anywhere is refused, whole") {
    runtime::Game original = fresh();
    original.load(0);
    for (int i = 0; i < 12; ++i) {
        original.tick();
    }
    const auto bytes = original.save();
    for (std::size_t length = 0; length < bytes.size(); ++length) {
        CAPTURE(length);
        runtime::Game copy = fresh();
        const auto cut = std::span<const std::uint8_t>(bytes).first(length);
        CHECK_FALSE(copy.restore(cut).has_value());
    }
    std::vector<std::uint8_t> longer = bytes;
    longer.push_back(0);
    runtime::Game copy = fresh();
    CHECK_FALSE(copy.restore(longer).has_value());
}

TEST_CASE("a saved game that is damaged anywhere never breaks the game that "
          "reads it") {
    runtime::Game original = fresh();
    original.load(0);
    for (int i = 0; i < 12; ++i) {
        original.tick();
    }
    const auto bytes = original.save();
    std::mt19937 random(11);
    int taken = 0;
    for (int round = 0; round < 3000; ++round) {
        std::vector<std::uint8_t> damaged = bytes;
        const int flips = 1 + static_cast<int>(random() % 4);
        for (int f = 0; f < flips; ++f) {
            damaged[random() % damaged.size()] =
                static_cast<std::uint8_t>(random());
        }
        runtime::Game copy = fresh();
        if (copy.restore(damaged).has_value()) {
            ++taken;
            // what was accepted is a game that can run
            for (int i = 0; i < 20; ++i) {
                copy.tick();
            }
        }
    }
    // some changes (a value of a field) are still a game; most are not
    CHECK(taken < 3000);
}

TEST_CASE("a saved game cannot ask for more than it has") {
    runtime::Game original = fresh();
    original.load(0);
    auto bytes = original.save();
    // the capacity field is after the magic, version, fingerprint and tick
    constexpr std::size_t capacity_at = 4 + 1 + 4 + 8;
    bytes[capacity_at + 3] = 0x7f; // two billion
    runtime::Game copy = fresh();
    CHECK_FALSE(copy.restore(bytes).has_value());
}

TEST_CASE("an entity goes out of one game and into another, as it was") {
    runtime::Game from(script::load_packages("tests/fixtures/arena/packages"),
                       8);
    runtime::Game to(script::load_packages("tests/fixtures/arena/packages"), 8);
    from.load(0);
    to.load(0);
    const auto walker =
        content::find_named(from.content().entities, "arena:walker").value();
    const ecs::Entity player = from.spawn(walker);
    from.press(content::Key::w, true, player);
    for (int i = 0; i < 30; ++i) {
        from.tick();
    }
    const auto bytes = from.export_entity(player);
    const auto made = to.import_entity(bytes);
    REQUIRE(made.has_value());
    // another game, so another id; the type, state and values are the same
    const auto &components = from.content().components;
    const auto position =
        content::find_named(components, "engine:position").value();
    const auto self = content::find_named(components, "engine:self");
    CHECK(to.state(*made) == from.state(player));
    for (std::size_t axis = 0; axis < 3; ++axis) {
        CHECK(to.world().value(*made, position, axis) ==
              from.world().value(player, position, axis));
    }
    CHECK(to.name(*made) == "arena:walker");
    (void)self;
    // it goes on walking there, as it would have here
    for (int i = 0; i < 30; ++i) {
        from.tick();
        to.tick();
    }
    for (std::size_t axis = 0; axis < 3; ++axis) {
        CHECK(to.world().value(*made, position, axis) ==
              from.world().value(player, position, axis));
    }
}

TEST_CASE("an entity that is not one is refused and nothing is made") {
    runtime::Game game(script::load_packages("tests/fixtures/arena/packages"),
                       8);
    game.load(0);
    const auto walker =
        content::find_named(game.content().entities, "arena:walker").value();
    const ecs::Entity player = game.spawn(walker);
    const auto good = game.export_entity(player);
    CHECK_FALSE(game.import_entity({}).has_value());
    auto longer = good;
    longer.push_back(0);
    CHECK_FALSE(game.import_entity(longer).has_value());
    for (std::size_t length = 0; length < good.size(); ++length) {
        CHECK_FALSE(game.import_entity(
                            std::span<const std::uint8_t>(good).first(length))
                        .has_value());
    }
    auto bad_type = good;
    bad_type[5] = 0x7f;
    CHECK_FALSE(game.import_entity(bad_type).has_value());
    // a state that does not exist: the last four bytes are the state
    auto bad_state = good;
    bad_state[bad_state.size() - 1] = 0x40;
    CHECK_FALSE(game.import_entity(bad_state).has_value());
    std::mt19937 random(3);
    std::size_t made = 0;
    for (int round = 0; round < 2000; ++round) {
        auto damaged = good;
        damaged[random() % damaged.size()] =
            static_cast<std::uint8_t>(random());
        if (game.import_entity(damaged).has_value()) {
            ++made;
            game.tick(); // and what was made can run
        }
    }
    CHECK(made < 2000);
    // refused ones made nothing: 1 scene entity, the player, and those made
    std::vector<runtime::EntityView> views;
    game.snapshot(views);
    CHECK(views.size() == 2 + made);
}
