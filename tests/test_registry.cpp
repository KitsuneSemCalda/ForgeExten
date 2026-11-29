#include <doctest/doctest.h>

#include "registry.hpp"

#include <stdexcept>
#include <string>

namespace {

std::string components(const std::string &body) {
    return "register.entity('base:thing', { components = { " + body + " } })";
}

std::string error_of(const std::string &script) {
    try {
        load_script(script);
    } catch (const std::exception &error) {
        return error.what();
    }
    return "";
}

} // namespace

TEST_CASE("a definition is copied into C++ values") {
    const auto registry = load_script(components(
        "rotation = { angle = 5 }, swing = { closed_angle = 5, open_angle = "
        "-85, speed = 45 }, lock = {}"));
    const EntityDefinition &thing = registry.at("base:thing");
    CHECK(thing.rotation->angle == 5.0f);
    CHECK(thing.swing->closed_angle == 5.0f);
    CHECK(thing.swing->open_angle == -85.0f);
    CHECK(thing.swing->speed == 45.0f);
    CHECK(thing.lock);
}

TEST_CASE("missing fields and components take the C++ defaults") {
    const auto registry = load_script(components("rotation = {}, swing = {}"));
    const EntityDefinition &thing = registry.at("base:thing");
    CHECK(thing.rotation->angle == 0.0f);
    CHECK(thing.swing->open_angle == 90.0f);
    CHECK(thing.swing->speed == 180.0f);
    CHECK_FALSE(thing.lock);
}

TEST_CASE("invalid definitions stop the boot with a message") {
    const struct {
        std::string script;
        const char *expected;
    } cases[] = {
        {components("rotaton = {}"), "unknown key 'rotaton'"},
        {components("rotation = { angel = 1 }"), "unknown key 'angel'"},
        {components("rotation = { angle = '1' }"), "must be a number"},
        {components("rotation = { angle = 0/0 }"), "must be finite"},
        {components("rotation = { angle = 1e300 }"), "must be finite"},
        {components("rotation = {}, swing = { speed = 0 }"),
         "greater than zero"},
        {components("swing = {}"), "requires rotation"},
        {components("rotation = 3"), "must be a table"},
        {components("lock = { key = 1 }"), "unknown key 'key'"},
        {components("{}"), "not a string"},
        {"register.entity('base:thing', {})", "must be a table"},
        {"register.entity('base:thing')", "must be a table"},
        {"register.entity('base:thing', { components = {}, x = 1 })",
         "unknown key 'x'"},
        {"register.entity('thing', { components = {} })", "namespace:name"},
        {"register.entity('base:Thing', { components = {} })",
         "namespace:name"},
        {"register.entity('a:b:c', { components = {} })", "namespace:name"},
        {"register.entity(7, { components = {} })", "must be a string"},
        {components("") + "\n" + components(""), "already registered"},
    };
    for (const auto &test : cases) {
        CAPTURE(test.script);
        CHECK(error_of(test.script).find(test.expected) != std::string::npos);
    }
}

TEST_CASE("fields cannot be supplied through a metatable") {
    const auto registry = load_script(components(
        "rotation = setmetatable({}, { __index = { angle = 45 } })"));
    CHECK(registry.at("base:thing").rotation->angle == 0.0f);
}

TEST_CASE("the shipped door script registers a working door") {
    const auto registry = load_script_file("scripts/door.lua");
    Game game(1);
    const Entity door = spawn(game, registry.at("base:door"));
    CHECK(interact(game.world, door));
}
