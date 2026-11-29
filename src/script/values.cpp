#include "script/detail/values.hpp"

#include <cmath>
#include <stdexcept>

namespace forgeexten::script {

namespace {

constexpr double max_ticks = 1000000;

} // namespace

[[noreturn]] void fail(const std::string &message) {
    throw std::runtime_error("register: " + message);
}

// A missing key yields an object with no Lua state, on which get_type()
// crashes.
sol::type type_of(const sol::object &value) {
    return value.valid() ? value.get_type() : sol::type::lua_nil;
}

bool is_nil(const sol::object &value) {
    return type_of(value) == sol::type::lua_nil;
}

// A table with string keys, sorted so that nothing depends on pairs() order.
// Iteration and raw_get ignore metatables.
Table read_table(const sol::object &value, const std::string &what) {
    if (type_of(value) != sol::type::table) {
        fail(what + " must be a table");
    }
    Table result;
    for (const auto &[key, item] : value.as<sol::table>()) {
        if (key.get_type() != sol::type::string) {
            fail(what + " has a key that is not a string");
        }
        result.emplace(key.template as<std::string>(), item);
    }
    return result;
}

std::vector<sol::object> read_list(const sol::object &value,
                                   const std::string &what) {
    if (type_of(value) != sol::type::table) {
        fail(what + " must be a list");
    }
    const sol::table table = value.as<sol::table>();
    std::size_t count = 0;
    for ([[maybe_unused]] const auto &entry : table) {
        ++count;
    }
    std::vector<sol::object> result;
    for (std::size_t i = 1; i <= count; ++i) {
        result.push_back(table.raw_get<sol::object>(i));
        if (is_nil(result.back())) {
            fail(what + " must be a list");
        }
    }
    return result;
}

void reject_unknown_keys(const Table &table, const std::string &what,
                         std::initializer_list<std::string_view> known) {
    for (const auto &[key, value] : table) {
        bool found = false;
        for (const std::string_view candidate : known) {
            found = found || candidate == key;
        }
        if (!found) {
            fail(what + " has unknown key '" + key + "'");
        }
    }
}

sol::object take(const Table &table, const std::string &key) {
    const auto found = table.find(key);
    return found == table.end() ? sol::object() : found->second;
}

std::string read_string(const sol::object &value, const std::string &what) {
    if (type_of(value) != sol::type::string) {
        fail(what + " must be a string");
    }
    return value.as<std::string>();
}

bool is_identifier(std::string_view text) {
    return !text.empty() &&
           text.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") ==
               std::string_view::npos;
}

void check_name(std::string_view name, const std::string &what) {
    const std::size_t colon = name.find(':');
    if (colon == std::string_view::npos ||
        !is_identifier(name.substr(0, colon)) ||
        !is_identifier(name.substr(colon + 1))) {
        fail(what + " '" + std::string(name) +
             "' must be namespace:name, using a-z, 0-9 and _");
    }
}

std::string read_name(const sol::object &value, const std::string &what) {
    std::string name = read_string(value, what);
    check_name(name, what);
    return name;
}

float read_value(const sol::object &value, content::FieldType type,
                 const std::string &what) {
    if (type == content::FieldType::boolean) {
        if (type_of(value) != sol::type::boolean) {
            fail(what + " must be a boolean");
        }
        return value.as<bool>() ? 1.0f : 0.0f;
    }
    if (type_of(value) != sol::type::number) {
        fail(what + " must be a number");
    }
    const float result = static_cast<float>(value.as<double>());
    if (!std::isfinite(result)) {
        fail(what + " must be finite");
    }
    return result;
}

std::uint32_t read_ticks(const sol::object &value, const std::string &what) {
    const double result =
        type_of(value) == sol::type::number ? value.as<double>() : -1.0;
    if (!(result >= 0 && result <= max_ticks && std::floor(result) == result)) {
        fail(what + " must be an integer from 0 to 1000000");
    }
    return static_cast<std::uint32_t>(result);
}

} // namespace forgeexten::script
