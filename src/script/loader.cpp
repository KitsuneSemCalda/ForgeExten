#include "script/detail/loader.hpp"
#include "script/detail/packages.hpp"

#include <algorithm>

namespace forgeexten::script {

namespace {

std::optional<std::uint32_t> position_of(NameIndex &index,
                                         std::string_view name) {
    const std::uint32_t *found = index.find(name);
    return found == nullptr ? std::nullopt : std::optional(*found);
}

std::string_view namespace_of(std::string_view name) {
    return name.substr(0, name.find(':'));
}

} // namespace

void Loader::component(const sol::object &name_value,
                       const sol::object &fields) {
    content::ComponentType type;
    type.name = new_name(components_, name_value, "component name");
    for (const auto &[name, value] : read_table(fields, type.name)) {
        const std::string what = type.name + "." + name;
        if (!is_identifier(name)) {
            fail(what + ": field names use a-z, 0-9 and _");
        }
        const content::FieldType kind = type_of(value) == sol::type::boolean
                                            ? content::FieldType::boolean
                                            : content::FieldType::number;
        type.fields.push_back({name, kind, read_value(value, kind, what)});
    }
    append(components_, content.components, std::move(type));
}

void Loader::entity(const sol::object &name_value,
                    const sol::object &definition) {
    content::EntityType type;
    type.name = new_name(entities_, name_value, "entity name");
    apply_components(type, definition, type.name);
    append(entities_, content.entities, std::move(type));
}

void Loader::override_entity(const sol::object &name_value,
                             const sol::object &definition) {
    const std::string name = read_name(name_value, "override name");
    const auto index = position_of(entities_, name);
    if (!index) {
        fail("override: unknown entity '" + name + "'");
    }
    const std::string_view owner = namespace_of(name);
    if (package == nullptr ||
        std::ranges::find(package->depends, owner) == package->depends.end()) {
        fail("override of '" + name + "' needs a package that depends on '" +
             std::string(owner) + "'");
    }
    apply_components(content.entities[*index], definition, name);
}

void Loader::system(const sol::object &name_value,
                    const sol::object &definition) {
    content::System result;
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
        const ecs::ComponentId id = component_id(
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
        std::holds_alternative<content::SwingBehavior>(result.behavior)) {
        fail(name + ": swing runs every tick and cannot have 'on'");
    }
    append(systems_, content.systems, std::move(result));
}

void Loader::scene(const sol::object &name_value,
                   const sol::object &definition) {
    content::Scene result;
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
            fail(entities + ".name '" + local + "' must use a-z, 0-9 and _");
        }
        if (content::find_named(result.entities, local)) {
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
            content::SceneEvent event{
                read_ticks(take(entry, "tick"), what + ".tick"),
                event_id(read_name(take(entry, "name"), what + ".name")),
                std::nullopt};
            if (const auto target = take(entry, "target"); !is_nil(target)) {
                const std::string local = read_string(target, what + ".target");
                event.target = content::find_named(result.entities, local);
                if (!event.target) {
                    fail(what + ": unknown target '" + local + "'");
                }
            }
            result.events.push_back(event);
        }
    }
    append(scenes_, content.scenes, std::move(result));
}

void Loader::finish() const {
    for (const content::System &system : content.systems) {
        const auto *swing =
            std::get_if<content::SwingBehavior>(&system.behavior);
        if (swing == nullptr) {
            continue;
        }
        const ecs::ComponentId id = swing->speed.component;
        const std::uint32_t field = swing->speed.field;
        const auto check = [&](float speed, const std::string &where) {
            if (!(speed > 0.0f)) {
                fail(where + ": speed used by " + system.name +
                     " must be greater than zero");
            }
        };
        check(content.components[id].fields[field].initial,
              content.components[id].name);
        for (const content::EntityType &entity : content.entities) {
            for (const content::ComponentValues &entry : entity.components) {
                if (entry.component == id) {
                    check(entry.values[field], entity.name);
                }
            }
        }
    }
}

std::string Loader::new_name(NameIndex &existing, const sol::object &value,
                             const std::string &what) const {
    std::string name = read_name(value, what);
    if (package != nullptr && namespace_of(name) != package->name) {
        fail(what + " '" + name + "' must be in the namespace of package '" +
             package->name + "'");
    }
    if (existing.find(name) != nullptr) {
        fail("'" + name + "' is already registered");
    }
    return name;
}

void Loader::apply_components(content::EntityType &type,
                              const sol::object &definition,
                              const std::string &name) {
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name, {"components"});
    const std::string what = name + ".components";
    for (const auto &[component, overrides] :
         read_table(take(table, "components"), what)) {
        const ecs::ComponentId id = component_id(component, what);
        const content::ComponentType &component_type = content.components[id];
        auto entry = std::ranges::find(type.components, id,
                                       &content::ComponentValues::component);
        if (entry == type.components.end()) {
            content::ComponentValues values{id, {}};
            for (const content::Field &field : component_type.fields) {
                values.values.push_back(field.initial);
            }
            entry = type.components.insert(type.components.end(),
                                           std::move(values));
        }
        const std::string where = what + "." + component;
        for (const auto &[field, value] : read_table(overrides, where)) {
            const auto index =
                content::find_named(component_type.fields, field);
            if (!index) {
                fail(where + " has unknown key '" + field + "'");
            }
            entry->values[*index] = read_value(
                value, component_type.fields[*index].type, where + "." + field);
        }
    }
}

ecs::ComponentId Loader::component_id(const std::string &name,
                                      const std::string &what) {
    const auto id = position_of(components_, name);
    if (!id) {
        fail(what + ": unknown component '" + name + "'");
    }
    return *id;
}

content::EventId Loader::event_id(const std::string &name) {
    if (const auto id = position_of(events_, name)) {
        return *id;
    }
    const auto id = static_cast<content::EventId>(content.events.size());
    VERIFY(events_.insert(name, id));
    content.events.push_back(name);
    return id;
}

} // namespace forgeexten::script
