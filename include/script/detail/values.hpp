#pragma once

// Reading and checking the Lua values that scripts pass to the engine.

#include "content/content.hpp"

#include <sol/sol.hpp>

#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace forgeexten::script {

using Table = std::map<std::string, sol::object>;

[[noreturn]] void fail(const std::string &message);

sol::type type_of(const sol::object &value);
bool is_nil(const sol::object &value);

// A table with string keys, sorted so that nothing depends on pairs() order.
// Iteration and raw_get ignore metatables.
Table read_table(const sol::object &value, const std::string &what);
std::vector<sol::object> read_list(const sol::object &value,
                                   const std::string &what);
void reject_unknown_keys(const Table &table, const std::string &what,
                         std::initializer_list<std::string_view> known);
// The value of the key, or an empty object when it is missing.
sol::object take(const Table &table, const std::string &key);

std::string read_string(const sol::object &value, const std::string &what);
bool is_identifier(std::string_view text);
// Fails unless `name` is "namespace:name".
void check_name(std::string_view name, const std::string &what);
std::string read_name(const sol::object &value, const std::string &what);
float read_value(const sol::object &value, content::FieldType type,
                 const std::string &what);
std::uint32_t read_ticks(const sol::object &value, const std::string &what);

} // namespace forgeexten::script
