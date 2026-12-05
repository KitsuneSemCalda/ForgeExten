#include <doctest/doctest.h>

#include "server/interest.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <set>
#include <vector>

using namespace forgeexten;

// Who is told about whom, against the plain way of looking at all (ADR 0034).

namespace {

using Views = std::vector<runtime::EntityView>;

runtime::EntityView at(std::uint32_t index, float x, float z) {
    return {ecs::Entity{index, 1}, 1, 2, std::array<float, 3>{x, 0.0f, z}};
}

Views scatter(std::uint32_t n, float side, std::uint32_t seed) {
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> place(0.0f, side);
    Views views;
    for (std::uint32_t i = 0; i < n; ++i) {
        views.push_back(at(i, place(random), place(random)));
    }
    return views;
}

// The distances, squared, of what a viewer should be told: the viewer first.
std::vector<float> plain(const Views &views, std::uint32_t viewer,
                         float radius) {
    std::vector<float> distances;
    const auto &p = *views[viewer].position;
    for (std::uint32_t i = 0; i < views.size(); ++i) {
        if (!views[i].position) {
            continue;
        }
        const float dx = (*views[i].position)[0] - p[0];
        const float dz = (*views[i].position)[2] - p[2];
        const float squared = dx * dx + dz * dz;
        if (squared <= radius * radius) {
            distances.push_back(i == viewer ? -1.0f : squared);
        }
    }
    std::ranges::sort(distances);
    if (distances.size() > net::max_pieces) {
        distances.resize(net::max_pieces);
    }
    return distances;
}

std::vector<float> told(const Views &views, std::uint32_t viewer, float radius,
                        const std::vector<net::Piece> &pieces) {
    std::vector<float> distances;
    const auto &p = *views[viewer].position;
    for (const net::Piece &piece : pieces) {
        const float dx = piece.position[0] - p[0];
        const float dz = piece.position[2] - p[2];
        distances.push_back(
            piece.id == views[viewer].entity.index ? -1.0f : dx * dx + dz * dz);
        (void)radius;
    }
    std::ranges::sort(distances);
    return distances;
}

} // namespace

TEST_CASE("a player is told what the plain look over all would tell it") {
    for (const auto &[n, side, radius] :
         {std::tuple{50u, 60.0f, 30.0f}, std::tuple{500u, 200.0f, 30.0f},
          std::tuple{3000u, 300.0f, 30.0f}, std::tuple{3000u, 40.0f, 30.0f}}) {
        CAPTURE(n);
        CAPTURE(side);
        const Views views = scatter(n, side, n);
        server::Interest interest(n);
        interest.build(views, radius);
        std::vector<net::Piece> pieces;
        for (std::uint32_t viewer = 0; viewer < n; viewer += 7) {
            interest.near(viewer, pieces);
            CHECK(pieces.size() <= net::max_pieces);
            CHECK(told(views, viewer, radius, pieces) ==
                  plain(views, viewer, radius));
        }
    }
}

TEST_CASE("the viewer is always told about itself") {
    Views views = scatter(2000, 20.0f, 3); // all of them crowded together
    server::Interest interest(2000);
    interest.build(views, 30.0f);
    std::vector<net::Piece> pieces;
    for (std::uint32_t viewer : {0u, 1u, 999u, 1999u}) {
        interest.near(viewer, pieces);
        REQUIRE(pieces.size() == net::max_pieces);
        CHECK(std::ranges::any_of(pieces, [&](const net::Piece &piece) {
            return piece.id == viewer;
        }));
    }
    const Views alone = {at(7, 5.0f, 5.0f)};
    interest.build(alone, 30.0f);
    interest.near(0, pieces);
    REQUIRE(pieces.size() == 1);
    CHECK(pieces[0].id == 7);
    CHECK(pieces[0].type == 1);
    CHECK(pieces[0].state == 2);
    CHECK(pieces[0].position[0] == 5.0f);
}

TEST_CASE("a viewer with no place, or no such viewer, is told nothing") {
    Views views = {at(0, 0, 0), at(1, 1, 1)};
    views[1].position = std::nullopt;
    server::Interest interest(4);
    interest.build(views, 10.0f);
    std::vector<net::Piece> pieces = {net::Piece{}};
    interest.near(1, pieces);
    CHECK(pieces.empty());
    pieces = {net::Piece{}};
    interest.near(99, pieces);
    CHECK(pieces.empty());
    interest.near(0, pieces);
    CHECK(pieces.size() == 1); // the one without a place is not told
}

TEST_CASE("places that are not numbers are left out") {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    Views views = {at(0, 0, 0), at(1, nan, 0), at(2, 0, inf), at(3, 1.0e9f, 0),
                   at(4, 1, 1)};
    server::Interest interest(8);
    interest.build(views, 10.0f);
    std::vector<net::Piece> pieces;
    interest.near(0, pieces);
    std::set<std::uint32_t> ids;
    for (const net::Piece &piece : pieces) {
        ids.insert(piece.id);
    }
    CHECK(ids == std::set<std::uint32_t>{0, 4});
    interest.near(1, pieces); // a viewer that is not a number
    CHECK(pieces.empty());
}

TEST_CASE("the edge of the radius is in, just past it is out") {
    const Views views = {at(0, 0, 0), at(1, 10, 0), at(2, 10.01f, 0),
                         at(3, 0, -10), at(4, -7.1f, 7.1f)};
    server::Interest interest(8);
    interest.build(views, 10.0f);
    std::vector<net::Piece> pieces;
    interest.near(0, pieces);
    std::set<std::uint32_t> ids;
    for (const net::Piece &piece : pieces) {
        ids.insert(piece.id);
    }
    // 4 is at 10.04 meters, past the edge
    CHECK(ids == std::set<std::uint32_t>{0, 1, 3});
}

TEST_CASE("a grid built again knows nothing of the one before") {
    server::Interest interest(4); // smaller than the worlds: it grows
    std::vector<net::Piece> pieces;
    for (std::uint32_t round = 0; round < 3; ++round) {
        const Views views = scatter(100 + 900 * round, 80.0f, round + 11);
        interest.build(views, 25.0f);
        for (std::uint32_t viewer = 0; viewer < views.size(); viewer += 13) {
            interest.near(viewer, pieces);
            CHECK(told(views, viewer, 25.0f, pieces) ==
                  plain(views, viewer, 25.0f));
        }
    }
}

TEST_CASE("odd radii and places do not break the grid") {
    const Views views = {at(0, 0, 0), at(1, 1.0e5f, -1.0e5f), at(2, 0.5f, 0)};
    server::Interest interest(4);
    std::vector<net::Piece> pieces;
    for (const float radius : {1.0e-9f, 0.0f, -5.0f, 1.0e9f}) {
        CAPTURE(radius);
        interest.build(views, radius);
        interest.near(0, pieces);
        CHECK_FALSE(pieces.empty());
        CHECK(pieces.size() <= 3);
    }
}

// Timings, not checks: run with `--no-skip` on a release build. ADR 0034.
TEST_CASE("bench: the grid against the plain look over all" * doctest::skip()) {
    struct Case {
        std::uint32_t entities, players;
        float crowd; // the part of the players in one square of 60 meters
    };
    for (const Case &c : {Case{6000, 1000, 0.0f}, Case{50000, 5000, 0.0f},
                          Case{110000, 10000, 0.0f}, Case{50000, 5000, 0.2f},
                          Case{110000, 10000, 0.1f}}) {
        const float radius = 60.0f;
        const float density =
            50.0f / (3.14159f * 30.0f * 30.0f); // about 50 near
        const float side = std::sqrt(static_cast<float>(c.entities) / density);
        std::mt19937 random(5);
        std::uniform_real_distribution<float> place(0.0f, side);
        std::uniform_real_distribution<float> square(-30.0f, 30.0f);
        Views views;
        for (std::uint32_t i = 0; i < c.entities; ++i) {
            const bool crowded = i < c.players * c.crowd;
            views.push_back(crowded ? at(i, side / 2 + square(random),
                                         side / 2 + square(random))
                                    : at(i, place(random), place(random)));
        }
        const auto now = [] { return std::chrono::steady_clock::now(); };
        const auto ms = [](auto a, auto b) {
            return std::chrono::duration<double, std::milli>(b - a).count();
        };
        server::Interest interest(c.entities);
        std::vector<net::Piece> pieces;
        std::size_t told_total = 0;
        const auto start = now();
        interest.build(views, radius);
        const auto built = now();
        for (std::uint32_t viewer = 0; viewer < c.players; ++viewer) {
            interest.near(viewer, pieces);
            told_total += pieces.size();
        }
        const auto done = now();
        // the plain way, for a tenth of the players, scaled up
        const std::uint32_t sample = std::max(c.players / 10, 1u);
        std::size_t plain_total = 0;
        const auto plain_start = now();
        for (std::uint32_t viewer = 0; viewer < sample; ++viewer) {
            const auto &p = *views[viewer].position;
            for (const runtime::EntityView &view : views) {
                const float dx = (*view.position)[0] - p[0];
                const float dz = (*view.position)[2] - p[2];
                plain_total += dx * dx + dz * dz <= radius * radius;
            }
        }
        const auto plain_done = now();
        std::printf("entities %u players %u crowd %.1f: grid build %.2f ms, "
                    "%u viewers %.2f ms (%.1f told each); plain %.2f ms for "
                    "all viewers (%.1f near)\n",
                    c.entities, c.players, c.crowd, ms(start, built), c.players,
                    ms(built, done),
                    static_cast<double>(told_total) / c.players,
                    ms(plain_start, plain_done) * c.players / sample,
                    static_cast<double>(plain_total) / sample);
    }
}
