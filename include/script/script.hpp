#pragma once

#include "content/content.hpp"

#include <string>
#include <string_view>

namespace forgeexten::script {

// Boot only. Both return what the scripts registered, and throw on a script
// error, an invalid package or an invalid registration.

// A single script that belongs to no package.
content::Content load_script(std::string_view source);

// Every package in `directory`, each after the packages it depends on, ties
// broken by name. A package registers only names in its own namespace, and
// reads only its own files.
content::Content load_packages(const std::string &directory);

} // namespace forgeexten::script
