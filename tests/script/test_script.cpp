#include <doctest/doctest.h>

#include "script/script.hpp"

#include <stdexcept>
#include <string>

using namespace forgeexten;

namespace {

const std::string header = R"(
register.component("t:c", { n = 1, b = false })
register.component("t:tag", {})
)";

std::string entity(const std::string &components) {
    return "register.entity('t:e', { components = { " + components + " } })";
}

std::string system_script(const std::string &body) {
    return "register.system('t:s', { " + body + " })";
}

const std::string swing =
    "behavior.swing { value = 'c.n', closed = 'c.n', open = 'c.n', "
    "speed = 'c.n', opening = 'c.b', moving = 'c.b' }";

std::string scene(const std::string &body) {
    return "register.scene('t:s', { ticks = 1, " + body + " })";
}

std::string error_of(const std::string &script) {
    try {
        script::load_script(header + script);
    } catch (const std::exception &error) {
        return error.what();
    }
    return "";
}

} // namespace

TEST_CASE("registrations are copied into C++ values") {
    const content::Content content = script::load_script(
        header + entity("['t:c'] = { n = 5, b = true }, ['t:tag'] = {}") +
        system_script("with = { c = 't:c' }, without = { 't:tag' }, run = " +
                      swing) +
        "register.scene('t:s', { ticks = 3, entities = { "
        "{ name = 'a', type = 't:e' }, { name = 'b', type = 't:e' } }, "
        "events = { { tick = 2, name = 't:go', target = 'b' }, "
        "{ tick = 2, name = 't:go' } } })");

    REQUIRE(content.components.size() == 2);
    CHECK(content.components[0].fields[0].name == "b");
    CHECK(content.components[0].fields[1].initial == 1.0f);
    CHECK(content.entities[0].components[0].values ==
          std::vector<float>{1.0f, 5.0f});
    CHECK(content.systems[0].without == std::vector<ecs::ComponentId>{1});
    CHECK(content.scenes[0].entities.size() == 2);
    CHECK(content.scenes[0].events[0].target == 1u);
    CHECK_FALSE(content.scenes[0].events[1].target.has_value());
    CHECK(content.events[content.scenes[0].events[0].event] == "t:go");
}

TEST_CASE("invalid registrations stop the boot with a message") {
    const std::string with = "with = { c = 't:c' }, ";
    const struct {
        std::string script;
        const char *expected;
    } cases[] = {
        {"register.component('thing', {})", "namespace:name"},
        {"register.component('t:Thing', {})", "namespace:name"},
        {"register.component('a:b:c', {})", "namespace:name"},
        {"register.component(7, {})", "must be a string"},
        {"register.component('t:c', {})", "already registered"},
        {"register.component('t:x')", "must be a table"},
        {"register.component('t:x', { n = '1' })", "must be a number"},
        {"register.component('t:x', { n = 0/0 })", "must be finite"},
        {"register.component('t:x', { n = 1e300 })", "must be finite"},
        {"register.component('t:x', { 1 })", "not a string"},
        {entity("['t:nope'] = {}"), "unknown component 't:nope'"},
        {entity("['t:c'] = { m = 1 }"), "unknown key 'm'"},
        {entity("['t:c'] = { b = 1 }"), "must be a boolean"},
        {entity("['t:c'] = 3"), "must be a table"},
        {"register.entity('t:e', { components = {}, x = 1 })",
         "unknown key 'x'"},
        {system_script("run = " + swing), ".with must be a table"},
        {system_script("with = {}, run = behavior.add('t:tag')"),
         "at least one"},
        {system_script(with + "run = {}"), "must be a behavior"},
        {system_script(with + "run = behavior.add('t:no')"),
         "unknown component"},
        {system_script(with + "run = behavior.toggle { field = 'c.n' }"),
         "boolean field"},
        {system_script(with + "run = behavior.toggle { field = 'd.b' }"),
         "alias.field"},
        {system_script(with + "run = behavior.toggle { field = 'c.z' }"),
         "has no field 'z'"},
        {system_script(with + "run = behavior.toggle {}"), "is required"},
        {system_script(with + "run = behavior.toggle { feild = 'c.b' }"),
         "unknown key 'feild'"},
        {system_script("on = 't:go', " + with + "run = " + swing),
         "cannot have 'on'"},
        {system_script(with + "run = " + swing) + entity("['t:c'] = { n = 0 }"),
         "greater than zero"},
        {"register.scene('t:s', { ticks = 1.5, entities = {} })", "integer"},
        {scene("entities = { 't:e' }"), "must be a table"},
        {scene("entities = { { name = 'a', type = 't:no' } }"),
         "unknown entity"},
        {scene("entities = { { type = 't:e' } }"), ".name must be a string"},
        {scene("entities = { { name = 'A', type = 't:e' } }"), "must use a-z"},
        {entity("") + scene("entities = { { name = 'a', type = 't:e' }, "
                            "{ name = 'a', type = 't:e' } }"),
         "used twice"},
        {scene("entities = {}, events = { { tick = 0, name = 't:go', "
               "target = 'a' } }"),
         "unknown target"},
        {scene("entities = { x = 1 }"), "must be a list"},
    };
    for (const auto &test : cases) {
        CAPTURE(test.script);
        const std::string error = error_of(test.script);
        CAPTURE(error);
        CHECK(error.find(test.expected) != std::string::npos);
    }
}

TEST_CASE("fields cannot be supplied through a metatable") {
    const content::Content content = script::load_script(
        header +
        entity("['t:c'] = setmetatable({}, { __index = { n = 45 } })"));
    CHECK(content.entities[0].components[0].values[1] == 1.0f);
}
