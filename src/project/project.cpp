#include "project/project.hpp"

#include <fstream>
#include <stdexcept>
#include <string>

namespace forgeexten::project {

namespace {

namespace fs = std::filesystem;

// The headers are generated from skills/*/SKILL.md by xmake.lua, and end in 0.
constexpr char content_skill[] = {
#include "forgeexten-content.h"
};
constexpr char game_skill[] = {
#include "forgeexten-game.h"
};
constexpr char debug_skill[] = {
#include "forgeexten-debug.h"
};
constexpr char behavior_skill[] = {
#include "forgeexten-behavior.h"
};

struct Skill {
    const char *name;
    const char *text;
};
constexpr Skill skills[] = {
    {"forgeexten-content", content_skill},
    {"forgeexten-game", game_skill},
    {"forgeexten-debug", debug_skill},
    {"forgeexten-behavior", behavior_skill},
};

void write_file(const fs::path &file, std::string_view text) {
    std::ofstream stream(file, std::ios::binary);
    stream << text;
    stream.close();
    if (!stream) {
        throw std::runtime_error("cannot write " + file.string());
    }
}

} // namespace

fs::path create_game(const fs::path &parent, std::string_view name) {
    if (name.empty() ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") !=
            std::string_view::npos) {
        throw std::runtime_error("game name '" + std::string(name) +
                                 "' must use a-z, 0-9 and _");
    }
    const fs::path game = parent / name;
    if (fs::exists(fs::symlink_status(game))) {
        throw std::runtime_error(game.string() + " already exists");
    }
    const fs::path package = game / "packages" / name;
    fs::create_directories(package);
    write_file(package / "package.lua",
               "return { name = \"" + std::string(name) +
                   "\", version = \"0.1.0\", depends = {} }\n");
    write_file(package / "init.lua", "");
    return game;
}

void install_skills(const fs::path &directory) {
    for (const Skill &skill : skills) {
        fs::create_directories(directory / skill.name);
        write_file(directory / skill.name / "SKILL.md", skill.text);
    }
}

} // namespace forgeexten::project
