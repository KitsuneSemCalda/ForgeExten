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
        call.arguments.emplace(key, read_string(value, what + "." + key));
    }
    return call;
}

} // namespace

void open_behaviors(sol::state &lua) {
    sol::table behavior = lua.create_named_table("behavior");
    behavior.set_function("move", [](sol::object arguments) {
        return read_call("move", arguments, {"value", "to", "speed"});
    });
    behavior.set_function("set", [](sol::object arguments) {
        return read_call("set", arguments, {"value", "to"});
    });
    behavior.set_function("add", [](sol::object arguments) {
        return read_call("add", arguments, {"value", "by"});
    });
    behavior.set_function("step", [](sol::object arguments) {
        return read_call("step", arguments, {"value", "by", "speed"});
    });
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
                                  const std::string &what) const {
    const auto ref = [&](const char *argument) {
        return field_ref(call, argument, content::FieldType::number, aliases,
                         what);
    };
    if (call.kind == "set") {
        return content::SetBehavior{ref("value"), ref("to")};
    }
    if (call.kind == "add") {
        return content::AddBehavior{ref("value"), ref("by")};
    }
    if (call.kind == "step") {
        return content::StepBehavior{ref("value"), ref("by"), ref("speed")};
    }
    return content::MoveBehavior{ref("value"), ref("to"), ref("speed")};
}

} // namespace forgeexten::script
