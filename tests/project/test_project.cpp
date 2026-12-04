#include <doctest/doctest.h>

#include "project/project.hpp"
#include "script/script.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

using namespace forgeexten;

namespace {

namespace fs = std::filesystem;

// An empty folder that is removed at the end of the test.
struct Folder {
    fs::path root = fs::temp_directory_path() / "forgeexten_test_project";

    Folder() {
        fs::remove_all(root);
        fs::create_directories(root);
    }
    ~Folder() { fs::remove_all(root); }
};

std::string read(const fs::path &file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}

// The text of every ```lua block.
std::string lua_blocks(const std::string &markdown) {
    std::string code;
    std::size_t start = markdown.find("```lua\n");
    while (start != std::string::npos) {
        start += 7;
        const std::size_t end = markdown.find("```", start);
        code += markdown.substr(start, end - start);
        start = markdown.find("```lua\n", end);
    }
    return code;
}

} // namespace

TEST_CASE("a new game has one empty package that boots") {
    Folder folder;
    const fs::path game = project::create_game(folder.root, "my_game");
    CHECK(game == folder.root / "my_game");
    CHECK(read(game / "packages/my_game/init.lua").empty());

    const content::Content content =
        script::load_packages((game / "packages").string());
    CHECK(content.components.empty());
    CHECK(content.scenes.empty());
}

TEST_CASE("a new game refuses bad names and existing paths") {
    Folder folder;
    for (const char *name : {"", "My", "a-b", "a/b", "..", "a b", "a\"b"}) {
        CAPTURE(name);
        CHECK_THROWS_AS(project::create_game(folder.root, name),
                        std::runtime_error);
    }
    CHECK(fs::is_empty(folder.root));

    std::ofstream(folder.root / "taken") << "keep";
    CHECK_THROWS_AS(project::create_game(folder.root, "taken"),
                    std::runtime_error);
    CHECK(read(folder.root / "taken") == "keep");
}

TEST_CASE("installed skills match the repository and replace old copies") {
    Folder folder;
    fs::create_directories(folder.root / "forgeexten-game");
    std::ofstream(folder.root / "forgeexten-game/SKILL.md")
        << std::string(100000, 'x');
    std::ofstream(folder.root / "forgeexten-game/notes.txt") << "keep";

    project::install_skills(folder.root);

    std::size_t count = 0;
    for (const fs::directory_entry &entry : fs::directory_iterator("skills")) {
        const std::string name = entry.path().filename().string();
        CAPTURE(name);
        const std::string text = read(entry.path() / "SKILL.md");
        CHECK(read(folder.root / name / "SKILL.md") == text);
        CHECK(text.starts_with("---\nname: " + name + "\ndescription: "));
        const std::size_t start = text.find("description: ") + 13;
        CHECK(text.find('\n', start) - start <= 1024);
        ++count;
    }
    CHECK(count == 4);
    CHECK(read(folder.root / "forgeexten-game/notes.txt") == "keep");
}

TEST_CASE("the example in the content skill loads") {
    const content::Content content = script::load_script(
        lua_blocks(read("skills/forgeexten-content/SKILL.md")));
    CHECK(content.components.size() == 11);
    CHECK(content.systems.size() == 2);
    CHECK(content.machines.size() == 9);
    CHECK(content.rules.size() == 4);
    CHECK(content.scenes.size() == 4);
    CHECK(content.scenery.size() == 1);
    CHECK(content.hud.has_value());
    CHECK(content.zones.size() == 2);
    CHECK(content.camera.has_value());
}
