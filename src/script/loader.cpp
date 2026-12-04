#include "script/detail/loader.hpp"
#include "script/detail/behaviors.hpp"
#include "script/detail/packages.hpp"
#include "script/detail/sandbox.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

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
        const content::FieldType kind =
            type_of(value) == sol::type::boolean  ? content::FieldType::boolean
            : type_of(value) == sol::type::string ? content::FieldType::text
                                                  : content::FieldType::number;
        type.fields.push_back({name, kind, field_value(value, kind, what)});
    }
    append(components_, content.components, std::move(type));
}

void Loader::entity(const sol::object &name_value,
                    const sol::object &definition) {
    content::EntityType type;
    type.name = new_name(entities_, name_value, "entity name");
    const Table table = read_table(definition, type.name);
    reject_unknown_keys(table, type.name, {"components", "machine", "look"});
    if (const auto look = take(table, "look"); !is_nil(look)) {
        type.look = model_id(look, type.name + ".look");
    }
    apply_components(type, take(table, "components"), type.name);
    if (const auto value = take(table, "machine"); !is_nil(value)) {
        const std::string what = type.name + ".machine";
        const std::string name = read_string(value, what);
        type.machine = position_of(machines_, name);
        if (!type.machine) {
            fail(what + ": unknown machine '" + name + "'");
        }
        for (const ecs::ComponentId id : content.machines[*type.machine].with) {
            if (std::ranges::find(type.components, id,
                                  &content::ComponentValues::component) ==
                type.components.end()) {
                fail(what + ": " + name + " needs " +
                     content.components[id].name);
            }
        }
    }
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
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name, {"components", "look"});
    const auto look = take(table, "look");
    if (!is_nil(look)) {
        content.entities[*index].look = model_id(look, name + ".look");
    }
    if (const auto components = take(table, "components");
        is_nil(look) || !is_nil(components)) {
        apply_components(content.entities[*index], components, name);
    }
}

Aliases Loader::read_with(const sol::object &value, const std::string &what,
                          std::vector<ecs::ComponentId> &with) {
    Aliases aliases;
    for (const auto &[alias, item] : read_table(value, what)) {
        const ecs::ComponentId id =
            component_id(read_string(item, what + "." + alias), what);
        aliases.emplace(alias, id);
        with.push_back(id);
    }
    return aliases;
}

content::Behavior Loader::read_behavior(const sol::object &value,
                                        const Aliases &aliases,
                                        const std::string &what) {
    if (type_of(value) != sol::type::userdata || !value.is<BehaviorCall>()) {
        fail(what + " must be a behavior");
    }
    return resolve(value.as<const BehaviorCall &>(), aliases, what);
}

void Loader::system(const sol::object &name_value,
                    const sol::object &definition) {
    content::System result;
    result.name = new_name(systems_, name_value, "system name");
    const std::string &name = result.name;
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name, {"with", "without", "run"});

    const Aliases aliases =
        read_with(take(table, "with"), name + ".with", result.with);
    if (result.with.empty()) {
        fail(name + ".with must name at least one component");
    }
    if (const auto without = take(table, "without"); !is_nil(without)) {
        for (const auto &value : read_list(without, name + ".without")) {
            result.without.push_back(component_id(
                read_string(value, name + ".without"), name + ".without"));
        }
    }
    result.behavior = read_behavior(take(table, "run"), aliases, name + ".run");
    if (!std::holds_alternative<content::MoveBehavior>(result.behavior) &&
        !std::holds_alternative<content::StepBehavior>(result.behavior)) {
        // a system runs every tick, so set and add would depend on the tick
        // rate; a state with `done` runs them once
        fail(name + ".run: only move and step can run in a system; set and add "
                    "run in a state with done");
    }
    append(systems_, content.systems, std::move(result));
}

void Loader::machine(const sol::object &name_value,
                     const sol::object &definition) {
    content::Machine result;
    result.name = new_name(machines_, name_value, "machine name");
    const std::string &name = result.name;
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name, {"with", "initial", "states"});

    Aliases aliases;
    if (const auto with = take(table, "with"); !is_nil(with)) {
        aliases = read_with(with, name + ".with", result.with);
    }
    const Table states = read_table(take(table, "states"), name + ".states");
    for (const auto &[state, value] : states) {
        if (!is_identifier(state)) {
            fail(name + ".states: '" + state + "' must use a-z, 0-9 and _");
        }
        result.states.push_back({state, {}, {}, {}, {}, false, {}, {}, {}});
    }
    const auto state_id = [&](const sol::object &value,
                              const std::string &what) {
        const std::string state = read_string(value, what);
        const auto id = content::find_named(result.states, state);
        if (!id) {
            fail(what + ": unknown state '" + state + "'");
        }
        return *id;
    };
    result.initial = state_id(take(table, "initial"), name + ".initial");

    for (content::State &state : result.states) {
        const std::string what = name + "." + state.name;
        const Table body = read_table(take(states, state.name), what);
        reject_unknown_keys(
            body, what,
            {"on", "when", "run", "done", "emit", "destroy", "settle"});
        const auto settle = take(body, "settle");
        {
            const auto destroy = take(body, "destroy");
            if (!is_nil(destroy) && !is_nil(settle)) {
                fail(what + " cannot have both destroy and settle");
            }
            if (!is_nil(destroy)) {
                state.destroy = read_value(destroy, content::FieldType::boolean,
                                           what + ".destroy") != 0.0f;
            }
            if (!is_nil(settle)) {
                // settling is a way of going
                state.settle = read_value(settle, content::FieldType::boolean,
                                          what + ".settle") != 0.0f;
                state.destroy = state.settle;
            }
            if (state.destroy &&
                !(is_nil(take(body, "on")) && is_nil(take(body, "when")) &&
                  is_nil(take(body, "run")))) {
                fail(what +
                     ": a destroy or settle state has no on, run or done, nor "
                     "when");
            }
        }
        if (const auto on = take(body, "on"); !is_nil(on)) {
            for (const auto &[event, value] : read_table(on, what + ".on")) {
                check_name(event, what + ".on");
                const std::string where = what + ".on." + event;
                if (type_of(value) != sol::type::table) {
                    state.transitions.push_back(
                        {event_id(event), state_id(value, where)});
                    continue;
                }
                // { to = state, store = "alias.field", store2 = "alias.field" }
                const Table entry = read_table(value, where);
                reject_unknown_keys(entry, where, {"to", "store", "store2"});
                BehaviorCall fields{"on", {}};
                fields.arguments.emplace(
                    "store",
                    read_string(take(entry, "store"), where + ".store"));
                if (const auto second = take(entry, "store2");
                    !is_nil(second)) {
                    fields.arguments.emplace(
                        "store2", read_string(second, where + ".store2"));
                }
                content::Transition transition{
                    event_id(event), state_id(take(entry, "to"), where + ".to"),
                    field_ref(fields, "store", content::FieldType::number,
                              aliases, where)};
                if (fields.arguments.contains("store2")) {
                    transition.store2 =
                        field_ref(fields, "store2", content::FieldType::number,
                                  aliases, where);
                }
                state.transitions.push_back(std::move(transition));
            }
        }
        if (const auto when = take(body, "when"); !is_nil(when)) {
            const std::string where = what + ".when";
            for (const auto &item : read_list(when, where)) {
                const Table entry = read_table(item, where);
                reject_unknown_keys(entry, where,
                                    {"value", "at_least", "at_most", "to"});
                const auto at_least = take(entry, "at_least");
                const auto at_most = take(entry, "at_most");
                if (is_nil(at_least) == is_nil(at_most)) {
                    fail(where + " needs exactly one of at_least and at_most");
                }
                const bool least = !is_nil(at_least);
                const char *bound = least ? "at_least" : "at_most";
                // the same "alias.field" references as a behavior's arguments
                BehaviorCall fields{"when", {}};
                for (const char *key : {"value", bound}) {
                    if (const auto text = take(entry, key); !is_nil(text)) {
                        fields.arguments.emplace(
                            key, read_string(text, where + "." + key));
                    }
                }
                const auto ref = [&](const char *key) {
                    return field_ref(fields, key, content::FieldType::number,
                                     aliases, where);
                };
                state.when.push_back(
                    {ref("value"), ref(bound), least,
                     state_id(take(entry, "to"), where + ".to")});
            }
        }
        if (const auto run = take(body, "run"); !is_nil(run)) {
            state.run = read_behavior(run, aliases, what + ".run");
        }
        if (const auto done = take(body, "done"); !is_nil(done)) {
            if (!state.run) {
                fail(what + ".done needs run");
            }
            state.done = state_id(done, what + ".done");
        }
        if (state.run &&
            !std::holds_alternative<content::MoveBehavior>(*state.run) &&
            !std::holds_alternative<content::StepBehavior>(*state.run) &&
            !state.done) {
            // without done the state would apply it again every tick
            fail(what + ".run: set and add run once, so the state needs done");
        }
        if (const auto emit = take(body, "emit"); !is_nil(emit)) {
            const std::string where = what + ".emit";
            if (type_of(emit) != sol::type::table) {
                state.emit = event_id(read_name(emit, where));
            } else {
                // { name = event, carry = "alias.field", carry2 = "alias.field"
                // }
                const Table entry = read_table(emit, where);
                reject_unknown_keys(entry, where, {"name", "carry", "carry2"});
                state.emit =
                    event_id(read_name(take(entry, "name"), where + ".name"));
                BehaviorCall fields{"emit", {}};
                fields.arguments.emplace(
                    "carry",
                    read_string(take(entry, "carry"), where + ".carry"));
                if (const auto second = take(entry, "carry2");
                    !is_nil(second)) {
                    fields.arguments.emplace(
                        "carry2", read_string(second, where + ".carry2"));
                }
                state.carry =
                    field_ref(fields, "carry", content::FieldType::number,
                              aliases, where);
                if (fields.arguments.contains("carry2")) {
                    state.carry2 =
                        field_ref(fields, "carry2", content::FieldType::number,
                                  aliases, where);
                }
            }
        }
    }
    if (result.states[result.initial].destroy) {
        fail(name + ".initial cannot be a destroy state");
    }
    append(machines_, content.machines, std::move(result));
}

void Loader::zone(const sol::object &name_value,
                  const sol::object &definition) {
    content::Zone result;
    result.name = new_name(zones_, name_value, "zone name");
    const std::string &name = result.name;
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name, {"scene", "neighbors", "exits", "arrive"});
    const std::string scene =
        read_string(take(table, "scene"), name + ".scene");
    const auto scene_index = position_of(scenes_, scene);
    if (!scene_index) {
        fail(name + ".scene: unknown scene '" + scene + "'");
    }
    result.scene = *scene_index;
    ZoneLinks links;
    if (const auto neighbors = take(table, "neighbors"); !is_nil(neighbors)) {
        for (const auto &item : read_list(neighbors, name + ".neighbors")) {
            links.neighbors.push_back(read_string(item, name + ".neighbors"));
        }
    }
    if (const auto exits = take(table, "exits"); !is_nil(exits)) {
        for (const auto &[event, to] : read_table(exits, name + ".exits")) {
            links.exits.emplace_back(event,
                                     read_string(to, name + ".exits." + event));
        }
    }
    if (const auto arrive = take(table, "arrive"); !is_nil(arrive)) {
        result.arrive = event_id(read_name(arrive, name + ".arrive"));
    }
    // the zones they name may not be registered yet: check_zones() resolves
    zone_links_.push_back(std::move(links));
    append(zones_, content.zones, std::move(result));
}

void Loader::check_zones() {
    std::vector<char> used(content.scenes.size(), 0);
    for (std::size_t z = 0; z < content.zones.size(); ++z) {
        content::Zone &zone = content.zones[z];
        const ZoneLinks &links = zone_links_[z];
        if (used[zone.scene] != 0) {
            fail(zone.name + ".scene: another zone starts with the scene '" +
                 content.scenes[zone.scene].name + "'");
        }
        used[zone.scene] = 1;
        const auto find = [&](const std::string &target, const char *what) {
            const auto index = position_of(zones_, target);
            if (!index) {
                fail(zone.name + "." + what + ": unknown zone '" + target +
                     "'");
            }
            if (*index == z) {
                fail(zone.name + "." + what +
                     ": a zone is not its own neighbor");
            }
            return std::size_t{*index};
        };
        for (const std::string &neighbor : links.neighbors) {
            const std::size_t index = find(neighbor, "neighbors");
            if (std::ranges::find(zone.neighbors, index) !=
                zone.neighbors.end()) {
                fail(zone.name + ".neighbors: '" + neighbor + "' twice");
            }
            zone.neighbors.push_back(index);
        }
        for (const auto &[event, target] : links.exits) {
            const std::size_t index = find(target, "exits");
            if (std::ranges::find(zone.neighbors, index) ==
                zone.neighbors.end()) {
                fail(zone.name + ".exits: '" + target + "' is not a neighbor");
            }
            const content::EventId id = event_id(event);
            for (const auto &[have, to] : zone.exits) {
                if (have == id) {
                    fail(zone.name + ".exits: '" + event + "' twice");
                }
            }
            zone.exits.emplace_back(id, index);
        }
    }
    // an exit is an event that a player's entity emits
    if (!content.zones.empty() && !content.controls) {
        fail("zones need register.controls, to know who is a player");
    }
    if (content.controls) {
        const content::EntityType &player =
            content.entities[content.controls->entity];
        for (const content::Zone &zone : content.zones) {
            for (const auto &[event, to] : zone.exits) {
                const bool emitted =
                    player.machine &&
                    std::ranges::any_of(
                        content.machines[*player.machine].states,
                        [&](const content::State &state) {
                            return state.emit == event;
                        });
                if (!emitted) {
                    fail(zone.name +
                         ".exits: the player's entity never emits '" +
                         content.events[event] + "'");
                }
            }
            if (zone.arrive) {
                const bool heard =
                    player.machine &&
                    std::ranges::any_of(
                        content.machines[*player.machine].states,
                        [&](const content::State &state) {
                            return std::ranges::any_of(
                                state.transitions,
                                [&](const content::Transition &t) {
                                    return t.on == *zone.arrive;
                                });
                        });
                if (!heard) {
                    fail(zone.name +
                         ".arrive: the player's entity does not hear '" +
                         content.events[*zone.arrive] + "'");
                }
            }
        }
    }
}

void Loader::hud(const sol::object &name_value, const sol::object &definition) {
    const std::string name = read_name(name_value, "hud name");
    if (package != nullptr && namespace_of(name) != package->name) {
        fail("hud " + name + " must be in the namespace of its package");
    }
    if (content.hud) {
        fail("hud " + name + ": a game has only one hud");
    }
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name, {"entity", "lines"});
    content::Hud result;
    result.name = name;
    const std::string type =
        read_string(take(table, "entity"), name + ".entity");
    const auto index = position_of(entities_, type);
    if (!index) {
        fail(name + ".entity: unknown entity '" + type + "'");
    }
    if (!content.entities[*index].machine) {
        fail(name + ".entity: '" + type + "' has no machine to read values of");
    }
    result.entity = *index;
    const std::string what = name + ".lines";
    for (const auto &item : read_list(take(table, "lines"), what)) {
        result.lines.push_back(read_sentence(item, what));
    }
    if (result.lines.empty() || result.lines.size() > content::max_hud_lines) {
        fail(what + " needs 1 to " + std::to_string(content::max_hud_lines) +
             " lines");
    }
    content.hud = std::move(result);
}

void Loader::camera(const sol::object &name_value,
                    const sol::object &definition) {
    const std::string name = read_name(name_value, "camera name");
    if (package != nullptr && namespace_of(name) != package->name) {
        fail("camera " + name + " must be in the namespace of its package");
    }
    if (content.camera) {
        fail("camera " + name + ": a game has only one camera");
    }
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name, {"follow", "range"});
    content::Camera result;
    result.name = name;
    const std::string type =
        read_string(take(table, "follow"), name + ".follow");
    const auto index = position_of(entities_, type);
    if (!index) {
        fail(name + ".follow: unknown entity '" + type + "'");
    }
    result.follow = *index;
    const auto position = position_of(components_, content::position_component);
    const content::EntityType &entity = content.entities[*index];
    if (!position || std::ranges::find(entity.components, *position,
                                       &content::ComponentValues::component) ==
                         entity.components.end()) {
        fail(name + ".follow: " + type + " needs " +
             std::string(content::position_component));
    }
    result.range = 10.0f;
    if (const auto range = take(table, "range"); !is_nil(range)) {
        result.range =
            read_value(range, content::FieldType::number, name + ".range");
        // a box too small or too large for the depth range of the view
        if (!(result.range >= 1.0f && result.range <= 10000.0f)) {
            fail(name + ".range must be from 1 to 10000 meters");
        }
    }
    content.camera = std::move(result);
}

void Loader::contact(const sol::object &name_value,
                     const sol::object &definition) {
    content::Contact result;
    result.name = new_name(contacts_, name_value, "contact name");
    const std::string &name = result.name;
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name, {"a", "b", "event"});
    // a type of scenery stands for the entity it turns into when touched
    std::optional<std::uint32_t> piece;
    const auto type = [&](const char *key) {
        const std::string text =
            read_string(take(table, key), name + "." + key);
        if (const auto index = position_of(entities_, text)) {
            return std::size_t{*index};
        }
        const auto found = position_of(scenery_, text);
        if (!found) {
            fail(name + "." + key + ": unknown entity '" + text + "'");
        }
        if (piece) {
            fail(name + ": scenery does not move, so two of it do not touch");
        }
        piece = found;
        const content::SceneryType &scenery = content.scenery[*found];
        if (!scenery.becomes) {
            fail(name + "." + key + ": " + text +
                 " needs becomes to be touched");
        }
        return *scenery.becomes;
    };
    result.a = type("a");
    const bool a_is_piece = piece.has_value();
    result.b = type("b");
    if (piece) {
        content.scenery[*piece].touched_by.push_back(a_is_piece ? result.b
                                                                : result.a);
    }
    result.event = event_id(read_name(take(table, "event"), name + ".event"));
    append(contacts_, content.contacts, std::move(result));
}

void Loader::scenery(const sol::object &name_value,
                     const sol::object &definition) {
    content::SceneryType result;
    result.name = new_name(scenery_, name_value, "scenery name");
    const std::string &name = result.name;
    if (position_of(entities_, name)) {
        fail("'" + name + "' is already registered");
    }
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name,
                        {"look", "radius", "cell", "solid", "becomes"});
    if (const auto look = take(table, "look"); !is_nil(look)) {
        result.look = model_id(look, name + ".look");
    }
    const auto number = [&](const char *key) {
        return read_value(take(table, key), content::FieldType::number,
                          name + "." + key);
    };
    if (!is_nil(take(table, "radius"))) {
        result.radius = number("radius");
    }
    if (!(result.radius > 0.0f && result.radius <= 1000.0f)) {
        fail(name + ".radius must be more than 0 and at most 1000");
    }
    result.cell = number("cell");
    if (!(result.cell >= 2.0f * result.radius && result.cell <= 10000.0f)) {
        fail(name + ".cell must be at least twice the radius, at most 10000");
    }
    if (const auto solid = take(table, "solid"); !is_nil(solid)) {
        result.solid = read_value(solid, content::FieldType::boolean,
                                  name + ".solid") != 0.0f;
    }
    if (const auto becomes = take(table, "becomes"); !is_nil(becomes)) {
        const std::string type = read_string(becomes, name + ".becomes");
        const auto index = position_of(entities_, type);
        if (!index) {
            fail(name + ".becomes: unknown entity '" + type + "'");
        }
        const auto body = position_of(components_, content::body_component);
        const content::EntityType &entity = content.entities[*index];
        const auto held =
            body ? std::ranges::find(entity.components, *body,
                                     &content::ComponentValues::component)
                 : entity.components.end();
        // field 0 of engine:body is the radius: the entity must be touched
        // where the piece was
        if (held == entity.components.end() ||
            !(held->values[0] >= result.radius)) {
            fail(name + ".becomes: " + type + " needs " +
                 std::string(content::body_component) +
                 " with a radius at least as large");
        }
        result.becomes = *index;
    }
    append(scenery_, content.scenery, std::move(result));
}

std::vector<content::SceneryLayer>
Loader::read_layers(const sol::object &value, const std::string &what) {
    std::vector<content::SceneryLayer> layers;
    for (const auto &item : read_list(value, what)) {
        const Table entry = read_table(item, what);
        reject_unknown_keys(
            entry, what,
            {"type", "x", "y", "z", "width", "depth", "density", "seed"});
        content::SceneryLayer layer;
        const std::string type =
            read_string(take(entry, "type"), what + ".type");
        const auto index = position_of(scenery_, type);
        if (!index) {
            fail(what + ".type: unknown scenery '" + type + "'");
        }
        layer.type = *index;
        const auto number = [&](const char *key, float low, float high,
                                float otherwise) {
            const auto given = take(entry, key);
            const float read =
                is_nil(given) ? otherwise
                              : read_value(given, content::FieldType::number,
                                           what + "." + key);
            if (!(read >= low && read <= high)) {
                fail(what + "." + key + " must be from " + std::to_string(low) +
                     " to " + std::to_string(high));
            }
            return read;
        };
        // bodies are looked at within a million meters of the middle
        constexpr float far = 500000.0f;
        const float missing = std::numeric_limits<float>::quiet_NaN();
        layer.x = number("x", -far, far, 0.0f);
        layer.y = number("y", -far, far, 0.0f);
        layer.z = number("z", -far, far, 0.0f);
        layer.width = number("width", 0.001f, far, missing);
        layer.depth = number("depth", 0.001f, far, missing);
        layer.density = number("density", 0.0f, 1.0f, missing);
        const float seed = number("seed", 0.0f, 16777215.0f, 0.0f);
        if (seed != std::floor(seed)) {
            fail(what + ".seed must be a whole number");
        }
        layer.seed = static_cast<std::uint32_t>(seed);
        const float cell = content.scenery[layer.type].cell;
        if (std::uint64_t{content::cells_along(layer.width, cell)} *
                content::cells_along(layer.depth, cell) >
            content::max_scenery_cells) {
            fail(what + ": " + type + " would need more than " +
                 std::to_string(content::max_scenery_cells) + " cells");
        }
        layers.push_back(layer);
    }
    return layers;
}

void Loader::check_bodies() {
    const auto body = position_of(components_, content::body_component);
    const auto position = position_of(components_, content::position_component);
    const auto has = [&](const content::EntityType &type,
                         std::optional<std::uint32_t> component) {
        return component &&
               std::ranges::find(type.components, *component,
                                 &content::ComponentValues::component) !=
                   type.components.end();
    };
    for (const content::EntityType &type : content.entities) {
        if (has(type, body) && !has(type, position)) {
            fail(type.name + " has " + std::string(content::body_component) +
                 " and needs " + std::string(content::position_component));
        }
    }
    const auto hears = [&](const content::EntityType &type,
                           content::EventId event) {
        return type.machine &&
               std::ranges::any_of(
                   content.machines[*type.machine].states,
                   [&](const content::State &state) {
                       return std::ranges::any_of(
                           state.transitions,
                           [&](const content::Transition &transition) {
                               return transition.on == event;
                           });
                   });
    };
    for (const content::Contact &contact : content.contacts) {
        for (const std::size_t index : {contact.a, contact.b}) {
            if (!has(content.entities[index], body)) {
                fail(contact.name + ": " + content.entities[index].name +
                     " has no " + std::string(content::body_component));
            }
        }
        if (!hears(content.entities[contact.a], contact.event) &&
            !hears(content.entities[contact.b], contact.event)) {
            fail(contact.name + ": neither " +
                 content.entities[contact.a].name + " nor " +
                 content.entities[contact.b].name + " hears '" +
                 content.events[contact.event] + "'");
        }
    }
}

void Loader::controls(const sol::object &name_value,
                      const sol::object &definition) {
    const std::string name = read_name(name_value, "controls name");
    if (package != nullptr && namespace_of(name) != package->name) {
        fail("controls " + name + " must be in the namespace of its package");
    }
    if (content.controls) {
        fail("controls " + name + ": a game has only one set of controls");
    }
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name, {"entity", "keys"});
    content::Controls result;
    result.name = name;
    const std::string type =
        read_string(take(table, "entity"), name + ".entity");
    const auto index = position_of(entities_, type);
    if (!index) {
        fail(name + ".entity: unknown entity '" + type + "'");
    }
    result.entity = *index;
    const std::string what = name + ".keys";
    for (const auto &[key_name, value] :
         read_table(take(table, "keys"), what)) {
        const auto key = content::key_from_name(key_name);
        if (!key) {
            fail(what + ": unknown key '" + key_name + "'");
        }
        const std::string where = what + "." + key_name;
        const Table entry = read_table(value, where);
        reject_unknown_keys(entry, where, {"down", "up"});
        content::KeyEvents events;
        if (const auto down = take(entry, "down"); !is_nil(down)) {
            events.down = event_id(read_name(down, where + ".down"));
        }
        if (const auto up = take(entry, "up"); !is_nil(up)) {
            events.up = event_id(read_name(up, where + ".up"));
        }
        if (!events.down && !events.up) {
            fail(where + " needs down or up");
        }
        result.keys.emplace_back(*key, events);
    }
    if (result.keys.empty()) {
        fail(what + " needs at least one key");
    }
    content.controls = std::move(result);
}

void Loader::check_controls() {
    if (!content.controls) {
        return;
    }
    const content::Controls &controls = *content.controls;
    const content::EntityType &type = content.entities[controls.entity];
    if (!type.machine) {
        fail(controls.name + ".entity: '" + type.name +
             "' has no machine to receive keys");
    }
    const content::Machine &machine = content.machines[*type.machine];
    const auto heard = [&](content::EventId event) {
        return std::ranges::any_of(
            machine.states, [&](const content::State &state) {
                return std::ranges::any_of(
                    state.transitions,
                    [&](const content::Transition &transition) {
                        return transition.on == event;
                    });
            });
    };
    for (const auto &[key, events] : controls.keys) {
        for (const auto event : {events.down, events.up}) {
            if (event && !heard(*event)) {
                fail(controls.name + ": nothing in " + machine.name +
                     " hears '" + content.events[*event] + "'");
            }
        }
    }
}

void Loader::calendar(const sol::object &name_value,
                      const sol::object &definition) {
    const std::string name = read_name(name_value, "calendar name");
    if (package != nullptr && namespace_of(name) != package->name) {
        fail("calendar " + name + " must be in the namespace of its package");
    }
    if (content.calendar) {
        fail("calendar " + name + ": a game has only one calendar");
    }
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name,
                        {"ticks_per_day", "days_per_year", "text"});
    // exact in a float, and small enough for the sums of a date
    const auto count = [&](const char *key) {
        const std::string what = name + "." + key;
        const float value =
            read_value(take(table, key), content::FieldType::number, what);
        if (!(value >= 1.0f && value <= 1000000.0f) ||
            value != std::floor(value)) {
            fail(what + " must be a whole number from 1 to 1000000");
        }
        return static_cast<std::uint32_t>(value);
    };
    content::Calendar result;
    result.ticks_per_day = count("ticks_per_day");
    result.days_per_year = count("days_per_year");
    const auto given = take(table, "text");
    const std::string line = is_nil(given) ? "year {year}, day {day}, {hour}h"
                                           : read_string(given, name + ".text");
    const content::Sentence sentence = read_sentence(
        sol::make_object(name_value.lua_state(), line), name + ".text");
    result.texts = sentence.texts;
    for (std::size_t i = 0; i < sentence.fields.size(); ++i) {
        const std::string &part = sentence.fields[i];
        if (sentence.percent[i] != 0 ||
            (part != "year" && part != "day" && part != "hour")) {
            fail(name + ".text: only year, day and hour can be shown");
        }
        result.parts.push_back(part == "year"  ? content::Calendar::Part::year
                               : part == "day" ? content::Calendar::Part::day
                                               : content::Calendar::Part::hour);
    }
    content.calendar = std::move(result);
}

void Loader::rule(const sol::object &name_value,
                  const sol::object &definition) {
    content::Rule result;
    result.name = new_name(rules_, name_value, "rule name");
    const std::string &name = result.name;
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name,
                        {"on", "send", "to", "spawn", "at", "scene"});
    result.on = event_id(read_name(take(table, "on"), name + ".on"));

    const auto send = take(table, "send");
    const auto spawn = take(table, "spawn");
    const auto scene = take(table, "scene");
    if (!is_nil(send) + !is_nil(spawn) + !is_nil(scene) != 1) {
        fail(name + " needs exactly one of send, spawn and scene");
    }
    if (is_nil(send) && !is_nil(take(table, "to"))) {
        fail(name + ".to only goes with send");
    }
    const auto at = take(table, "at");
    if (is_nil(spawn) && !is_nil(at)) {
        fail(name + ".at only goes with spawn");
    }
    const auto entity_type = [&](const sol::object &value,
                                 const std::string &what) {
        const std::string type = read_string(value, what);
        const auto index = position_of(entities_, type);
        if (!index) {
            fail(what + ": unknown entity '" + type + "'");
        }
        return *index;
    };
    if (!is_nil(send)) {
        const content::EventId event =
            event_id(read_name(send, name + ".send"));
        const auto to_value = take(table, "to");
        // type names have a namespace, so these two cannot be one
        const std::string to = read_string(to_value, name + ".to");
        if (to == "emitter" || to == "carried") {
            result.action =
                content::SendAction{event, 0,
                                    to == "emitter" ? content::Reach::emitter
                                                    : content::Reach::carried};
        } else {
            const auto type = entity_type(to_value, name + ".to");
            if (!content.entities[type].machine) {
                fail(name + ".to: '" + content.entities[type].name +
                     "' has no machine to receive events");
            }
            result.action = content::SendAction{event, type};
        }
    } else if (!is_nil(spawn)) {
        bool at_emitter = false;
        if (!is_nil(at)) {
            if (read_string(at, name + ".at") != "emitter") {
                fail(name + ".at must be \"emitter\"");
            }
            at_emitter = true;
        }
        result.action = content::SpawnAction{
            entity_type(spawn, name + ".spawn"), at_emitter};
    } else {
        const std::string target = read_string(scene, name + ".scene");
        const auto index = position_of(scenes_, target);
        if (!index) {
            fail(name + ".scene: unknown scene '" + target + "'");
        }
        result.action = content::SceneAction{*index};
    }
    append(rules_, content.rules, std::move(result));
}

void Loader::scene(const sol::object &name_value,
                   const sol::object &definition) {
    content::Scene result;
    result.name = new_name(scenes_, name_value, "scene name");
    const std::string &name = result.name;
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name, {"entities", "events", "scenery"});
    if (const auto layers = take(table, "scenery"); !is_nil(layers)) {
        result.scenery = read_layers(layers, name + ".scenery");
    }
    const std::string entities = name + ".entities";
    // the names of this scene, so that finding one does not scan them all
    NameIndex locals;
    // a scene of scenery alone needs no entities
    const auto listed = take(table, "entities");
    const std::vector<sol::object> none;
    for (const auto &value : is_nil(listed) && !result.scenery.empty()
                                 ? none
                                 : read_list(listed, entities)) {
        const Table entry = read_table(value, entities);
        reject_unknown_keys(entry, entities, {"name", "type", "values"});
        const std::string local =
            read_string(take(entry, "name"), entities + ".name");
        if (!is_identifier(local)) {
            fail(entities + ".name '" + local + "' must use a-z, 0-9 and _");
        }
        if (!locals.insert(
                local, static_cast<std::uint32_t>(result.entities.size()))) {
            fail(entities + ": name '" + local + "' is used twice");
        }
        const std::string type =
            read_string(take(entry, "type"), entities + ".type");
        const auto index = position_of(entities_, type);
        if (!index) {
            fail(entities + ": unknown entity '" + type + "'");
        }
        std::vector<content::FieldValue> values;
        if (const auto given = take(entry, "values"); !is_nil(given)) {
            const std::string where = entities + "." + local + ".values";
            for (const auto &[component, fields] : read_table(given, where)) {
                const ecs::ComponentId id = component_id(component, where);
                if (std::ranges::find(content.entities[*index].components, id,
                                      &content::ComponentValues::component) ==
                    content.entities[*index].components.end()) {
                    fail(where + ": " + type + " has no " + component);
                }
                if (component == content::self_component) {
                    fail(where + ": the engine sets " + component);
                }
                const content::ComponentType &kind = content.components[id];
                const std::string inside = where + "." + component;
                for (const auto &[field, value] : read_table(fields, inside)) {
                    const auto at = content::find_named(kind.fields, field);
                    if (!at) {
                        fail(inside + " has unknown key '" + field + "'");
                    }
                    values.push_back({{id, *at},
                                      field_value(value, kind.fields[*at].type,
                                                  inside + "." + field)});
                }
            }
        }
        result.entities.push_back({local, *index, std::move(values)});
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
                event.target = position_of(locals, local);
                if (!event.target) {
                    fail(what + ": unknown target '" + local + "'");
                }
            }
            result.events.push_back(event);
        }
    }
    append(scenes_, content.scenes, std::move(result));
}

void Loader::message(const sol::object &event, const sol::object &text) {
    const std::string name = new_name(messages_, event, "message event");
    content::Message result{read_sentence(text, "message " + name),
                            event_id(name)};
    VERIFY(messages_.insert(
        name, static_cast<std::uint32_t>(content.messages.size())));
    content.messages.push_back(std::move(result));
}

void Loader::override_message(const sol::object &event,
                              const sol::object &text) {
    const std::string name = read_name(event, "override message");
    const auto index = position_of(messages_, name);
    if (!index) {
        fail("override: no message for '" + name + "'");
    }
    check_may_override(name);
    content::Message &message = content.messages[*index];
    static_cast<content::Sentence &>(message) =
        read_sentence(text, "message " + name);
}

void Loader::check_may_override(const std::string &name) const {
    const std::string_view owner = namespace_of(name);
    if (package == nullptr ||
        std::ranges::find(package->depends, owner) == package->depends.end()) {
        fail("override of '" + name + "' needs a package that depends on '" +
             std::string(owner) + "'");
    }
}

content::Activity Loader::read_activity(const std::string &machine,
                                        const sol::object &state,
                                        const sol::object &text,
                                        std::string &key) const {
    const auto found = content::find_named(content.machines, machine);
    if (!found) {
        fail("activity: unknown machine '" + machine + "'");
    }
    const std::string local = read_string(state, "activity " + machine);
    const auto at = content::find_named(content.machines[*found].states, local);
    if (!at) {
        fail("activity " + machine + ": unknown state '" + local + "'");
    }
    key = machine + "/" + local;
    return {read_sentence(text, "activity " + key), *found,
            static_cast<content::StateId>(*at)};
}

void Loader::activity(const sol::object &machine, const sol::object &state,
                      const sol::object &text) {
    const std::string name = read_name(machine, "activity machine");
    std::string key;
    content::Activity result = read_activity(name, state, text, key);
    if (package != nullptr && namespace_of(name) != package->name) {
        fail("activity " + key +
             ": a package speaks only for its own "
             "machines; use register.override.activity");
    }
    if (position_of(activities_, key)) {
        fail("activity " + key + " is already registered");
    }
    VERIFY(activities_.insert(
        key, static_cast<std::uint32_t>(content.activities.size())));
    content.activities.push_back(std::move(result));
}

void Loader::override_activity(const sol::object &machine,
                               const sol::object &state,
                               const sol::object &text) {
    const std::string name = read_name(machine, "override activity");
    std::string key;
    content::Activity result = read_activity(name, state, text, key);
    const auto index = position_of(activities_, key);
    if (!index) {
        fail("override: no activity for '" + key + "'");
    }
    check_may_override(name);
    content.activities[*index] = std::move(result);
}

content::Sentence Loader::read_sentence(const sol::object &text,
                                        const std::string &what) const {
    const std::string line = read_string(text, what);
    if (line.size() > content::max_message_bytes) {
        fail(what + " is longer than " +
             std::to_string(content::max_message_bytes) + " bytes");
    }
    for (const char c : line) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) {
            fail(what + " cannot have control characters");
        }
    }
    content::Sentence result;
    std::size_t start = 0;
    for (std::size_t open = line.find_first_of("{}"); open != std::string::npos;
         open = line.find_first_of("{}", start)) {
        const std::size_t close = line.find_first_of("{}", open + 1);
        std::string_view name;
        bool percent = false;
        if (line[open] == '{' && close != std::string::npos &&
            line[close] == '}') {
            name = std::string_view(line).substr(open + 1, close - open - 1);
            percent = name.ends_with('%');
            if (percent) {
                name.remove_suffix(1);
            }
        }
        if (name.empty() || !is_identifier(name)) {
            fail(what + ": braces hold a field name, as in {name}");
        }
        result.texts.push_back(line.substr(start, open - start));
        result.fields.emplace_back(name);
        result.percent.push_back(percent ? 1 : 0);
        start = close + 1;
    }
    result.texts.push_back(line.substr(start));
    if (result.fields.size() > content::max_message_fields) {
        fail(what + " has more than " +
             std::to_string(content::max_message_fields) + " fields");
    }
    return result;
}

template <class About>
void Loader::link_sentence(content::Sentence &sentence, const std::string &what,
                           About about) const {
    sentence.refs.assign(content.entities.size(), {});
    for (std::size_t type = 0; type < content.entities.size(); ++type) {
        const content::EntityType &entity = content.entities[type];
        if (!entity.machine || !about(*entity.machine)) {
            continue;
        }
        for (std::size_t i = 0; i < sentence.fields.size(); ++i) {
            const std::string &name = sentence.fields[i];
            std::optional<content::FieldRef> found;
            for (const content::ComponentValues &entry : entity.components) {
                const auto field = content::find_named(
                    content.components[entry.component].fields, name);
                if (!field) {
                    continue;
                }
                if (found) {
                    fail(what + entity.name + " has more than one field '" +
                         name + "'");
                }
                found = content::FieldRef{entry.component, *field};
            }
            if (!found) {
                fail(what + entity.name + " has no field '" + name + "'");
            }
            if (sentence.percent[i] != 0 &&
                content.components[found->component]
                        .fields[found->field]
                        .type != content::FieldType::number) {
                fail(what + "{" + name + "%} needs a number field");
            }
            sentence.refs[type].push_back(*found);
        }
    }
}

content::Choice Loader::read_choice(const sol::object &value,
                                    const std::string &what) {
    const Table table = read_table(value, what);
    reject_unknown_keys(table, what, {"on", "text", "options"});
    content::Choice result;
    result.on = event_id(read_name(take(table, "on"), what + ".on"));
    result.text = read_sentence(take(table, "text"), what + ".text");
    const std::string options = what + ".options";
    for (const auto &item : read_list(take(table, "options"), options)) {
        const Table entry = read_table(item, options);
        reject_unknown_keys(entry, options, {"text", "send"});
        result.options.push_back(
            {read_sentence(take(entry, "text"), options + ".text"),
             event_id(read_name(take(entry, "send"), options + ".send"))});
    }
    if (result.options.empty() ||
        result.options.size() > content::max_choice_options) {
        fail(options + " needs 1 to " +
             std::to_string(content::max_choice_options) + " of them");
    }
    return result;
}

void Loader::role(const sol::object &name_value,
                  const sol::object &definition) {
    content::Role result;
    result.name = new_name(roles_, name_value, "role name");
    const std::string &name = result.name;
    const Table table = read_table(definition, name);
    reject_unknown_keys(table, name,
                        {"title", "set", "news", "watch", "choices"});
    result.title = read_string(take(table, "title"), name + ".title");
    const auto entity_type = [&](const std::string &type,
                                 const std::string &what) {
        const auto index = position_of(entities_, type);
        if (!index) {
            fail(what + ": unknown entity '" + type + "'");
        }
        return std::size_t{*index};
    };
    if (const auto set = take(table, "set"); !is_nil(set)) {
        const std::string what = name + ".set";
        for (const auto &[type, components] : read_table(set, what)) {
            const std::size_t index = entity_type(type, what);
            const std::string where = what + "." + type;
            for (const auto &[component, values] :
                 read_table(components, where)) {
                const ecs::ComponentId id = component_id(component, where);
                if (std::ranges::find(content.entities[index].components, id,
                                      &content::ComponentValues::component) ==
                    content.entities[index].components.end()) {
                    fail(where + " has no " + component);
                }
                const content::ComponentType &kind = content.components[id];
                const std::string inside = where + "." + component;
                for (const auto &[field, value] : read_table(values, inside)) {
                    const auto at = content::find_named(kind.fields, field);
                    if (!at) {
                        fail(inside + " has unknown key '" + field + "'");
                    }
                    result.set.push_back(
                        {index,
                         {id, *at},
                         field_value(value, kind.fields[*at].type,
                                     inside + "." + field)});
                }
            }
        }
    }
    if (const auto news = take(table, "news"); !is_nil(news)) {
        const std::string what = name + ".news";
        for (const auto &value : read_list(news, what)) {
            result.news.push_back(event_id(read_name(value, what)));
        }
    }
    if (const auto watch = take(table, "watch"); !is_nil(watch)) {
        const std::string what = name + ".watch";
        for (const auto &value : read_list(watch, what)) {
            result.watch.push_back(entity_type(read_string(value, what), what));
        }
    }
    if (const auto choices = take(table, "choices"); !is_nil(choices)) {
        const std::string what = name + ".choices";
        for (const auto &value : read_list(choices, what)) {
            result.choices.push_back(read_choice(value, what));
        }
    }
    VERIFY(
        roles_.insert(name, static_cast<std::uint32_t>(content.roles.size())));
    content.roles.push_back(std::move(result));
}

void Loader::finish_role(content::Role &role) {
    const auto emits = [&](std::uint32_t machine, content::EventId event) {
        return std::ranges::any_of(
            content.machines[machine].states,
            [&](const content::State &state) { return state.emit == event; });
    };
    const auto check_emitted = [&](content::EventId event,
                                   const std::string &what) {
        for (std::uint32_t m = 0; m < content.machines.size(); ++m) {
            if (emits(m, event)) {
                return;
            }
        }
        fail(what + ": no state emits '" + content.events[event] + "'");
    };
    const auto check_heard = [&](content::EventId event,
                                 const std::string &what) {
        const auto rules = [&](const content::Rule &rule) {
            return rule.on == event;
        };
        const auto machines = [&](const content::Machine &machine) {
            return std::ranges::any_of(
                machine.states, [&](const content::State &state) {
                    return std::ranges::any_of(
                        state.transitions,
                        [&](const content::Transition &transition) {
                            return transition.on == event;
                        });
                });
        };
        if (!std::ranges::any_of(content.rules, rules) &&
            !std::ranges::any_of(content.machines, machines)) {
            fail(what + ": nothing hears '" + content.events[event] + "'");
        }
    };
    for (const content::EventId event : role.news) {
        check_emitted(event, role.name + ".news");
    }
    for (content::Choice &choice : role.choices) {
        const std::string what = role.name + ".choices";
        check_emitted(choice.on, what);
        const auto asker = [&](std::uint32_t machine) {
            return emits(machine, choice.on);
        };
        link_sentence(choice.text, what + ": ", asker);
        for (content::Option &option : choice.options) {
            check_heard(option.send, what);
            link_sentence(option.text, what + ": ", asker);
        }
    }
}

void Loader::check_reach() {
    const auto position = position_of(components_, content::position_component);
    const auto self = position_of(components_, content::self_component);
    const auto has = [&](const content::EntityType &type,
                         std::optional<std::uint32_t> component) {
        return component &&
               std::ranges::find(type.components, *component,
                                 &content::ComponentValues::component) !=
                   type.components.end();
    };
    for (const content::Rule &rule : content.rules) {
        const auto *send = std::get_if<content::SendAction>(&rule.action);
        const auto *spawn = std::get_if<content::SpawnAction>(&rule.action);
        const bool carried =
            send != nullptr && send->reach == content::Reach::carried;
        const bool at_emitter = spawn != nullptr && spawn->at_emitter;
        if (!carried && !at_emitter &&
            (send == nullptr || send->reach != content::Reach::emitter)) {
            continue;
        }
        const std::string &event = content.events[rule.on];
        bool emitted = false;
        for (const content::EntityType &type : content.entities) {
            if (!type.machine) {
                continue;
            }
            for (const content::State &state :
                 content.machines[*type.machine].states) {
                if (state.emit != rule.on) {
                    continue;
                }
                emitted = true;
                if (carried && !state.carry2) {
                    fail(rule.name + ": " + type.name + " emits '" + event +
                         "' without carry2, and an id needs its generation");
                }
                if (at_emitter && !has(type, position)) {
                    fail(rule.name + ": " + type.name + " emits '" + event +
                         "' and needs " +
                         std::string(content::position_component));
                }
            }
        }
        if (!emitted) {
            fail(rule.name + ": no entity emits '" + event +
                 "', and this rule reaches the entity that does");
        }
        if (carried &&
            std::ranges::none_of(content.entities,
                                 [&](const content::EntityType &type) {
                                     return has(type, self);
                                 })) {
            fail(rule.name + ": no entity has " +
                 std::string(content::self_component) +
                 ", so none can be reached");
        }
        if (at_emitter && !has(content.entities[spawn->type], position)) {
            fail(rule.name + ".spawn: " + content.entities[spawn->type].name +
                 " needs " + std::string(content::position_component));
        }
    }
}

void Loader::finish() {
    check_zones();
    if (content.hud) {
        const std::uint32_t machine =
            *content.entities[content.hud->entity].machine;
        for (content::Sentence &line : content.hud->lines) {
            link_sentence(
                line, "hud " + content.hud->name + ": ",
                [&](std::uint32_t about) { return about == machine; });
        }
    }
    check_bodies();
    check_reach();
    check_controls();
    for (content::Role &role : content.roles) {
        finish_role(role);
    }
    for (content::Message &message : content.messages) {
        link_sentence(message,
                      "message " + content.events[message.event] + ": ",
                      [&](std::uint32_t machine) {
                          return std::ranges::any_of(
                              content.machines[machine].states,
                              [&](const content::State &state) {
                                  return state.emit == message.event;
                              });
                      });
    }
    for (content::Activity &activity : content.activities) {
        const content::Machine &of = content.machines[activity.machine];
        link_sentence(
            activity,
            "activity " + of.name + "/" + of.states[activity.state].name + ": ",
            [&](std::uint32_t machine) { return machine == activity.machine; });
    }
    const auto check_speed = [&](const content::Behavior &behavior,
                                 const std::string &user) {
        const auto *move = std::get_if<content::MoveBehavior>(&behavior);
        if (move == nullptr) {
            return; // only move has a speed
        }
        const content::FieldRef speed = move->speed;
        const auto check = [&](float value, const std::string &where) {
            if (!(value > 0.0f)) {
                fail(where + ": speed used by " + user +
                     " must be greater than zero");
            }
        };
        const content::ComponentType &type =
            content.components[speed.component];
        check(type.fields[speed.field].initial, type.name);
        for (const content::EntityType &entity : content.entities) {
            for (const content::ComponentValues &entry : entity.components) {
                if (entry.component == speed.component) {
                    check(entry.values[speed.field], entity.name);
                }
            }
        }
        for (const content::Scene &scene : content.scenes) {
            for (const content::SceneEntity &entity : scene.entities) {
                for (const content::FieldValue &value : entity.values) {
                    if (value.field.component == speed.component &&
                        value.field.field == speed.field) {
                        check(value.value, scene.name + "." + entity.name);
                    }
                }
            }
        }
    };
    for (const content::System &system : content.systems) {
        check_speed(system.behavior, system.name);
    }
    for (const content::Machine &machine : content.machines) {
        for (const content::State &state : machine.states) {
            if (state.run) {
                check_speed(*state.run, machine.name + "." + state.name);
            }
        }
    }
}

std::string Loader::new_name(NameIndex &existing, const sol::object &value,
                             const std::string &what) const {
    std::string name = read_name(value, what);
    if (namespace_of(name) == "engine") {
        fail(what + " '" + name + "': the engine namespace is reserved");
    }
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
                              const sol::object &components,
                              const std::string &name) {
    const std::string what = name + ".components";
    for (const auto &[component, overrides] : read_table(components, what)) {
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
            entry->values[*index] = field_value(
                value, component_type.fields[*index].type, where + "." + field);
        }
    }
}

// engine:position and engine:self come into being the first time a script
// names them.
ecs::ComponentId Loader::component_id(const std::string &name,
                                      const std::string &what) {
    if (const auto id = position_of(components_, name)) {
        return *id;
    }
    if (name != content::position_component &&
        name != content::self_component && name != content::body_component) {
        fail(what + ": unknown component '" + name + "'");
    }
    content::ComponentType engine{name, {}};
    if (name == content::position_component) {
        for (const char *axis : {"x", "y", "z"}) {
            engine.fields.push_back({axis, content::FieldType::number, 0.0f});
        }
    } else if (name == content::body_component) {
        engine.fields.push_back({"radius", content::FieldType::number, 0.5f});
        engine.fields.push_back({"solid", content::FieldType::number, 0.0f});
        engine.fields.push_back({"fixed", content::FieldType::number, 0.0f});
    } else {
        engine.fields.push_back({"id", content::FieldType::number, 0.0f});
        engine.fields.push_back({"gen", content::FieldType::number, 0.0f});
    }
    append(components_, content.components, std::move(engine));
    return *position_of(components_, name);
}

std::uint32_t Loader::model_id(const sol::object &value,
                               const std::string &what) {
    const std::string name = read_name(value, what);
    if (const auto id = position_of(models_, name)) {
        return *id;
    }
    const std::string_view owner = namespace_of(name);
    const Package *found = nullptr;
    if (packages != nullptr) {
        for (const Package &candidate : *packages) {
            if (candidate.name == owner) {
                found = &candidate;
            }
        }
    }
    if (found == nullptr) {
        fail(what + ": no package '" + std::string(owner) + "' for " + name);
    }
    const std::string file = "models/" + name.substr(owner.size() + 1) + ".glb";
    append(models_, content.models,
           content::Model{name, package_file(*found, file, ".glb").string()});
    return *position_of(models_, name);
}

float Loader::field_value(const sol::object &value, content::FieldType type,
                          const std::string &what) {
    if (type != content::FieldType::text) {
        return read_value(value, type, what);
    }
    const std::string text = read_string(value, what);
    if (text.size() > content::max_text_bytes) {
        fail(what + " is longer than " +
             std::to_string(content::max_text_bytes) + " bytes");
    }
    // a line break would forge lines of the log
    for (const char c : text) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) {
            fail(what + " cannot have control characters");
        }
    }
    if (text.empty()) {
        return 0.0f; // texts[0]
    }
    if (const auto id = position_of(texts_, text)) {
        return static_cast<float>(*id);
    }
    const auto id = static_cast<std::uint32_t>(content.texts.size());
    VERIFY(texts_.insert(text, id));
    content.texts.push_back(text);
    return static_cast<float>(id);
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
