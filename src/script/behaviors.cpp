#include "script/detail/behaviors.hpp"
#include "script/detail/loader.hpp"

namespace forgeexten::script {

namespace {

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

} // namespace

void open_behaviors(sol::state &lua) {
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

content::FieldRef Loader::field_ref(const BehaviorCall &call,
                                    const std::string &argument,
                                    content::FieldType type,
                                    const Aliases &aliases,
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
    const content::ComponentType &component_type =
        content.components[alias->second];
    const auto field =
        content::find_named(component_type.fields, text.substr(dot + 1));
    if (!field) {
        fail(where + ": " + component_type.name + " has no field '" +
             std::string(text.substr(dot + 1)) + "'");
    }
    if (component_type.fields[*field].type != type) {
        fail(where + " must refer to a " +
             (type == content::FieldType::number ? "number" : "boolean") +
             " field");
    }
    return {alias->second, *field};
}

content::Behavior Loader::resolve(const BehaviorCall &call,
                                  const Aliases &aliases,
                                  const std::string &what) {
    const auto ref = [&](const char *argument, content::FieldType type) {
        return field_ref(call, argument, type, aliases, what);
    };
    const auto event =
        [&](const char *argument) -> std::optional<content::EventId> {
        const auto found = call.arguments.find(argument);
        if (found == call.arguments.end()) {
            return std::nullopt;
        }
        return event_id(found->second);
    };
    if (call.kind == "swing") {
        return content::SwingBehavior{
            ref("value", content::FieldType::number),
            ref("closed", content::FieldType::number),
            ref("open", content::FieldType::number),
            ref("speed", content::FieldType::number),
            ref("opening", content::FieldType::boolean),
            ref("moving", content::FieldType::boolean),
            event("opened_event"),
            event("closed_event")};
    }
    if (call.kind == "toggle") {
        content::ToggleBehavior toggle{
            ref("field", content::FieldType::boolean), {}};
        if (call.arguments.contains("activate")) {
            toggle.activate = ref("activate", content::FieldType::boolean);
        }
        return toggle;
    }
    const ecs::ComponentId id =
        component_id(call.arguments.at("component"), what);
    if (call.kind == "add") {
        return content::AddBehavior{id};
    }
    return content::RemoveBehavior{id};
}

} // namespace forgeexten::script
