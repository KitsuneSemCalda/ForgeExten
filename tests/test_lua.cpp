#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include <sol/sol.hpp>

#include <string>

TEST_CASE("embedded Lua is 5.4") {
    sol::state lua;
    lua.open_libraries(sol::lib::base);
    CHECK(lua.script("return _VERSION").get<std::string>() == "Lua 5.4");
}

TEST_CASE("Lua can call into C++ through sol2") {
    sol::state lua;
    int calls = 0;
    lua.set_function("beep", [&calls] { ++calls; });
    lua.script("beep()");
    CHECK(calls == 1);
}

TEST_CASE("an invalid script throws") {
    sol::state lua;
    CHECK_THROWS_AS(lua.script("syntax error ("), sol::error);
}
