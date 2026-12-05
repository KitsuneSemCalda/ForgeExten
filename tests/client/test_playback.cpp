#include <doctest/doctest.h>

#include "client/playback.hpp"

#include <cmath>
#include <vector>

using namespace forgeexten;

namespace {

// A walker at x = tick / 10, and what else is given.
void tell(net::DeltaReceiver &received, std::uint64_t tick,
          std::vector<net::Piece> more = {}) {
    net::Snapshot snapshot{tick, std::move(more)};
    snapshot.pieces.push_back(
        {5, 0, 0, {static_cast<float>(tick) / 10.0f, 0.0f, 0.0f}});
    std::vector<std::uint8_t> bytes;
    net::encode(snapshot, bytes);
    REQUIRE(received.receive(bytes).has_value());
}

const net::Piece *find(const std::vector<net::Piece> &pieces,
                       std::uint32_t id) {
    for (const net::Piece &piece : pieces) {
        if (piece.id == id) {
            return &piece;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("the states around a moment are found") {
    net::DeltaReceiver received;
    CHECK(received.around(10.0).first == nullptr);
    CHECK(received.around(10.0).second == nullptr);
    for (const std::uint64_t tick : {3, 6, 12}) {
        tell(received, tick);
    }
    CHECK(received.around(7.5).first->tick == 6);
    CHECK(received.around(7.5).second->tick == 12);
    CHECK(received.around(6.0).first->tick == 6);
    CHECK(received.around(12.0).first->tick == 12);
    CHECK(received.around(12.0).second == nullptr);
    CHECK(received.around(1.0).first->tick == 3); // before all: the oldest
    CHECK(received.around(1.0).second == nullptr);
}

TEST_CASE("what moves is drawn a little in the past, a bit every frame") {
    net::DeltaReceiver received;
    client::Playback playback;
    std::vector<net::Piece> out;
    playback.frame(received, out);
    CHECK(out.empty());

    std::uint64_t server = 0;
    float before = -1.0f;
    for (int frame = 0; frame < 300; ++frame) {
        ++server;
        if (server % 3 == 0) {
            tell(received, server);
        }
        playback.frame(received, out);
        if (frame < 30) {
            if (!out.empty()) {
                before = out[0].position[0];
            }
            continue;
        }
        REQUIRE(out.size() == 1);
        // one tick of walk each frame, with no stop and no jump
        CHECK(out[0].position[0] - before ==
              doctest::Approx(0.1f).epsilon(0.05));
        before = out[0].position[0];
        const double behind = static_cast<double>(server) - playback.clock();
        CHECK(behind > 5.0);
        CHECK(behind < 9.0);
    }
}

TEST_CASE("one state lost does not stop what moves, and silence does") {
    net::DeltaReceiver received;
    client::Playback playback;
    std::vector<net::Piece> out;
    float before = 0.0f;
    int still = 0;
    for (std::uint64_t server = 1; server <= 400; ++server) {
        // one state is lost at tick 150, and nothing arrives after 300
        if (server % 3 == 0 && server != 150 && server <= 300) {
            tell(received, server);
        }
        playback.frame(received, out);
        if (out.empty()) {
            continue;
        }
        const float way = out[0].position[0] - before;
        before = out[0].position[0];
        CHECK(way >= 0.0f); // never backwards
        if (server > 60 && server < 300) {
            CHECK(way > 0.05f);
        }
        if (server > 330) {
            still += way == 0.0f ? 1 : 0;
        }
    }
    CHECK(still == 70);
    CHECK(before == doctest::Approx(30.0f)); // the newest, and no further
}

TEST_CASE("a thing comes, goes and jumps when its states say so") {
    net::DeltaReceiver received;
    client::Playback playback;
    std::vector<net::Piece> out;
    const net::Piece gone{2, 1, 0, {1.0f, 0.0f, 1.0f}};
    const net::Piece come{9, 1, 0, {2.0f, 0.0f, 2.0f}};
    tell(received, 100, {gone, {7, 1, 0, {0.0f, 0.0f, 0.0f}}});
    tell(received, 110, {come, {7, 1, 0, {50.0f, 0.0f, 0.0f}}});
    playback.frame(received, out); // the clock starts at 104
    CHECK(playback.clock() == 104.0);
    REQUIRE(out.size() == 3);
    CHECK(find(out, 2) != nullptr); // still there until 110
    CHECK(find(out, 9) == nullptr);
    CHECK(find(out, 5)->position[0] == doctest::Approx(10.4f));
    CHECK(find(out, 7)->position[0] == 0.0f); // 50 m is not walked
    // far ahead: another world, and the clock goes there at once
    tell(received, 5000);
    playback.frame(received, out);
    CHECK(playback.clock() == 4994.0);
}
