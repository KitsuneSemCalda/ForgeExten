#include "script/detail/sandbox.hpp"
#include "script/detail/behaviors.hpp"
#include "script/detail/loader.hpp"
#include "script/detail/packages.hpp"
#include "script/script.hpp"

#include <fstream>
#include <iterator>

namespace forgeexten::script {

namespace {

namespace fs = std::filesystem;

constexpr int max_include_depth = 16;

bool is_file_part(std::string_view part) {
    return !part.empty() &&
           part.find_first_not_of("abcdefghijklmnopqrstuvwxyz"
                                  "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
               std::string_view::npos;
}

// The libraries and the registration API a script can use. Nothing in them
// reads files or compiles new code.
void open_api(sol::state &lua, Loader &loader) {
    lua.open_libraries(sol::lib::base, sol::lib::math, sol::lib::string,
                       sol::lib::table);
    for (const char *name : {"dofile", "loadfile", "load"}) {
        lua[name] = sol::lua_nil;
    }

    sol::table api = lua.create_named_table("register");
    const auto bind = [&](const char *key, auto method) {
        api.set_function(
            key, [&loader, method](sol::object name, sol::object definition) {
                (loader.*method)(name, definition);
            });
    };
    bind("component", &Loader::component);
    bind("entity", &Loader::entity);
    bind("system", &Loader::system);
    bind("machine", &Loader::machine);
    bind("rule", &Loader::rule);
    bind("scene", &Loader::scene);
    bind("scenery", &Loader::scenery);
    bind("message", &Loader::message);
    bind("calendar", &Loader::calendar);
    bind("controls", &Loader::controls);
    bind("contact", &Loader::contact);
    bind("camera", &Loader::camera);
    bind("hud", &Loader::hud);
    bind("zone", &Loader::zone);
    bind("role", &Loader::role);
    api.set_function(
        "activity",
        [&loader](sol::object machine, sol::object state, sol::object text) {
            loader.activity(machine, state, text);
        });
    sol::table override_api = api.create_named("override");
    override_api.set_function(
        "entity", [&loader](sol::object name, sol::object definition) {
            loader.override_entity(name, definition);
        });
    override_api.set_function(
        "activity",
        [&loader](sol::object machine, sol::object state, sol::object text) {
            loader.override_activity(machine, state, text);
        });
    override_api.set_function("message",
                              [&loader](sol::object event, sol::object text) {
                                  loader.override_message(event, text);
                              });

    open_behaviors(lua);
}

} // namespace

// Source only: precompiled chunks can crash the Lua VM.
sol::protected_function_result run_text(sol::state &lua, std::string_view code,
                                        const std::string &chunk_name) {
    return lua.safe_script(code, sol::script_throw_on_error, chunk_name,
                           sol::load_mode::text);
}

// `relative` is like "doors/wooden.lua".
fs::path package_file(const Package &package, const std::string &relative,
                      std::string_view extension) {
    const std::string what = "package " + package.name + ": '" + relative + "'";
    std::string_view rest = relative;
    if (!rest.ends_with(extension)) {
        fail(what + " must be a " + std::string(extension) + " file");
    }
    rest.remove_suffix(extension.size());
    for (std::size_t slash = rest.find('/'); slash != std::string_view::npos;
         slash = rest.find('/')) {
        if (!is_file_part(rest.substr(0, slash))) {
            fail(what + " is not a path inside the package");
        }
        rest.remove_prefix(slash + 1);
    }
    if (!is_file_part(rest)) {
        fail(what + " is not a path inside the package");
    }
    std::error_code error;
    const fs::path file = fs::canonical(package.root / relative, error);
    if (error || !fs::is_regular_file(file)) {
        fail(what + " was not found");
    }
    const fs::path inside =
        file.lexically_relative(fs::canonical(package.root));
    if (inside.empty() || *inside.begin() == "..") {
        fail(what + " leads outside the package");
    }
    return file;
}

std::string read_package_file(const Package &package,
                              const std::string &relative) {
    std::ifstream stream(package_file(package, relative, ".lua"),
                         std::ios::binary);
    if (!stream) {
        fail("package " + package.name + ": '" + relative + "' cannot be read");
    }
    return {std::istreambuf_iterator<char>(stream), {}};
}

// Each package gets its own Lua state, so that one cannot change the globals
// another one sees.
void run_package(Loader &loader, const Package &package) {
    sol::state lua;
    open_api(lua, loader);
    int depth = 0;
    const auto include = [&](const std::string &relative) {
        if (depth >= max_include_depth) {
            fail("package " + package.name + ": include is nested too deeply");
        }
        ++depth;
        run_text(lua, read_package_file(package, relative),
                 "@" + package.name + "/" + relative);
        --depth;
    };
    lua.set_function("include", [&](sol::object path) {
        include(read_string(path, "include"));
    });
    loader.package = &package;
    include("init.lua");
    loader.package = nullptr;
}

content::Content load_script(std::string_view source) {
    Loader loader;
    sol::state lua;
    open_api(lua, loader);
    run_text(lua, source, "script");
    loader.finish();
    return std::move(loader.content);
}

} // namespace forgeexten::script
