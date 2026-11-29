#pragma once

#include <filesystem>
#include <string_view>

namespace forgeexten::project {

// Tools for whoever makes a game with the engine. Both throw on failure.

// Creates `parent`/`name` with one empty package called `name`, and returns
// the game folder. The name uses a-z, 0-9 and _. An existing path is left
// untouched.
std::filesystem::path create_game(const std::filesystem::path &parent,
                                  std::string_view name);

// Writes the skills built into the engine to `directory`/<skill>/SKILL.md,
// replacing earlier versions of those files.
void install_skills(const std::filesystem::path &directory);

} // namespace forgeexten::project
