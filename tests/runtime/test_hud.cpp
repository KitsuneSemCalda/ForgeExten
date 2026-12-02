#include <doctest/doctest.h>

#include "runtime/game.hpp"
#include "script/script.hpp"

#include <string>
#include <vector>

using namespace forgeexten;

// Lines of text about an entity, for the window (ADR 0032).

namespace {

const std::string field_script = R"(
register.component("t:stats", { hp = 7, gold = 12 })
register.machine("t:m", { initial = "a", states = { a = {} } })
register.entity("t:hero", { components = { ["t:stats"] = {} }, machine = "t:m" })
register.hud("t:hud", { entity = "t:hero", lines = { "Vida {hp}, ouro {gold}", "Fôlego {hp%}%" } })
register.scene("t:s", { entities = {
    { name = "first", type = "t:hero" },
    { name = "second", type = "t:hero", values = { ["t:stats"] = { hp = 1 } } },
} })
)";

std::string error_of(const std::string &source) {
    try {
        script::load_script(source);
    } catch (const std::exception &error) {
        return error.what();
    }
    return "";
}

std::string said(runtime::Game &game, std::size_t line, ecs::Entity entity) {
    fmt::memory_buffer out;
    const content::Hud &hud = *game.content().hud;
    game.describe(hud.lines[line], entity,
                  static_cast<std::uint32_t>(hud.entity), out);
    return std::string(out.data(), out.size());
}

} // namespace

TEST_CASE("the hud tells the values of the first entity of its type") {
    runtime::Game game(script::load_script(field_script), 8);
    game.load(0);
    const std::vector<ecs::Entity> made = game.spawned();
    const auto entity = game.hud_entity();
    REQUIRE(entity.has_value());
    CHECK(*entity == made[0]);
    CHECK(said(game, 0, *entity) == "Vida 7, ouro 12");
    CHECK(said(game, 1, *entity) == "Fôlego 700%");
    // the next one when it is gone, with its own values
    REQUIRE(game.world().destroy(made[0]).has_value());
    CHECK(game.hud_entity() == made[1]);
    CHECK(said(game, 0, *game.hud_entity()) == "Vida 1, ouro 12");
    REQUIRE(game.world().destroy(made[1]).has_value());
    CHECK(game.hud_entity() == std::nullopt);
}

TEST_CASE("without a hud there is no entity for it") {
    runtime::Game game(script::load_script("register.component('t:c', {})"), 4);
    CHECK(game.hud_entity() == std::nullopt);
}

TEST_CASE("the hud is checked at boot") {
    const std::string base = R"(
register.component("t:stats", { hp = 7 })
register.machine("t:m", { initial = "a", states = { a = {} } })
register.entity("t:hero", { components = { ["t:stats"] = {} }, machine = "t:m" })
register.entity("t:rock", { components = { ["t:stats"] = {} } })
)";
    const auto fails = [&](const std::string &text, const std::string &want) {
        const std::string error = error_of(base + text);
        CAPTURE(error);
        return error.find(want) != std::string::npos;
    };
    CHECK(error_of(base + "register.hud('t:h', { entity = 't:hero', lines = "
                          "{ 'Vida {hp}' } })")
              .empty());
    CHECK(fails("register.hud('t:h', { entity = 't:nobody', lines = { 'a' } })",
                "unknown entity"));
    CHECK(fails("register.hud('t:h', { entity = 't:rock', lines = { 'a' } })",
                "no machine"));
    CHECK(fails("register.hud('t:h', { entity = 't:hero', lines = {} })",
                "needs 1 to 8 lines"));
    CHECK(fails("register.hud('t:h', { entity = 't:hero', lines = { 'a', 'b', "
                "'c', 'd', 'e', 'f', 'g', 'h', 'i' } })",
                "needs 1 to 8 lines"));
    CHECK(fails("register.hud('t:h', { entity = 't:hero', lines = "
                "{ 'Vida {nope}' } })",
                "no field 'nope'"));
    CHECK(fails("register.hud('t:h', { entity = 't:hero', lines = { 'a' } })"
                "register.hud('t:i', { entity = 't:hero', lines = { 'b' } })",
                "only one hud"));
}
