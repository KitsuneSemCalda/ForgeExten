#include <doctest/doctest.h>

#include "render/feed.hpp"

#include <string>

using namespace forgeexten;

TEST_CASE("a feed keeps the last lines, each for a while") {
    render::Feed feed;
    CHECK(feed.size() == 0);
    for (int i = 0; i < 8; ++i) {
        feed.add("line " + std::to_string(i));
    }
    REQUIRE(feed.size() == render::Feed::lines);
    CHECK(feed.line(0) == "line 2");
    CHECK(feed.line(5) == "line 7");
    for (std::uint32_t i = 0; i < render::Feed::frames - 1; ++i) {
        feed.step();
    }
    feed.add("late");
    CHECK(feed.size() == render::Feed::lines);
    feed.step(); // the older ones end, the late one stays
    REQUIRE(feed.size() == 1);
    CHECK(feed.line(0) == "late");
    for (std::uint32_t i = 0; i < render::Feed::frames; ++i) {
        feed.step();
    }
    CHECK(feed.size() == 0);
}
