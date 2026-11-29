#pragma once

// The restricted Lua state that scripts run in.

#include "script/detail/values.hpp"

#include <filesystem>

namespace forgeexten::script {

class Loader;
struct Package;

// Runs Lua source; precompiled chunks are refused.
sol::protected_function_result run_text(sol::state &lua, std::string_view code,
                                        const std::string &chunk_name);

// The file `relative`, which ends in `extension`, kept inside the package even
// through symbolic links.
std::filesystem::path package_file(const Package &package,
                                   const std::string &relative,
                                   std::string_view extension);

// The text of a .lua file inside the package.
std::string read_package_file(const Package &package,
                              const std::string &relative);

// Runs the package's init.lua in a state of its own.
void run_package(Loader &loader, const Package &package);

} // namespace forgeexten::script
