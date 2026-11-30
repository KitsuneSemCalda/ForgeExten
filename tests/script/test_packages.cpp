#include <doctest/doctest.h>

#include "script/script.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace forgeexten;

namespace {

namespace fs = std::filesystem;

// A package directory that is removed at the end of the test.
struct Directory {
    fs::path root = fs::temp_directory_path() / "forgeexten_test_packages";

    Directory() {
        fs::remove_all(root);
        fs::create_directories(root / "packages");
    }
    ~Directory() { fs::remove_all(root); }

    void write(const std::string &path, const std::string &text) const {
        const fs::path file = root / path;
        fs::create_directories(file.parent_path());
        std::ofstream(file) << text;
    }

    void package(const std::string &name, const std::string &init,
                 const std::string &depends = "") const {
        write("packages/" + name + "/package.lua",
              "return { name = '" + name +
                  "', version = '1.0.0', depends = { " + depends + " } }");
        write("packages/" + name + "/init.lua", init);
    }

    content::Content load() const {
        return script::load_packages((root / "packages").string());
    }

    std::string error() const {
        try {
            load();
        } catch (const std::exception &error) {
            return error.what();
        }
        return "";
    }
};

bool contains(const std::string &text, const char *part) {
    return text.find(part) != std::string::npos;
}

const char *base_init = R"(
register.component("base:c", { n = 1, m = 2 })
register.component("base:extra", { k = 3 })
register.entity("base:e", { components = { ["base:c"] = { n = 10 } } })
)";

} // namespace

TEST_CASE("packages load after their dependencies, ties by name") {
    Directory directory;
    directory.package("zlib", "register.component('zlib:c', {})");
    directory.package("beta", "register.component('beta:c', {})");
    directory.package("alpha", "register.component('alpha:c', {})", "'zlib'");
    const content::Content content = directory.load();
    REQUIRE(content.components.size() == 3);
    CHECK(content.components[0].name == "beta:c");
    CHECK(content.components[1].name == "zlib:c");
    CHECK(content.components[2].name == "alpha:c");
}

TEST_CASE("shared and repeated dependencies load once, in order") {
    Directory directory;
    directory.package("d", "register.component('d:c', {})", "'c', 'b', 'b'");
    directory.package("c", "register.component('c:c', {})", "'a'");
    directory.package("b", "register.component('b:c', {})", "'a'");
    directory.package("a", "register.component('a:c', {})");
    const content::Content content = directory.load();
    REQUIRE(content.components.size() == 4);
    CHECK(content.components[0].name == "a:c");
    CHECK(content.components[1].name == "b:c");
    CHECK(content.components[2].name == "c:c");
    CHECK(content.components[3].name == "d:c");
}

TEST_CASE("many definitions keep registration order and resolve by name") {
    // descending names, so that registration order differs from name order
    std::string init;
    for (int i = 99; i >= 0; --i) {
        const std::string n = std::to_string(100 + i);
        init += "register.component('p:c" + n + "', { n = " + n + " })\n";
        init += "register.entity('p:e" + n + "', { components = { ['p:c" + n +
                "'] = {} } })\n";
    }
    Directory directory;
    directory.package("p", init);
    const content::Content content = directory.load();
    REQUIRE(content.entities.size() == 100);
    CHECK(content.components.front().name == "p:c199");
    CHECK(content.components.back().name == "p:c100");
    for (const content::EntityType &entity : content.entities) {
        const content::ComponentType &component =
            content.components[entity.components.at(0).component];
        CHECK(component.name.substr(3) == entity.name.substr(3));
    }
}

TEST_CASE("a dependent package overrides fields and adds components") {
    Directory directory;
    directory.package("base", base_init);
    directory.package("mod",
                      "register.override.entity('base:e', { components = { "
                      "['base:c'] = { m = 20 }, ['base:extra'] = {} } })",
                      "'base'");
    const content::Content content = directory.load();
    const content::EntityType &entity = content.entities.at(0);
    REQUIRE(entity.components.size() == 2);
    // fields are sorted by name: m, n
    CHECK(entity.components[0].values == std::vector<float>{20, 10});
    CHECK(entity.components[1].values == std::vector<float>{3});
}

TEST_CASE("invalid packages stop the boot with a message") {
    const std::string override_call =
        "register.override.entity('base:e', { components = {} })";
    SUBCASE("override without the dependency") {
        Directory directory;
        directory.package("base", base_init);
        directory.package("mod", override_call);
        CHECK(contains(directory.error(), "depends on 'base'"));
    }
    SUBCASE("override of an unknown entity") {
        Directory directory;
        directory.package("base", "");
        directory.package("mod", override_call, "'base'");
        CHECK(contains(directory.error(), "unknown entity"));
    }
    SUBCASE("foreign namespace") {
        Directory directory;
        directory.package("mod", "register.component('base:c', {})");
        CHECK(contains(directory.error(), "namespace of package 'mod'"));
    }
    SUBCASE("missing dependency") {
        Directory directory;
        directory.package("mod", "", "'nothing'");
        CHECK(contains(directory.error(), "which is missing"));
    }
    SUBCASE("cycle") {
        Directory directory;
        directory.package("a", "", "'b'");
        directory.package("b", "", "'a'");
        CHECK(contains(directory.error(), "cycle"));
    }
    SUBCASE("no package") {
        Directory directory;
        CHECK(contains(directory.error(), "no package"));
    }
    SUBCASE("manifest problems") {
        const struct {
            const char *manifest;
            const char *expected;
        } cases[] = {
            {"", "must return a table"},
            {"return 1", "must be a table"},
            {"return { name = 'other', version = '1.0.0' }", "folder name"},
            {"return { name = 'p', version = '1.0' }", "look like 1.2.3"},
            {"return { name = 'p', version = '1..0' }", "look like 1.2.3"},
            {"return { name = 'p', version = '1.0.0', x = 1 }",
             "unknown key 'x'"},
            {"return { name = tostring('p'), version = '1.0.0' }", "tostring"},
        };
        for (const auto &test : cases) {
            Directory directory;
            directory.package("p", "");
            directory.write("packages/p/package.lua", test.manifest);
            CAPTURE(test.manifest);
            CHECK(contains(directory.error(), test.expected));
        }
    }
}

TEST_CASE("machines and rules stay in their package's namespace") {
    Directory directory;
    directory.package("mod", "register.machine('base:m', { initial = 'a', "
                             "states = { a = {} } })");
    CHECK(contains(directory.error(), "namespace of package 'mod'"));
    directory.package("mod", "register.rule('base:r', {})");
    CHECK(contains(directory.error(), "namespace of package 'mod'"));
}

TEST_CASE("a look names a model file of a package") {
    Directory directory;
    directory.package("base", "register.entity('base:e', { components = {}, "
                              "look = 'base:house' })");
    directory.write("packages/base/models/house.glb", "");
    directory.write("packages/mod/models/hut.glb", "");
    directory.package("mod",
                      "register.entity('mod:a', { components = {}, "
                      "look = 'base:house' }) "
                      "register.override.entity('base:e', "
                      "{ look = 'mod:hut' })",
                      "'base'");
    const content::Content content = directory.load();
    REQUIRE(content.models.size() == 2);
    CHECK(content.models[0].name == "base:house");
    CHECK(content.models[1].name == "mod:hut");
    CHECK(content.models[1].path.ends_with("mod/models/hut.glb"));
    CHECK(content.entities[0].look == 1u); // overridden
    CHECK(content.entities[1].look == 0u);
}

TEST_CASE("a bad look stops the boot") {
    Directory directory;
    directory.write("outside.glb", "");
    const auto with_look = [&](const std::string &look) {
        directory.package("p", "register.entity('p:e', { components = {}, "
                               "look = " +
                                   look + " })");
        return directory.error();
    };
    CHECK(contains(with_look("'p:nothing'"), "was not found"));
    CHECK(contains(with_look("'q:nothing'"), "no package 'q'"));
    CHECK(contains(with_look("'../x'"), "namespace:name"));
    CHECK(contains(with_look("3"), "must be a string"));
    fs::create_directories(directory.root / "packages/p/models");
    fs::create_symlink(directory.root / "outside.glb",
                       directory.root / "packages/p/models/link.glb");
    CHECK(contains(with_look("'p:link'"), "leads outside"));
    CHECK_THROWS(script::load_script(
        "register.entity('t:e', { components = {}, look = 't:x' })"));
}

TEST_CASE("include runs files of the package") {
    Directory directory;
    directory.package("p", "include('sub/part.lua')");
    directory.write("packages/p/sub/part.lua", "register.component('p:c', {})");
    CHECK(directory.load().components.size() == 1);
}

TEST_CASE("scripts cannot read outside their package or compile code") {
    Directory directory;
    directory.write("secret.lua", "register.component('p:secret', {})");
    directory.package("other", "");
    const struct {
        const char *init;
        const char *expected;
    } cases[] = {
        {"include('../../secret.lua')", "not a path inside"},
        {"include('../other/init.lua')", "not a path inside"},
        {"include('/etc/hostname.lua')", "not a path inside"},
        {"include('init')", "must be a .lua file"},
        {"include('nothing.lua')", "was not found"},
        {"include('link.lua')", "leads outside"},
        {"include('init.lua')", "nested too deeply"},
        {"assert(dofile == nil and loadfile == nil and load == nil and "
         "require == nil and io == nil and os == nil, 'open') "
         "error('closed')",
         "closed"},
        {"\x1bLua", "binary"},
    };
    for (const auto &test : cases) {
        directory.package("p", test.init);
        const fs::path link = directory.root / "packages/p/link.lua";
        fs::remove(link);
        fs::create_symlink(directory.root / "secret.lua", link);
        CAPTURE(test.init);
        const std::string error = directory.error();
        CAPTURE(error);
        CHECK(contains(error, test.expected));
    }
}

TEST_CASE("one package does not see the globals of another") {
    Directory directory;
    directory.package("a", "register = nil shared = 1");
    directory.package("b", "assert(shared == nil) "
                           "register.component('b:c', {})");
    CHECK(directory.load().components.size() == 1);
}

TEST_CASE("a dependent package rewrites an activity") {
    const std::string base =
        "register.machine('base:m', { initial = 'a', states = { a = {} } }) "
        "register.activity('base:m', 'a', 'waits')";
    const std::string override_call =
        "register.override.activity('base:m', 'a', 'espera')";
    Directory directory;
    directory.package("base", base);
    directory.package("mod", override_call, "'base'");
    const content::Content content = directory.load();
    REQUIRE(content.activities.size() == 1);
    CHECK(content.activities[0].texts == std::vector<std::string>{"espera"});

    Directory without;
    without.package("base", base);
    without.package("mod", override_call);
    CHECK_THROWS_WITH(without.load(), doctest::Contains("depends on 'base'"));
}

TEST_CASE("a dependent package rewrites a message") {
    const std::string base = "register.message('base:hi', 'hello')";
    const std::string override_call =
        "register.override.message('base:hi', 'ola')";
    Directory directory;
    directory.package("base", base);
    directory.package("mod", override_call, "'base'");
    const content::Content content = directory.load();
    REQUIRE(content.messages.size() == 1);
    CHECK(content.messages[0].texts == std::vector<std::string>{"ola"});

    Directory without;
    without.package("base", base);
    without.package("mod", override_call);
    CHECK(contains(without.error(), "needs a package that depends"));
}
