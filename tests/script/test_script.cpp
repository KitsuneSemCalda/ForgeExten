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

const std::string move =
    "behavior.move { value = 'c.n', to = 'c.n', speed = 'c.n' }";

std::string machine(const std::string &body) {
    return "register.machine('t:m', { " + body + " })";
}

std::string state(const std::string &body) {
    return machine("with = { c = 't:c' }, initial = 'a', states = { a = { " +
                   body + " } }");
}

std::string rule(const std::string &body) {
    return "register.rule('t:r', { " + body + " })";
}

std::string scene(const std::string &body) {
    return "register.scene('t:s', { " + body + " })";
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
        header +
        machine("with = { c = 't:c' }, initial = 'b', states = { "
                "a = { emit = 't:done' }, b = { on = { ['t:go'] = 'a' }, "
                "run = " +
                move + ", done = 'a' } }") +
        "register.entity('t:e', { components = { ['t:c'] = { n = 5, "
        "b = true }, ['t:tag'] = {} }, machine = 't:m' })" +
        system_script("with = { c = 't:c' }, without = { 't:tag' }, run = " +
                      move) +
        rule("on = 't:done', send = 't:go', to = 't:e'") +
        "register.scene('t:s', { entities = { "
        "{ name = 'a', type = 't:e' }, { name = 'b', type = 't:e' } }, "
        "events = { { tick = 2, name = 't:go', target = 'b' }, "
        "{ tick = 2, name = 't:go' } } })");

    REQUIRE(content.components.size() == 2);
    CHECK(content.components[0].fields[0].name == "b");
    CHECK(content.components[0].fields[1].initial == 1.0f);
    CHECK(content.entities[0].components[0].values ==
          std::vector<float>{1.0f, 5.0f});
    CHECK(content.entities[0].machine == 0u);
    CHECK(content.systems[0].without == std::vector<ecs::ComponentId>{1});
    REQUIRE(content.machines[0].states.size() == 2);
    CHECK(content.machines[0].initial == 1u);
    CHECK(content.machines[0].states[1].transitions[0].target == 0u);
    CHECK(content.machines[0].states[1].done == 0u);
    CHECK(content.events[*content.machines[0].states[0].emit] == "t:done");
    const auto &send = std::get<content::SendAction>(content.rules[0].action);
    CHECK(content.events[send.event] == "t:go");
    CHECK(send.to == 0);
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
        {"register.component('t:x', { n = {} })", "must be a number"},
        {"register.component('t:x', { n = string.rep('a', 65) })",
         "longer than 64 bytes"},
        {"register.component('t:x', { n = 'a\\nb' })", "control characters"},
        {"register.component('t:x', { n = 'a' }) "
         "register.entity('t:e', { components = { ['t:x'] = { n = 1 } } })",
         "must be a string"},
        {"register.component('t:x', { n = 'a' }) "
         "register.system('t:s', { with = { x = 't:x' }, run = "
         "behavior.move { value = 'x.n', to = 'x.n', speed = 'x.n' } })",
         "number field"},
        {"register.component('t:x', { n = 0/0 })", "must be finite"},
        {"register.component('t:x', { n = 1e300 })", "must be finite"},
        {"register.component('t:x', { 1 })", "not a string"},
        {entity("['t:nope'] = {}"), "unknown component 't:nope'"},
        {entity("['t:c'] = { m = 1 }"), "unknown key 'm'"},
        {entity("['t:c'] = { b = 1 }"), "must be a boolean"},
        {entity("['t:c'] = 3"), "must be a table"},
        {"register.entity('t:e', { components = {}, x = 1 })",
         "unknown key 'x'"},
        {system_script("run = " + move), ".with must be a table"},
        {system_script("with = {}, run = " + move), "at least one"},
        {system_script(with + "run = {}"), "must be a behavior"},
        {system_script("with = { c = 't:no' }, run = " + move),
         "unknown component"},
        {system_script("on = 't:go', " + with + "run = " + move),
         "unknown key 'on'"},
        {system_script(with + "run = behavior.toggle {}"), "toggle"},
        {system_script(with + "run = behavior.move { value = 'c.b', "
                              "to = 'c.n', speed = 'c.n' }"),
         "number field"},
        {system_script(with + "run = behavior.move { value = 'd.n' }"),
         "alias.field"},
        {system_script(with + "run = behavior.move { value = 'c.z' }"),
         "has no field 'z'"},
        {system_script(with + "run = behavior.move {}"), "is required"},
        {system_script(with + "run = behavior.set { value = 'c.n', "
                              "to = 'c.n' }"),
         "only move and step can run in a system"},
        {system_script(with + "run = behavior.add { value = 'c.n', "
                              "by = 'c.n' }"),
         "only move and step can run in a system"},
        {state("run = behavior.set { value = 'c.n', to = 'c.n' }"),
         "needs done"},
        {state("run = behavior.add { value = 'c.n', by = 'c.n' }"),
         "needs done"},
        {state("run = behavior.set { value = 'c.n' }, done = 'a'"),
         "is required"},
        {state("run = behavior.add { value = 'c.n' }, done = 'a'"),
         "is required"},
        {state("run = behavior.add { value = 'c.n', by = 'c.b' }, done = 'a'"),
         "number field"},
        {state("run = behavior.set { value = 'c.n', to = 'c.n', "
               "by = 'c.n' }, done = 'a'"),
         "unknown key 'by'"},
        {state("run = behavior.add { value = 'c.n', by = 'c.n', "
               "speed = 'c.n' }, done = 'a'"),
         "unknown key 'speed'"},
        {system_script(with + "run = behavior.move { vale = 'c.n' }"),
         "unknown key 'vale'"},
        {system_script(with + "run = " + move) + entity("['t:c'] = { n = 0 }"),
         "greater than zero"},
        {state("run = " + move) + entity("['t:c'] = { n = 0 }"),
         "greater than zero"},
        {state("emit = { name = 't:x' }"), ".carry must be a string"},
        {state("emit = { carry = 'c.n' }"), ".name must be a string"},
        {state("emit = { name = 't:x', carry = 'c.b' }"), "number field"},
        {state("on = { ['t:x'] = { to = 'a' } }"), ".store must be a string"},
        {state("on = { ['t:x'] = { to = 'z', store = 'c.n' } }"),
         "unknown state 'z'"},
        {state("on = { ['t:x'] = { to = 'a', store = 'c.z' } }"),
         "has no field 'z'"},
        {"register.message('t:x', 'a {n')", "braces hold a field name"},
        {"register.message('t:x', 'a {%}')", "braces hold a field name"},
        {"register.activity('t:no', 'a', 'x')", "unknown machine"},
        {"register.calendar('t:c', { ticks_per_day = 0, days_per_year = 1 })",
         "whole number"},
        {"register.calendar('t:c', { ticks_per_day = 24 })", "days_per_year"},
        {"register.calendar('t:c', { ticks_per_day = 24, days_per_year = 1.5 "
         "})",
         "whole number"},
        {"register.calendar('t:c', { ticks_per_day = 24, days_per_year = 1, "
         "text = '{month}' })",
         "year, day and hour"},
        {"register.calendar('t:c', { ticks_per_day = 1, days_per_year = 1 }) "
         "register.calendar('t:d', { ticks_per_day = 1, days_per_year = 1 })",
         "only one calendar"},
        {state("") + " register.activity('t:m', 'z', 'x')",
         "unknown state 'z'"},
        {state("") + " register.activity('t:m', 'a', 'x') "
                     "register.activity('t:m', 'a', 'y')",
         "already registered"},
        {state("") + " register.entity('t:e', { components = { ['t:c'] = {} }, "
                     "machine = 't:m' }) register.activity('t:m', 'a', '{z}')",
         "has no field 'z'"},
        {state("") + " register.entity('t:e', { components = { ['t:c'] = {} }, "
                     "machine = 't:m' }) register.activity('t:m', 'a', '{b%}')",
         "number field"},
        {"register.message('t:x', 'a } b')", "braces hold a field name"},
        {"register.message('t:x', string.rep('a', 161))",
         "longer than 160 bytes"},
        {"register.message('t:x', 'a\\nb')", "control characters"},
        {"register.message('t:x', 'a') register.message('t:x', 'b')",
         "already registered"},
        {state("emit = 't:x'") +
             " register.entity('t:e', { components = { ['t:c'] = {} }, "
             "machine = 't:m' }) register.message('t:x', '{z}')",
         "has no field 'z'"},
        {state("when = 1"), "must be a"},
        {state("when = { { value = 'c.n', to = 'a' } }"),
         "exactly one of at_least and at_most"},
        {state("when = { { value = 'c.n', at_least = 'c.n', "
               "at_most = 'c.n', to = 'a' } }"),
         "exactly one of at_least and at_most"},
        {state("when = { { at_least = 'c.n', to = 'a' } }"),
         "value is required"},
        {state("when = { { value = 'c.b', at_least = 'c.n', to = 'a' } }"),
         "number field"},
        {state("when = { { value = 'c.n', at_most = 'c.z', to = 'a' } }"),
         "has no field 'z'"},
        {state("when = { { value = 'c.n', at_most = 'c.n' } }"),
         ".to must be a string"},
        {state("when = { { value = 'c.n', at_most = 'c.n', to = 'z' } }"),
         "unknown state 'z'"},
        {state("when = { { value = 'c.n', above = 'c.n', to = 'a' } }"),
         "unknown key 'above'"},
        {state("destroy = true, when = {}"), "nor when"},
        {machine("initial = 'a'"), ".states must be a table"},
        {machine("states = { a = {} }"), ".initial must be a string"},
        {machine("initial = 'b', states = { a = {} }"), "unknown state 'b'"},
        {machine("initial = 'A', states = { A = {} }"), "must use a-z"},
        {state("on = { go = 'a' }"), "namespace:name"},
        {state("on = { ['t:go'] = 'z' }"), "unknown state 'z'"},
        {state("done = 'a'"), "done needs run"},
        {state("run = " + move + ", done = 'z'"), "unknown state 'z'"},
        {state("emit = 'x'"), "namespace:name"},
        {state("exit = 't:x'"), "unknown key 'exit'"},
        {machine("initial = 'a', states = { a = { run = " + move + " } }"),
         "alias.field"},
        {"register.entity('t:e', { components = {}, machine = 't:no' })",
         "unknown machine"},
        {state("") +
             "register.entity('t:e', { components = {}, machine = 't:m' })",
         "needs t:c"},
        {rule("on = 't:a', send = 't:b', to = 't:no'"), "unknown entity"},
        {entity("") + rule("on = 't:a', send = 't:b', to = 't:e'"),
         "has no machine"},
        {rule("send = 't:b', to = 't:e'"), ".on must be a string"},
        {rule("on = 't:a', send = 't:b', to = 't:e', x = 1"),
         "unknown key 'x'"},
        {"register.scene('t:s', { ticks = 1, entities = {} })",
         "unknown key 'ticks'"},
        {scene("entities = {}, events = { { tick = 1.5, name = 't:go' } }"),
         "integer"},
        {rule("on = 't:a'"), "exactly one of"},
        {entity("") + rule("on = 't:a', spawn = 't:e', scene = 't:s'"),
         "exactly one of"},
        {entity("") + rule("on = 't:a', spawn = 't:e', to = 't:e'"),
         "only goes with send"},
        {rule("on = 't:a', spawn = 't:no'"), "unknown entity"},
        {rule("on = 't:a', scene = 't:no'"), "unknown scene"},
        {state("destroy = 1"), "must be a boolean"},
        {state("destroy = true, run = " + move), "has no on, run or done"},
        {state("destroy = true, on = {}"), "has no on, run or done"},
        {state("destroy = true"), "cannot be a destroy state"},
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

TEST_CASE("engine:position exists when named, and its namespace is taken") {
    CHECK(script::load_script(header).components.size() == 2);
    const content::Content content = script::load_script(
        header + entity("['engine:position'] = { z = 3 }") +
        "register.system('t:walk', { with = { p = 'engine:position', "
        "c = 't:c' }, run = behavior.move { value = 'p.x', to = 'p.z', "
        "speed = 'c.n' } })" +
        "register.entity('t:f', { components = { ['engine:position'] = "
        "{ z = 1 } } })");
    REQUIRE(content.components.size() == 3);
    CHECK(content.components[2].name == content::position_component);
    CHECK(content.entities[0].components[0].values ==
          std::vector<float>{0.0f, 0.0f, 3.0f});
    CHECK(error_of("register.component('engine:position', {})")
              .find("reserved") != std::string::npos);
}

TEST_CASE("fields cannot be supplied through a metatable") {
    const content::Content content = script::load_script(
        header +
        entity("['t:c'] = setmetatable({}, { __index = { n = 45 } })"));
    CHECK(content.entities[0].components[0].values[1] == 1.0f);
}

TEST_CASE("text fields are kept once and entities can have their own") {
    const content::Content content = script::load_script(
        "register.component('t:p', { name = '', family = 'Silva' }) "
        "register.entity('t:a', { components = { "
        "['t:p'] = { name = 'Ana' } } }) "
        "register.entity('t:b', { components = { "
        "['t:p'] = { name = 'João', family = 'Ana' } } })");
    const auto text = [&](std::size_t entity, std::size_t field) {
        const float value =
            content.entities[entity].components[0].values[field];
        return content.texts[static_cast<std::size_t>(value)];
    };
    REQUIRE(content.components[0].fields[0].type == content::FieldType::text);
    CHECK(text(0, 0) == "Silva"); // fields are sorted: family, name
    CHECK(text(0, 1) == "Ana");
    CHECK(text(1, 0) == "Ana");
    CHECK(text(1, 1) == "João");
    CHECK(content.texts ==
          std::vector<std::string>{"", "Silva", "Ana", "João"});
}

namespace {

// A scene of many entities, named e1 to e5000, and what follows in `tail`.
std::string big_scene(const std::string &extra_entity,
                      const std::string &tail) {
    return entity("") + R"lua(
local list = {}
for i = 1, 5000 do list[i] = { name = "e" .. i, type = "t:e" } end
)lua" + extra_entity +
           "register.scene('t:big', { entities = list, events = { " + tail +
           " } })";
}

} // namespace

TEST_CASE("a large scene finds its names and targets") {
    const content::Content content = script::load_script(
        header + big_scene("",
                           "{ tick = 0, name = 't:go', target = 'e1' }, "
                           "{ tick = 1, name = 't:go', target = 'e5000' }"));
    REQUIRE(content.scenes[0].entities.size() == 5000);
    REQUIRE(content.scenes[0].events.size() == 2);
    CHECK(content.scenes[0].events[0].target == 0u);
    CHECK(content.scenes[0].events[1].target == 4999u);
}

TEST_CASE("a large scene still refuses a repeated name and an unknown target") {
    CHECK(
        error_of(big_scene("list[5001] = { name = 'e1', type = 't:e' }\n", ""))
            .find("name 'e1' is used twice") != std::string::npos);
    CHECK(error_of(big_scene("", "{ tick = 0, name = 't:go', "
                                 "target = 'e5001' }"))
              .find("unknown target 'e5001'") != std::string::npos);
}
