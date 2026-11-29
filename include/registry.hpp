#pragma once

#include "door.hpp"

#include <map>
#include <string>
#include <string_view>

// Definitions registered by scripts, by "namespace:name". Holds no Lua values.
using EntityRegistry = std::map<std::string, EntityDefinition, std::less<>>;

// Boot only. Both run a script and return what it registered, and throw on a
// script error or an invalid definition.
EntityRegistry load_script(std::string_view source);
EntityRegistry load_script_file(const std::string &path);
