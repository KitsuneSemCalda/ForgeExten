#include <doctest/doctest.h>

#include "core/red_black_tree.hpp"

#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace forgeexten;

namespace {

std::vector<std::pair<int, int>>
contents(const core::RedBlackTree<int, int> &tree) {
    std::vector<std::pair<int, int>> result;
    tree.for_each([&](int key, int value) { result.emplace_back(key, value); });
    return result;
}

// Inserts the keys, checking the tree against std::map after each one.
void check_against_map(const std::vector<int> &keys) {
    core::RedBlackTree<int, int> tree;
    std::map<int, int> expected;
    int value = 0;
    for (const int key : keys) {
        ++value;
        const bool added = expected.emplace(key, value).second;
        const auto result = tree.insert(key, value);
        REQUIRE(result.has_value() == added);
        REQUIRE(tree.valid());
    }
    CHECK(tree.size() == expected.size());
    CHECK(contents(tree) ==
          std::vector<std::pair<int, int>>(expected.begin(), expected.end()));
    for (const auto &[key, stored] : expected) {
        REQUIRE(tree.find(key) != nullptr);
        CHECK(*tree.find(key) == stored);
    }
}

} // namespace

TEST_CASE("an empty tree") {
    core::RedBlackTree<int, int> tree;
    CHECK(tree.valid());
    CHECK(tree.find(1) == nullptr);
    CHECK(contents(tree).empty());
}

TEST_CASE("ascending, descending and random keys keep the tree balanced") {
    std::vector<int> ascending, descending, random;
    std::mt19937 generator(1);
    for (int i = 0; i < 500; ++i) {
        ascending.push_back(i);
        descending.push_back(-i);
        random.push_back(static_cast<int>(generator() % 300)); // repeats
    }
    check_against_map(ascending);
    check_against_map(descending);
    check_against_map(random);
}

TEST_CASE("text keys, with duplicates refused and values kept") {
    core::RedBlackTree<std::string, int> tree;
    REQUIRE(tree.insert("b", 2));
    REQUIRE(tree.insert("a", 1));
    CHECK(tree.insert("b", 9).error() == core::TreeError::duplicate_key);
    CHECK(*tree.find("b") == 2);
    CHECK(tree.find(std::string_view("a")) != nullptr);
    CHECK(tree.find("c") == nullptr);
}
