#include "registry.hpp"

#include <sol/sol.hpp>

#include <cmath>
#include <initializer_list>
#include <stdexcept>

namespace {

[[noreturn]] void fail(const std::string &message) {
    throw std::runtime_error("register.entity: " + message);
}

sol::table expect_table(const sol::object &value, const std::string &what) {
    if (value.get_type() != sol::type::table) {
        fail(what + " must be a table");
    }
    return value.as<sol::table>();
}

void reject_unknown_keys(const sol::table &table, const std::string &what,
                         std::initializer_list<std::string_view> known) {
    for (const auto &[key, value] : table) {
        if (key.get_type() != sol::type::string) {
            fail(what + " has a key that is not a string");
        }
        const auto name = key.as<std::string_view>();
        bool found = false;
        for (const std::string_view candidate : known) {
            found = found || candidate == name;
        }
        if (!found) {
            fail(what + " has unknown key '" + std::string(name) + "'");
        }
    }
}

// raw_get ignores metatables, so a script cannot supply fields that
// reject_unknown_keys does not see.
sol::object field(const sol::table &table, std::string_view key) {
    return table.raw_get<sol::object>(key);
}

void read_number(const sol::table &table, const std::string &what,
                 std::string_view key, float &out) {
    const sol::object value = field(table, key);
    if (value.get_type() == sol::type::lua_nil) {
        return;
    }
    const std::string where = what + "." + std::string(key);
    if (value.get_type() != sol::type::number) {
        fail(where + " must be a number");
    }
    out = static_cast<float>(value.as<double>());
    if (!std::isfinite(out)) {
        fail(where + " must be finite");
    }
}

Rotation read_rotation(const sol::object &value, const std::string &what) {
    const sol::table table = expect_table(value, what);
    reject_unknown_keys(table, what, {"angle"});
    Rotation rotation;
    read_number(table, what, "angle", rotation.angle);
    return rotation;
}

Swing read_swing(const sol::object &value, const std::string &what) {
    const sol::table table = expect_table(value, what);
    reject_unknown_keys(table, what, {"closed_angle", "open_angle", "speed"});
    Swing swing;
    read_number(table, what, "closed_angle", swing.closed_angle);
    read_number(table, what, "open_angle", swing.open_angle);
    read_number(table, what, "speed", swing.speed);
    if (!(swing.speed > 0.0f)) {
        fail(what + ".speed must be greater than zero");
    }
    return swing;
}

bool is_name_part(std::string_view part) {
    return !part.empty() &&
           part.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") ==
               std::string_view::npos;
}

std::string read_name(const sol::object &value) {
    if (value.get_type() != sol::type::string) {
        fail("name must be a string");
    }
    const auto name = value.as<std::string>();
    const std::string_view view = name;
    const std::size_t colon = view.find(':');
    if (colon == std::string_view::npos ||
        !is_name_part(view.substr(0, colon)) ||
        !is_name_part(view.substr(colon + 1))) {
        fail("name '" + name +
             "' must be namespace:name, using a-z, 0-9 and _");
    }
    return name;
}

// Components are read in this order, never in pairs() order.
EntityDefinition read_definition(const sol::object &value,
                                 const std::string &name) {
    const sol::table table = expect_table(value, name);
    reject_unknown_keys(table, name, {"components"});
    const std::string what = name + ".components";
    const sol::table components =
        expect_table(field(table, "components"), what);
    reject_unknown_keys(components, what, {"rotation", "swing", "lock"});

    EntityDefinition definition;
    if (const auto rotation = field(components, "rotation");
        rotation.get_type() != sol::type::lua_nil) {
        definition.rotation = read_rotation(rotation, what + ".rotation");
    }
    if (const auto swing = field(components, "swing");
        swing.get_type() != sol::type::lua_nil) {
        definition.swing = read_swing(swing, what + ".swing");
        if (!definition.rotation) {
            fail(what + ".swing requires rotation");
        }
    }
    if (const auto lock = field(components, "lock");
        lock.get_type() != sol::type::lua_nil) {
        reject_unknown_keys(expect_table(lock, what + ".lock"), what + ".lock",
                            {});
        definition.lock = true;
    }
    return definition;
}

template <class Run> EntityRegistry load(Run &&run) {
    EntityRegistry registry;
    sol::state lua;
    lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string,
                       sol::lib::table);
    sol::table api = lua.create_named_table("register");
    api.set_function(
        "entity", [&registry](sol::object name, sol::object definition) {
            std::string key = read_name(name);
            if (registry.contains(key)) {
                fail("'" + key + "' is already registered");
            }
            EntityDefinition parsed = read_definition(definition, key);
            registry.emplace(std::move(key), parsed);
        });
    run(lua);
    return registry;
}

} // namespace

EntityRegistry load_script(std::string_view source) {
    return load([source](sol::state &lua) { lua.script(source); });
}

EntityRegistry load_script_file(const std::string &path) {
    return load([&path](sol::state &lua) { lua.script_file(path); });
}
