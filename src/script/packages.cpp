#include "script/detail/packages.hpp"
#include "AK/red_black_tree.hpp"
#include "script/detail/loader.hpp"
#include "script/detail/sandbox.hpp"
#include "script/script.hpp"

#include <algorithm>
#include <queue>

namespace forgeexten::script {

namespace {

namespace fs = std::filesystem;

Package read_manifest(const fs::path &root) {
    Package package;
    package.root = root;
    package.name = root.filename().string();
    if (!is_identifier(package.name)) {
        fail("package folder '" + package.name + "' must use a-z, 0-9 and _");
    }
    const std::string what = "package " + package.name + ": package.lua";
    sol::state lua; // no libraries: a manifest is data
    const auto result = run_text(lua, read_package_file(package, "package.lua"),
                                 "@" + package.name + "/package.lua");
    if (result.return_count() != 1) {
        fail(what + " must return a table");
    }
    const Table table = read_table(result.get<sol::object>(), what);
    reject_unknown_keys(table, what, {"name", "version", "depends"});
    if (read_string(take(table, "name"), what + ".name") != package.name) {
        fail(what + ".name must be the folder name");
    }
    package.version = read_string(take(table, "version"), what + ".version");
    if (std::ranges::count(package.version, '.') != 2 ||
        package.version.find_first_not_of("0123456789.") != std::string::npos ||
        package.version.starts_with('.') || package.version.ends_with('.') ||
        package.version.find("..") != std::string::npos) {
        fail(what + ".version must look like 1.2.3");
    }
    if (const auto depends = take(table, "depends"); !is_nil(depends)) {
        for (const auto &value : read_list(depends, what + ".depends")) {
            package.depends.push_back(read_string(value, what + ".depends"));
        }
    }
    return package;
}

std::vector<Package> find_packages(const std::string &directory) {
    if (!fs::is_directory(directory)) {
        fail("package directory '" + directory + "' was not found");
    }
    std::vector<Package> packages;
    for (const fs::directory_entry &entry : fs::directory_iterator(directory)) {
        if (entry.is_directory() &&
            !entry.path().filename().string().starts_with('.')) {
            packages.push_back(read_manifest(entry.path()));
        }
    }
    if (packages.empty()) {
        fail("no package in '" + directory + "'");
    }
    return packages;
}

// Dependencies first, ties broken by name: takes, again and again, the first
// package by name whose dependencies are all in.
std::vector<Package> load_order(std::vector<Package> packages) {
    const auto count = static_cast<std::uint32_t>(packages.size());
    AK::RedBlackTree<std::string, std::uint32_t>
        by_name; // name -> in `packages`
    by_name.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        VERIFY(by_name.insert(packages[i].name, i)); // folder names are unique
    }
    // `sorted` lists the packages by name; `rank` is the inverse
    std::vector<std::uint32_t> sorted;
    std::vector<std::uint32_t> rank(count);
    by_name.for_each([&](const std::string &, std::uint32_t i) {
        rank[i] = static_cast<std::uint32_t>(sorted.size());
        sorted.push_back(i);
    });

    std::vector<std::vector<std::uint32_t>> dependents(count);
    std::vector<std::size_t> waiting(count);
    for (const std::uint32_t i : sorted) {
        for (const std::string &needed : packages[i].depends) {
            const std::uint32_t *found = by_name.find(needed);
            if (found == nullptr) {
                fail("package " + packages[i].name + " depends on '" + needed +
                     "', which is missing");
            }
            dependents[*found].push_back(i);
            ++waiting[i];
        }
    }

    // ranks of the packages that wait for nothing, smallest first
    std::priority_queue<std::uint32_t, std::vector<std::uint32_t>,
                        std::greater<>>
        ready;
    for (const std::uint32_t i : sorted) {
        if (waiting[i] == 0) {
            ready.push(rank[i]);
        }
    }
    std::vector<std::uint32_t> order;
    for (std::uint32_t round = 0; round < count && !ready.empty(); ++round) {
        const std::uint32_t next = sorted[ready.top()];
        ready.pop();
        order.push_back(next);
        for (const std::uint32_t dependent : dependents[next]) {
            if (--waiting[dependent] == 0) {
                ready.push(rank[dependent]);
            }
        }
    }
    if (order.size() < count) {
        for (const std::uint32_t i : sorted) {
            if (waiting[i] != 0) {
                fail("a dependency cycle blocks package " + packages[i].name);
            }
        }
    }
    std::vector<Package> ordered;
    ordered.reserve(count);
    for (const std::uint32_t i : order) {
        ordered.push_back(std::move(packages[i]));
    }
    return ordered;
}

} // namespace

content::Content load_packages(const std::string &directory) {
    Loader loader;
    const std::vector<Package> packages = load_order(find_packages(directory));
    loader.packages = &packages;
    for (const Package &package : packages) {
        run_package(loader, package);
    }
    loader.finish();
    return std::move(loader.content);
}

} // namespace forgeexten::script
