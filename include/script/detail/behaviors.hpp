#pragma once

// The behavior.* functions of scripts.

#include "script/detail/values.hpp"

namespace forgeexten::script {

// What behavior.*() returns to the script, before a system or a state resolves
// the "alias.field" references.
struct BehaviorCall {
    std::string kind;
    std::map<std::string, std::string> arguments;
};

void open_behaviors(sol::state &lua);

} // namespace forgeexten::script
