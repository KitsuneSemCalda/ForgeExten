#include <doctest/doctest.h>

#include "AK/sparse_set.hpp"

#include <vector>

namespace {
std::vector<float> two(float x, float y) { return {x, y}; }
} // namespace

TEST_CASE("erase keeps the other rows reachable") {
    AK::SparseSet set(2);
    set.reserve(8);
    set.insert(1, two(10, 11));
    set.insert(4, two(40, 41));
    set.insert(6, two(60, 61));
    set.erase(1);
    CHECK(set.size() == 2);
    CHECK_FALSE(set.contains(1));
    CHECK(set.value(4, 0) == 40);
    CHECK(set.value(4, 1) == 41);
    CHECK(set.value(6, 1) == 61);
    set.erase(6);
    CHECK(set.value(4, 0) == 40);
}

TEST_CASE("a row and a column reach the same value as value()") {
    AK::SparseSet set(2);
    set.reserve(8);
    set.insert(1, two(10, 11));
    set.insert(4, two(40, 41));
    CHECK(set.row_of(2) == AK::SparseSet::none);
    CHECK(set.row_of(100) == AK::SparseSet::none);
    CHECK(set.column(1)[set.row_of(4)] == 41);
    CHECK(&set.column(0)[set.row_of(1)] == &set.value(1, 0));
    set.erase(1); // the last row moves into the hole
    CHECK(set.row_of(1) == AK::SparseSet::none);
    CHECK(set.column(1)[set.row_of(4)] == 41);
}
