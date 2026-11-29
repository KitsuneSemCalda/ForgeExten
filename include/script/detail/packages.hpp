#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace forgeexten::script {

struct Package {
    std::string name;
    std::string version;
    std::vector<std::string> depends;
    std::filesystem::path root;
};

} // namespace forgeexten::script
