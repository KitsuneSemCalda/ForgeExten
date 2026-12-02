#include <doctest/doctest.h>

#include "content/fingerprint.hpp"
#include "script/script.hpp"

#include <string>

using namespace forgeexten;

// Zones: the parts of the world that one process runs each (ADR 0037).

namespace {

// A player that can go up and come back, over three floors.
const std::string floors = R"(
register.machine("t:walker", {
    initial = "idle",
    states = {
        idle = { on = { ["t:up_down"] = "going_up", ["t:down_down"] = "going_down", ["t:arrived"] = "idle" } },
        going_up = { emit = "t:go_up" },
        going_down = { emit = "t:go_down" },
    },
})
register.entity("t:walker", { components = {}, machine = "t:walker" })
register.controls("t:keys", { entity = "t:walker", keys = {
    w = { down = "t:up_down" }, s = { down = "t:down_down" } } })
register.scene("t:one", { entities = {} })
register.scene("t:two", { entities = {} })
register.scene("t:three", { entities = {} })
)";

std::string error_of(const std::string &source) {
    try {
        script::load_script(source);
    } catch (const std::exception &error) {
        return error.what();
    }
    return "";
}

bool fails(const std::string &zones, const std::string &text) {
    const std::string error = error_of(floors + zones);
    CAPTURE(error);
    return error.find(text) != std::string::npos;
}

} // namespace

TEST_CASE(
    "zones know their scene, their neighbors, their exits and their arrival") {
    const content::Content content = script::load_script(floors + R"(
register.zone("t:ground", { scene = "t:one", neighbors = { "t:upper" },
    exits = { ["t:go_up"] = "t:upper" } })
register.zone("t:upper", { scene = "t:two", neighbors = { "t:ground", "t:top" },
    exits = { ["t:go_down"] = "t:ground", ["t:go_up"] = "t:top" }, arrive = "t:arrived" })
register.zone("t:top", { scene = "t:three", neighbors = { "t:upper" } })
)");
    REQUIRE(content.zones.size() == 3);
    const content::Zone &upper = content.zones[1];
    CHECK(upper.name == "t:upper");
    CHECK(content.scenes[upper.scene].name == "t:two");
    CHECK(upper.neighbors == std::vector<std::size_t>{0, 2});
    REQUIRE(upper.exits.size() == 2);
    CHECK(content.events[upper.exits[0].first] == "t:go_down");
    CHECK(upper.exits[0].second == 0);
    REQUIRE(upper.arrive.has_value());
    CHECK(content.events[*upper.arrive] == "t:arrived");
    CHECK_FALSE(content.zones[0].arrive.has_value());
}

TEST_CASE("zones are checked at boot") {
    const std::string two = R"(
register.zone("t:a", { scene = "t:one", neighbors = { "t:b" }, exits = { ["t:go_up"] = "t:b" } })
)";
    CHECK(
        error_of(
            floors + two +
            "register.zone('t:b', { scene = 't:two', neighbors = { 't:a' } })")
            .empty());
    CHECK(fails("register.zone('t:z', { scene = 't:nowhere' })",
                "unknown scene"));
    CHECK(fails("register.zone('t:a', { scene = 't:one' })"
                "register.zone('t:b', { scene = 't:one' })",
                "another zone starts with the scene"));
    CHECK(fails(
        "register.zone('t:a', { scene = 't:one', neighbors = { 't:ghost' } })",
        "unknown zone 't:ghost'"));
    CHECK(fails(
        "register.zone('t:a', { scene = 't:one', neighbors = { 't:a' } })",
        "not its own neighbor"));
    CHECK(fails("register.zone('t:a', { scene = 't:one', neighbors = { 't:b', "
                "'t:b' } })"
                "register.zone('t:b', { scene = 't:two' })",
                "twice"));
    CHECK(fails("register.zone('t:a', { scene = 't:one', neighbors = {}, "
                "exits = { ['t:go_up'] = 't:b' } })"
                "register.zone('t:b', { scene = 't:two' })",
                "is not a neighbor"));
    CHECK(
        fails("register.zone('t:a', { scene = 't:one', neighbors = { 't:b' }, "
              "exits = { ['t:nobody_emits'] = 't:b' } })"
              "register.zone('t:b', { scene = 't:two' })",
              "never emits"));
    CHECK(
        fails("register.zone('t:a', { scene = 't:one', neighbors = { 't:b' }, "
              "arrive = 't:nobody_hears' })"
              "register.zone('t:b', { scene = 't:two' })",
              "does not hear"));
    CHECK(
        fails("register.zone('t:a', { scene = 't:one', speed = 3 })", "speed"));
    // without controls nobody can be a player
    const std::string error =
        error_of("register.scene('t:s', { entities = {} })"
                 "register.zone('t:a', { scene = 't:s' })");
    CHECK(error.find("need register.controls") != std::string::npos);
}

TEST_CASE("the zones are part of what makes a game the same game") {
    const std::string zones = "register.zone('t:a', { scene = 't:one' })"
                              "register.zone('t:b', { scene = 't:two' })";
    const auto plain = content::fingerprint(script::load_script(floors));
    const auto with = content::fingerprint(script::load_script(floors + zones));
    const auto renamed = content::fingerprint(script::load_script(
        floors + "register.zone('t:a', { scene = 't:one' })"
                 "register.zone('t:c', { scene = 't:two' })"));
    CHECK(plain != with);
    CHECK(with != renamed);
    CHECK(with == content::fingerprint(script::load_script(floors + zones)));
}
