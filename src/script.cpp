#include "script.hpp"

#include <sol/sol.hpp>

#include <cmath>
#include <initializer_list>
#include <map>
#include <stdexcept>

namespace {

constexpr double max_ticks = 1000000;

// What behavior.*() returns to the script, before register.system resolves the
// "alias.field" references.
struct BehaviorCall {
    std::string kind;
    std::map<std::string, std::string> arguments;
};

using Table = std::map<std::string, sol::object>;
using Aliases = std::map<std::string, ComponentId, std::less<>>;

[[noreturn]] void fail(const std::string &message) {
    throw std::runtime_error("register: " + message);
}

// A missing key yields an object with no Lua state, on which get_type()
// crashes.
sol::type type_of(const sol::object &value) {
    return value.valid() ? value.get_type() : sol::type::lua_nil;
}

bool is_nil(const sol::object &value) {
    return type_of(value) == sol::type::lua_nil;
}

// A table with string keys, sorted so that nothing depends on pairs() order.
// Iteration and raw_get ignore metatables.
Table read_table(const sol::object &value, const std::string &what) {
    if (type_of(value) != sol::type::table) {
        fail(what + " must be a table");
    }
    Table result;
    for (const auto &[key, item] : value.as<sol::table>()) {
        if (key.get_type() != sol::type::string) {
            fail(what + " has a key that is not a string");
        }
        result.emplace(key.template as<std::string>(), item);
    }
    return result;
}

std::vector<sol::object> read_list(const sol::object &value,
                                   const std::string &what) {
    if (type_of(value) != sol::type::table) {
        fail(what + " must be a list");
    }
    const sol::table table = value.as<sol::table>();
    std::size_t count = 0;
    for ([[maybe_unused]] const auto &entry : table) {
        ++count;
    }
    std::vector<sol::object> result;
    for (std::size_t i = 1; i <= count; ++i) {
        result.push_back(table.raw_get<sol::object>(i));
        if (is_nil(result.back())) {
            fail(what + " must be a list");
        }
    }
    return result;
}

void reject_unknown_keys(const Table &table, const std::string &what,
                         std::initializer_list<std::string_view> known) {
    for (const auto &[key, value] : table) {
        bool found = false;
        for (const std::string_view candidate : known) {
            found = found || candidate == key;
        }
        if (!found) {
            fail(what + " has unknown key '" + key + "'");
        }
    }
}

sol::object take(const Table &table, const std::string &key) {
    const auto found = table.find(key);
    return found == table.end() ? sol::object() : found->second;
}

std::string read_string(const sol::object &value, const std::string &what) {
    if (type_of(value) != sol::type::string) {
        fail(what + " must be a string");
    }
    return value.as<std::string>();
}

bool is_identifier(std::string_view text) {
    return !text.empty() &&
           text.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") ==
               std::string_view::npos;
}

// "namespace:name"
std::string read_name(const sol::object &value, const std::string &what) {
    const std::string name = read_string(value, what);
    const std::string_view view = name;
    const std::size_t colon = view.find(':');
    if (colon == std::string_view::npos ||
        !is_identifier(view.substr(0, colon)) ||
        !is_identifier(view.substr(colon + 1))) {
        fail(what + " '" + name +
             "' must be namespace:name, using a-z, 0-9 and _");
    }
    return name;
}

float read_value(const sol::object &value, FieldType type,
                 const std::string &what) {
    if (type == FieldType::boolean) {
        if (type_of(value) != sol::type::boolean) {
            fail(what + " must be a boolean");
        }
        return value.as<bool>() ? 1.0f : 0.0f;
    }
    if (type_of(value) != sol::type::number) {
        fail(what + " must be a number");
    }
    const float result = static_cast<float>(value.as<double>());
    if (!std::isfinite(result)) {
        fail(what + " must be finite");
    }
    return result;
}

std::uint32_t read_ticks(const sol::object &value, const std::string &what) {
    const double result =
        type_of(value) == sol::type::number ? value.as<double>() : -1.0;
    if (!(result >= 0 && result <= max_ticks && std::floor(result) == result)) {
        fail(what + " must be an integer from 0 to 1000000");
    }
    return static_cast<std::uint32_t>(result);
}

class Loader {
  public:
    Content content;

    void component(const sol::object &name_value, const sol::object &fields) {
        ComponentType type;
        type.name = new_name(content.components, name_value, "component name");
        for (const auto &[name, value] : read_table(fields, type.name)) {
            const std::string what = type.name + "." + name;
            if (!is_identifier(name)) {
                fail(what + ": field names use a-z, 0-9 and _");
            }
            const FieldType kind = type_of(value) == sol::type::boolean
                                       ? FieldType::boolean
                                       : FieldType::number;
            type.fields.push_back({name, kind, read_value(value, kind, what)});
        }
        content.components.push_back(std::move(type));
    }

    void entity(const sol::object &name_value, const sol::object &definition) {
        EntityType type;
        type.name = new_name(content.entities, name_value, "entity name");
        const Table table = read_table(definition, type.name);
        reject_unknown_keys(table, type.name, {"components"});
        const std::string what = type.name + ".components";
        for (const auto &[name, overrides] :
             read_table(take(table, "components"), what)) {
            const ComponentId id = component_id(name, what);
            const ComponentType &component_type = content.components[id];
            ComponentValues entry{id, {}};
            for (const Field &field : component_type.fields) {
                entry.values.push_back(field.initial);
            }
            const std::string where = what + "." + name;
            for (const auto &[field, value] : read_table(overrides, where)) {
                const auto index = find_named(component_type.fields, field);
                if (!index) {
                    fail(where + " has unknown key '" + field + "'");
                }
                entry.values[*index] =
                    read_value(value, component_type.fields[*index].type,
                               where + "." + field);
            }
            type.components.push_back(std::move(entry));
        }
        content.entities.push_back(std::move(type));
    }

    void system(const sol::object &name_value, const sol::object &definition) {
        System result;
        result.name = new_name(content.systems, name_value, "system name");
        const std::string &name = result.name;
        const Table table = read_table(definition, name);
        reject_unknown_keys(table, name, {"on", "with", "without", "run"});

        if (const auto on = take(table, "on"); !is_nil(on)) {
            result.on = event_id(read_name(on, name + ".on"));
        }
        Aliases aliases;
        for (const auto &[alias, value] :
             read_table(take(table, "with"), name + ".with")) {
            const ComponentId id = component_id(
                read_string(value, name + ".with." + alias), name + ".with");
            aliases.emplace(alias, id);
            result.with.push_back(id);
        }
        if (result.with.empty()) {
            fail(name + ".with must name at least one component");
        }
        if (const auto without = take(table, "without"); !is_nil(without)) {
            for (const auto &value : read_list(without, name + ".without")) {
                result.without.push_back(component_id(
                    read_string(value, name + ".without"), name + ".without"));
            }
        }
        const sol::object run = take(table, "run");
        if (type_of(run) != sol::type::userdata || !run.is<BehaviorCall>()) {
            fail(name + ".run must be a behavior");
        }
        result.behavior =
            resolve(run.as<const BehaviorCall &>(), aliases, name + ".run");
        if (result.on &&
            std::holds_alternative<SwingBehavior>(result.behavior)) {
            fail(name + ": swing runs every tick and cannot have 'on'");
        }
        content.systems.push_back(std::move(result));
    }

    void scene(const sol::object &name_value, const sol::object &definition) {
        Scene result;
        result.name = new_name(content.scenes, name_value, "scene name");
        const std::string &name = result.name;
        const Table table = read_table(definition, name);
        reject_unknown_keys(table, name, {"ticks", "entities", "events"});
        result.ticks = read_ticks(take(table, "ticks"), name + ".ticks");
        const std::string entities = name + ".entities";
        for (const auto &value : read_list(take(table, "entities"), entities)) {
            const Table entry = read_table(value, entities);
            reject_unknown_keys(entry, entities, {"name", "type"});
            const std::string local =
                read_string(take(entry, "name"), entities + ".name");
            if (!is_identifier(local)) {
                fail(entities + ".name '" + local +
                     "' must use a-z, 0-9 and _");
            }
            if (find_named(result.entities, local)) {
                fail(entities + ": name '" + local + "' is used twice");
            }
            const std::string type =
                read_string(take(entry, "type"), entities + ".type");
            const auto index = find_named(content.entities, type);
            if (!index) {
                fail(entities + ": unknown entity '" + type + "'");
            }
            result.entities.push_back({local, *index});
        }
        if (const auto events = take(table, "events"); !is_nil(events)) {
            const std::string what = name + ".events";
            for (const auto &value : read_list(events, what)) {
                const Table entry = read_table(value, what);
                reject_unknown_keys(entry, what, {"tick", "name", "target"});
                SceneEvent event{
                    read_ticks(take(entry, "tick"), what + ".tick"),
                    event_id(read_name(take(entry, "name"), what + ".name")),
                    std::nullopt};
                if (const auto target = take(entry, "target");
                    !is_nil(target)) {
                    const std::string local =
                        read_string(target, what + ".target");
                    event.target = find_named(result.entities, local);
                    if (!event.target) {
                        fail(what + ": unknown target '" + local + "'");
                    }
                }
                result.events.push_back(event);
            }
        }
        content.scenes.push_back(std::move(result));
    }

    // Checks that need every registration to be in.
    void finish() const {
        for (const System &system : content.systems) {
            const auto *swing = std::get_if<SwingBehavior>(&system.behavior);
            if (swing == nullptr) {
                continue;
            }
            const ComponentId id = swing->speed.component;
            const std::uint32_t field = swing->speed.field;
            const auto check = [&](float speed, const std::string &where) {
                if (!(speed > 0.0f)) {
                    fail(where + ": speed used by " + system.name +
                         " must be greater than zero");
                }
            };
            check(content.components[id].fields[field].initial,
                  content.components[id].name);
            for (const EntityType &entity : content.entities) {
                for (const ComponentValues &entry : entity.components) {
                    if (entry.component == id) {
                        check(entry.values[field], entity.name);
                    }
                }
            }
        }
    }

  private:
    template <class T>
    static std::string new_name(const std::vector<T> &existing,
                                const sol::object &value,
                                const std::string &what) {
        std::string name = read_name(value, what);
        if (find_named(existing, name)) {
            fail("'" + name + "' is already registered");
        }
        return name;
    }

    ComponentId component_id(const std::string &name,
                             const std::string &what) const {
        const auto id = find_named(content.components, name);
        if (!id) {
            fail(what + ": unknown component '" + name + "'");
        }
        return *id;
    }

    EventId event_id(const std::string &name) {
        for (EventId i = 0; i < content.events.size(); ++i) {
            if (content.events[i] == name) {
                return i;
            }
        }
        content.events.push_back(name);
        return static_cast<EventId>(content.events.size() - 1);
    }

    FieldRef field_ref(const BehaviorCall &call, const std::string &argument,
                       FieldType type, const Aliases &aliases,
                       const std::string &what) const {
        const std::string where = what + "." + argument;
        const auto found = call.arguments.find(argument);
        if (found == call.arguments.end()) {
            fail(where + " is required");
        }
        const std::string_view text = found->second;
        const std::size_t dot = text.find('.');
        const auto alias = aliases.find(text.substr(0, dot));
        if (dot == std::string_view::npos || alias == aliases.end()) {
            fail(where + " '" + found->second +
                 "' must be alias.field, with an alias from 'with'");
        }
        const ComponentType &component_type = content.components[alias->second];
        const auto field =
            find_named(component_type.fields, text.substr(dot + 1));
        if (!field) {
            fail(where + ": " + component_type.name + " has no field '" +
                 std::string(text.substr(dot + 1)) + "'");
        }
        if (component_type.fields[*field].type != type) {
            fail(where + " must refer to a " +
                 (type == FieldType::number ? "number" : "boolean") + " field");
        }
        return {alias->second, *field};
    }

    Behavior resolve(const BehaviorCall &call, const Aliases &aliases,
                     const std::string &what) {
        const auto ref = [&](const char *argument, FieldType type) {
            return field_ref(call, argument, type, aliases, what);
        };
        const auto event = [&](const char *argument) -> std::optional<EventId> {
            const auto found = call.arguments.find(argument);
            if (found == call.arguments.end()) {
                return std::nullopt;
            }
            return event_id(found->second);
        };
        if (call.kind == "swing") {
            return SwingBehavior{ref("value", FieldType::number),
                                 ref("closed", FieldType::number),
                                 ref("open", FieldType::number),
                                 ref("speed", FieldType::number),
                                 ref("opening", FieldType::boolean),
                                 ref("moving", FieldType::boolean),
                                 event("opened_event"),
                                 event("closed_event")};
        }
        if (call.kind == "toggle") {
            ToggleBehavior toggle{ref("field", FieldType::boolean), {}};
            if (call.arguments.contains("activate")) {
                toggle.activate = ref("activate", FieldType::boolean);
            }
            return toggle;
        }
        const ComponentId id =
            component_id(call.arguments.at("component"), what);
        if (call.kind == "add") {
            return AddBehavior{id};
        }
        return RemoveBehavior{id};
    }
};

BehaviorCall read_call(const std::string &kind, const sol::object &arguments,
                       std::initializer_list<std::string_view> known) {
    const std::string what = "behavior." + kind;
    const Table table = read_table(arguments, what);
    reject_unknown_keys(table, what, known);
    BehaviorCall call{kind, {}};
    for (const auto &[key, value] : table) {
        const std::string where = what + "." + key;
        const bool is_event = key.ends_with("_event");
        call.arguments.emplace(key, is_event ? read_name(value, where)
                                             : read_string(value, where));
    }
    return call;
}

template <class Run> Content load(Run &&run) {
    Loader loader;
    sol::state lua;
    lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string,
                       sol::lib::table);

    sol::table api = lua.create_named_table("register");
    const auto bind = [&](const char *key, auto method) {
        api.set_function(
            key, [&loader, method](sol::object name, sol::object definition) {
                (loader.*method)(name, definition);
            });
    };
    bind("component", &Loader::component);
    bind("entity", &Loader::entity);
    bind("system", &Loader::system);
    bind("scene", &Loader::scene);

    sol::table behavior = lua.create_named_table("behavior");
    behavior.set_function("swing", [](sol::object arguments) {
        return read_call("swing", arguments,
                         {"value", "closed", "open", "speed", "opening",
                          "moving", "opened_event", "closed_event"});
    });
    behavior.set_function("toggle", [](sol::object arguments) {
        return read_call("toggle", arguments, {"field", "activate"});
    });
    for (const char *kind : {"add", "remove"}) {
        behavior.set_function(kind, [kind](sol::object component) {
            return BehaviorCall{
                kind,
                {{"component",
                  read_string(component, std::string("behavior.") + kind)}}};
        });
    }

    run(lua);
    loader.finish();
    return std::move(loader.content);
}

} // namespace

Content load_script(std::string_view source) {
    return load([source](sol::state &lua) { lua.script(source); });
}

Content load_script_file(const std::string &path) {
    return load([&path](sol::state &lua) { lua.script_file(path); });
}
