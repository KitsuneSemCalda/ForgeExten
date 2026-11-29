#pragma once

#include "content.hpp"

#include <string>
#include <string_view>

// Boot only. Both run a script and return what it registered, and throw on a
// script error or an invalid registration.
Content load_script(std::string_view source);
Content load_script_file(const std::string &path);
