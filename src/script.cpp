#include "script.hpp"
#include "red_black_tree.hpp"

#include <sol/sol.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <queue>
#include <stdexcept>

namespace {

namespace fs = std::filesystem;

constexpr double max_ticks = 1000000;
constexpr int max_include_depth = 16;

struct Package {
    std::string name;
    std::string version;
    std::vector<std::string> depends;
    fs::path root;
};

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

// Registered name -> position in the matching Content vector, which keeps the
// registration order.
using NameIndex = RedBlackTree<std::string, std::uint32_t>;

std::optional<std::uint32_t> position_of(NameIndex &index,
                                         std::string_view name) {
    const std::uint32_t *found = index.find(name);
    return found == nullptr ? std::nullopt : std::optional(*found);
}

std::string_view namespace_of(std::string_view name) {
    return name.substr(0, name.find(':'));
}

class Loader {
  public:
    Content content;
    const Package *package = nullptr; // the one being loaded, if any

    void component(const sol::object &name_value, const sol::object &fields) {
        ComponentType type;
        type.name = new_name(components_, name_value, "component name");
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
        append(components_, content.components, std::move(type));
    }

    void entity(const sol::object &name_value, const sol::object &definition) {
        EntityType type;
        type.name = new_name(entities_, name_value, "entity name");
        apply_components(type, definition, type.name);
        append(entities_, content.entities, std::move(type));
    }

    // Changes fields of, or adds components to, an entity of a dependency.
    void override_entity(const sol::object &name_value,
                         const sol::object &definition) {
        const std::string name = read_name(name_value, "override name");
        const auto index = position_of(entities_, name);
        if (!index) {
            fail("override: unknown entity '" + name + "'");
        }
        const std::string_view owner = namespace_of(name);
        if (package == nullptr || std::ranges::find(package->depends, owner) ==
                                      package->depends.end()) {
            fail("override of '" + name +
                 "' needs a package that depends on '" + std::string(owner) +
                 "'");
        }
        apply_components(content.entities[*index], definition, name);
    }

    void system(const sol::object &name_value, const sol::object &definition) {
        System result;
        result.name = new_name(systems_, name_value, "system name");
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
        append(systems_, content.systems, std::move(result));
    }

    void scene(const sol::object &name_value, const sol::object &definition) {
        Scene result;
        result.name = new_name(scenes_, name_value, "scene name");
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
            const auto index = position_of(entities_, type);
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
        append(scenes_, content.scenes, std::move(result));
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
    NameIndex components_, entities_, systems_, scenes_, events_;

    template <class T>
    static void append(NameIndex &index, std::vector<T> &items, T item) {
        const auto position = static_cast<std::uint32_t>(items.size());
        VERIFY(index.insert(item.name, position)); // new_name() checked it
        items.push_back(std::move(item));
    }

    std::string new_name(NameIndex &existing, const sol::object &value,
                         const std::string &what) const {
        std::string name = read_name(value, what);
        if (package != nullptr && namespace_of(name) != package->name) {
            fail(what + " '" + name +
                 "' must be in the namespace of package '" + package->name +
                 "'");
        }
        if (existing.find(name) != nullptr) {
            fail("'" + name + "' is already registered");
        }
        return name;
    }

    void apply_components(EntityType &type, const sol::object &definition,
                          const std::string &name) {
        const Table table = read_table(definition, name);
        reject_unknown_keys(table, name, {"components"});
        const std::string what = name + ".components";
        for (const auto &[component, overrides] :
             read_table(take(table, "components"), what)) {
            const ComponentId id = component_id(component, what);
            const ComponentType &component_type = content.components[id];
            auto entry = std::ranges::find(type.components, id,
                                           &ComponentValues::component);
            if (entry == type.components.end()) {
                ComponentValues values{id, {}};
                for (const Field &field : component_type.fields) {
                    values.values.push_back(field.initial);
                }
                entry = type.components.insert(type.components.end(),
                                               std::move(values));
            }
            const std::string where = what + "." + component;
            for (const auto &[field, value] : read_table(overrides, where)) {
                const auto index = find_named(component_type.fields, field);
                if (!index) {
                    fail(where + " has unknown key '" + field + "'");
                }
                entry->values[*index] =
                    read_value(value, component_type.fields[*index].type,
                               where + "." + field);
            }
        }
    }

    ComponentId component_id(const std::string &name, const std::string &what) {
        const auto id = position_of(components_, name);
        if (!id) {
            fail(what + ": unknown component '" + name + "'");
        }
        return *id;
    }

    EventId event_id(const std::string &name) {
        if (const auto id = position_of(events_, name)) {
            return *id;
        }
        const auto id = static_cast<EventId>(content.events.size());
        VERIFY(events_.insert(name, id));
        content.events.push_back(name);
        return id;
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

// Source only: precompiled chunks can crash the Lua VM.
sol::protected_function_result run_text(sol::state &lua, std::string_view code,
                                        const std::string &chunk_name) {
    return lua.safe_script(code, sol::script_throw_on_error, chunk_name,
                           sol::load_mode::text);
}

// The libraries and the registration API a script can use. Nothing in them
// reads files or compiles new code.
void open_api(sol::state &lua, Loader &loader) {
    lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string,
                       sol::lib::table);
    for (const char *name : {"dofile", "loadfile", "load"}) {
        lua[name] = sol::lua_nil;
    }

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
    sol::table override_api = api.create_named("override");
    override_api.set_function(
        "entity", [&loader](sol::object name, sol::object definition) {
            loader.override_entity(name, definition);
        });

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
}

bool is_file_part(std::string_view part) {
    return !part.empty() &&
           part.find_first_not_of("abcdefghijklmnopqrstuvwxyz"
                                  "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
               std::string_view::npos;
}

// `relative` is like "doors/wooden.lua". The result stays inside the package,
// even through symbolic links.
std::string read_package_file(const Package &package,
                              const std::string &relative) {
    const std::string what = "package " + package.name + ": '" + relative + "'";
    std::string_view rest = relative;
    if (!rest.ends_with(".lua")) {
        fail(what + " must be a .lua file");
    }
    rest.remove_suffix(4);
    for (std::size_t slash = rest.find('/'); slash != std::string_view::npos;
         slash = rest.find('/')) {
        if (!is_file_part(rest.substr(0, slash))) {
            fail(what + " is not a path inside the package");
        }
        rest.remove_prefix(slash + 1);
    }
    if (!is_file_part(rest)) {
        fail(what + " is not a path inside the package");
    }
    std::error_code error;
    const fs::path file = fs::canonical(package.root / relative, error);
    if (error || !fs::is_regular_file(file)) {
        fail(what + " was not found");
    }
    const fs::path inside =
        file.lexically_relative(fs::canonical(package.root));
    if (inside.empty() || *inside.begin() == "..") {
        fail(what + " leads outside the package");
    }
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        fail(what + " cannot be read");
    }
    return {std::istreambuf_iterator<char>(stream), {}};
}

Package read_manifest(const fs::path &root) {
    Package package;
    package.root = root;
    package.name = root.filename().string();
    if (!is_identifier(package.name)) {
        fail("package folder '" + package.name + "' must use a-z, 0-9 and _");
    }
    const std::string what = "package " + package.name + ": package.lua";
    sol::state lua; // no libraries: a manifest is data
    const auto result = run_text(lua, read_package_file(package, "package.lua"),
                                 "@" + package.name + "/package.lua");
    if (result.return_count() != 1) {
        fail(what + " must return a table");
    }
    const Table table = read_table(result.get<sol::object>(), what);
    reject_unknown_keys(table, what, {"name", "version", "depends"});
    if (read_string(take(table, "name"), what + ".name") != package.name) {
        fail(what + ".name must be the folder name");
    }
    package.version = read_string(take(table, "version"), what + ".version");
    if (std::ranges::count(package.version, '.') != 2 ||
        package.version.find_first_not_of("0123456789.") != std::string::npos ||
        package.version.starts_with('.') || package.version.ends_with('.') ||
        package.version.find("..") != std::string::npos) {
        fail(what + ".version must look like 1.2.3");
    }
    if (const auto depends = take(table, "depends"); !is_nil(depends)) {
        for (const auto &value : read_list(depends, what + ".depends")) {
            package.depends.push_back(read_string(value, what + ".depends"));
        }
    }
    return package;
}

std::vector<Package> find_packages(const std::string &directory) {
    if (!fs::is_directory(directory)) {
        fail("package directory '" + directory + "' was not found");
    }
    std::vector<Package> packages;
    for (const fs::directory_entry &entry : fs::directory_iterator(directory)) {
        if (entry.is_directory() &&
            !entry.path().filename().string().starts_with('.')) {
            packages.push_back(read_manifest(entry.path()));
        }
    }
    if (packages.empty()) {
        fail("no package in '" + directory + "'");
    }
    return packages;
}

// Dependencies first, ties broken by name: takes, again and again, the first
// package by name whose dependencies are all in.
std::vector<Package> load_order(std::vector<Package> packages) {
    const auto count = static_cast<std::uint32_t>(packages.size());
    RedBlackTree<std::string, std::uint32_t> by_name; // name -> in `packages`
    by_name.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        VERIFY(by_name.insert(packages[i].name, i)); // folder names are unique
    }
    // `sorted` lists the packages by name; `rank` is the inverse
    std::vector<std::uint32_t> sorted;
    std::vector<std::uint32_t> rank(count);
    by_name.for_each([&](const std::string &, std::uint32_t i) {
        rank[i] = static_cast<std::uint32_t>(sorted.size());
        sorted.push_back(i);
    });

    std::vector<std::vector<std::uint32_t>> dependents(count);
    std::vector<std::size_t> waiting(count);
    for (const std::uint32_t i : sorted) {
        for (const std::string &needed : packages[i].depends) {
            const std::uint32_t *found = by_name.find(needed);
            if (found == nullptr) {
                fail("package " + packages[i].name + " depends on '" + needed +
                     "', which is missing");
            }
            dependents[*found].push_back(i);
            ++waiting[i];
        }
    }

    // ranks of the packages that wait for nothing, smallest first
    std::priority_queue<std::uint32_t, std::vector<std::uint32_t>,
                        std::greater<>>
        ready;
    for (const std::uint32_t i : sorted) {
        if (waiting[i] == 0) {
            ready.push(rank[i]);
        }
    }
    std::vector<std::uint32_t> order;
    for (std::uint32_t round = 0; round < count && !ready.empty(); ++round) {
        const std::uint32_t next = sorted[ready.top()];
        ready.pop();
        order.push_back(next);
        for (const std::uint32_t dependent : dependents[next]) {
            if (--waiting[dependent] == 0) {
                ready.push(rank[dependent]);
            }
        }
    }
    if (order.size() < count) {
        for (const std::uint32_t i : sorted) {
            if (waiting[i] != 0) {
                fail("a dependency cycle blocks package " + packages[i].name);
            }
        }
    }
    std::vector<Package> ordered;
    ordered.reserve(count);
    for (const std::uint32_t i : order) {
        ordered.push_back(std::move(packages[i]));
    }
    return ordered;
}

// Each package gets its own Lua state, so that one cannot change the globals
// another one sees.
void run_package(Loader &loader, const Package &package) {
    sol::state lua;
    open_api(lua, loader);
    int depth = 0;
    const auto include = [&](const std::string &relative) {
        if (depth >= max_include_depth) {
            fail("package " + package.name + ": include is nested too deeply");
        }
        ++depth;
        run_text(lua, read_package_file(package, relative),
                 "@" + package.name + "/" + relative);
        --depth;
    };
    lua.set_function("include", [&](sol::object path) {
        include(read_string(path, "include"));
    });
    loader.package = &package;
    include("init.lua");
    loader.package = nullptr;
}

} // namespace

Content load_script(std::string_view source) {
    Loader loader;
    sol::state lua;
    open_api(lua, loader);
    run_text(lua, source, "script");
    loader.finish();
    return std::move(loader.content);
}

Content load_packages(const std::string &directory) {
    Loader loader;
    for (const Package &package : load_order(find_packages(directory))) {
        run_package(loader, package);
    }
    loader.finish();
    return std::move(loader.content);
}
