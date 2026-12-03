#include <doctest/doctest.h>

#include "net/delta.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <random>
#include <vector>

using namespace forgeexten;

// Telling a player only what changed, with messages that get lost (ADR 0035).

namespace {

net::Piece piece(std::uint32_t id, float x, float z, std::uint16_t state = 0) {
    return {id, 1, state, {x, 0.0f, z}};
}

bool equal(const net::Piece &a, const net::Piece &b) {
    return a.id == b.id && a.type == b.type && a.state == b.state &&
           std::memcmp(a.position.data(), b.position.data(), 12) == 0;
}

bool equal(const std::vector<net::Piece> &a, std::vector<net::Piece> b) {
    std::ranges::sort(b, {}, &net::Piece::id);
    return a.size() == b.size() &&
           std::ranges::equal(
               a, b, [](const auto &x, const auto &y) { return equal(x, y); });
}

net::Snapshot snap(std::uint64_t tick, std::vector<net::Piece> pieces) {
    return {tick, std::move(pieces)};
}

} // namespace

TEST_CASE("a delta and an ack come back the way they went") {
    std::vector<std::uint8_t> bytes;
    net::Delta sent;
    sent.tick = 30;
    sent.baseline = 27;
    sent.changed = {piece(4, 1.5f, -2.0f, 3), piece(9, 0, 0)};
    sent.removed = {2, 7, 8};
    net::encode(sent, bytes);
    CHECK(net::kind_of(bytes) == net::Kind::delta);
    net::Delta got;
    got.changed.reserve(net::max_pieces);
    REQUIRE(net::decode(bytes, got));
    CHECK(got.tick == 30);
    CHECK(got.baseline == 27);
    REQUIRE(got.changed.size() == 2);
    CHECK(equal(got.changed[0], sent.changed[0]));
    CHECK(got.removed == sent.removed);

    net::Ack ack;
    net::encode(net::Ack{42}, bytes);
    CHECK(net::kind_of(bytes) == net::Kind::ack);
    REQUIRE(net::decode(bytes, ack));
    CHECK(ack.tick == 42);
}

TEST_CASE("a delta that is not one is refused and leaves the output alone") {
    std::vector<std::uint8_t> bytes;
    net::Delta good;
    good.tick = 10;
    good.baseline = 7;
    good.changed = {piece(1, 1, 1)};
    good.removed = {5};
    net::Delta out;
    out.tick = 99;
    out.changed = {piece(77, 0, 0)};

    net::encode(good, bytes);
    bytes.push_back(0); // too long
    CHECK_FALSE(net::decode(bytes, out));
    net::encode(good, bytes);
    bytes.pop_back(); // too short
    CHECK_FALSE(net::decode(bytes, out));
    net::encode(good, bytes);
    bytes[17] = 2; // counts that do not fit the size
    CHECK_FALSE(net::decode(bytes, out));
    net::encode(good, bytes);
    bytes[17] = net::max_pieces + 1;
    CHECK_FALSE(net::decode(bytes, out));
    net::encode(good, bytes);
    bytes[18] = net::max_pieces + 1;
    CHECK_FALSE(net::decode(bytes, out));

    net::Delta back = good; // goes back in time, or stands still
    back.baseline = back.tick;
    net::encode(back, bytes);
    CHECK_FALSE(net::decode(bytes, out));
    back.baseline = back.tick + 1;
    net::encode(back, bytes);
    CHECK_FALSE(net::decode(bytes, out));

    net::Delta bad = good; // a place no camera can use
    bad.changed[0].position[2] = std::numeric_limits<float>::quiet_NaN();
    net::encode(bad, bytes);
    CHECK_FALSE(net::decode(bytes, out));

    CHECK(out.tick == 99);
    CHECK(out.changed[0].id == 77);
}

TEST_CASE("the first message is the whole, and then only what changed") {
    net::DeltaSender sender;
    std::vector<std::uint8_t> bytes;
    CHECK_FALSE(sender.make(snap(3, {piece(1, 0, 0), piece(2, 5, 5)}), bytes));
    CHECK(net::kind_of(bytes) == net::Kind::snapshot);
    // no ack yet: the whole again
    CHECK_FALSE(sender.make(snap(6, {piece(1, 0, 0), piece(2, 5, 5)}), bytes));
    sender.acknowledge(3);
    // nothing changed: a delta with nothing in it
    REQUIRE(sender.make(snap(9, {piece(1, 0, 0), piece(2, 5, 5)}), bytes));
    CHECK(bytes.size() == 19);
    // one moved, one is new, one is gone
    REQUIRE(
        sender.make(snap(12, {piece(2, 6, 5), piece(3, 1, 1), piece(1, 0, 0),
                              piece(4, 2, 2), piece(5, 3, 3)}),
                    bytes));
    net::Delta delta;
    REQUIRE(net::decode(bytes, delta));
    CHECK(delta.baseline == 3);       // the one that was acknowledged
    CHECK(delta.changed.size() == 4); // 2 moved, 3, 4, 5 are new
    sender.acknowledge(12);
    REQUIRE(sender.make(snap(15, {piece(2, 6, 5), piece(3, 1, 1),
                                  piece(1, 0, 0), piece(4, 2, 2)}),
                        bytes));
    REQUIRE(net::decode(bytes, delta));
    CHECK(delta.baseline == 12);
    CHECK(delta.removed == std::vector<std::uint32_t>{5});
    CHECK(delta.changed.empty());
}

TEST_CASE("a delta that would not be smaller is the whole instead") {
    net::DeltaSender sender;
    std::vector<std::uint8_t> bytes;
    sender.make(snap(3, {piece(1, 0, 0), piece(2, 0, 0)}), bytes);
    sender.acknowledge(3);
    // both moved: 19 + 40 bytes against 10 + 40
    CHECK_FALSE(sender.make(snap(6, {piece(1, 1, 0), piece(2, 1, 0)}), bytes));
    CHECK(net::kind_of(bytes) == net::Kind::snapshot);
}

TEST_CASE("an old baseline, a lost one and a wrong ack are not used") {
    std::vector<std::uint8_t> bytes;
    {
        net::DeltaSender sender;
        sender.make(snap(3, {piece(1, 0, 0), piece(2, 0, 0), piece(3, 0, 0)}),
                    bytes);
        sender.acknowledge(3);
        // past max_age ticks: a whole one, to start again
        CHECK_FALSE(
            sender.make(snap(3 + net::DeltaSender::max_age + 1,
                             {piece(1, 0, 0), piece(2, 0, 0), piece(3, 0, 0)}),
                        bytes));
    }
    {
        net::DeltaSender sender;
        sender.make(snap(1, {piece(1, 0, 0), piece(2, 0, 0), piece(3, 0, 0)}),
                    bytes);
        sender.acknowledge(1);
        // more snapshots than the ring keeps, none acknowledged: the baseline
        // is written over, and the sender knows it
        for (std::uint64_t tick = 2; tick <= net::DeltaSender::kept + 1;
             ++tick) {
            sender.make(
                snap(tick, {piece(1, 0, 0), piece(2, 0, 0), piece(3, 0, 0)}),
                bytes);
        }
        CHECK_FALSE(
            sender.make(snap(net::DeltaSender::kept + 2,
                             {piece(1, 0, 0), piece(2, 0, 0), piece(3, 0, 0)}),
                        bytes));
    }
    {
        net::DeltaSender sender;
        sender.make(snap(5, {piece(1, 0, 0), piece(2, 0, 0), piece(3, 0, 0)}),
                    bytes);
        sender.acknowledge(99); // never sent
        CHECK_FALSE(sender.make(
            snap(6, {piece(1, 0, 0), piece(2, 0, 0), piece(3, 0, 0)}), bytes));
        sender.acknowledge(5);
        sender.acknowledge(4); // older than the baseline
        CHECK(sender.make(
            snap(7, {piece(1, 0, 0), piece(2, 0, 0), piece(3, 0, 0)}), bytes));
        net::Delta delta;
        REQUIRE(net::decode(bytes, delta));
        CHECK(delta.baseline == 5);
    }
}

TEST_CASE("the receiver rebuilds the whole from a delta, and refuses what it "
          "cannot use") {
    net::DeltaSender sender;
    net::DeltaReceiver receiver;
    std::vector<std::uint8_t> bytes;
    const std::vector<net::Piece> first = {piece(1, 0, 0), piece(2, 5, 5),
                                           piece(3, 9, 9)};
    sender.make(snap(3, first), bytes);
    // a delta before it has anything to apply it to
    CHECK(receiver.receive(bytes) == 3);
    CHECK(equal(receiver.state().pieces, first));
    sender.acknowledge(3);

    const std::vector<net::Piece> second = {piece(1, 0, 1), piece(3, 9, 9),
                                            piece(4, 2, 2)};
    REQUIRE(sender.make(snap(6, second), bytes));
    const std::vector<std::uint8_t> late_delta = bytes;
    CHECK(receiver.receive(bytes) == 6);
    CHECK(receiver.state().tick == 6);
    CHECK(equal(receiver.state().pieces, second));

    // the same again, or older: ignored, and the state stays
    CHECK(receiver.receive(late_delta) == std::nullopt);
    CHECK(receiver.state().tick == 6);

    // a delta of a baseline that was never had
    net::Delta stray;
    stray.tick = 20;
    stray.baseline = 11;
    stray.changed = {piece(9, 9, 9)};
    net::encode(stray, bytes);
    CHECK(receiver.receive(bytes) == std::nullopt);
    CHECK(equal(receiver.state().pieces, second));

    // not a message of the news
    net::encode(net::Ack{5}, bytes);
    CHECK(receiver.receive(bytes) == std::nullopt);
    CHECK(receiver.receive({}) == std::nullopt);

    // too many pieces after the merge
    net::Delta big;
    big.tick = 30;
    big.baseline = 6;
    for (std::uint32_t id = 100; id < 100 + net::max_pieces; ++id) {
        big.changed.push_back(piece(id, 0, 0));
    }
    net::encode(big, bytes);
    CHECK(receiver.receive(bytes) == std::nullopt);
    CHECK(equal(receiver.state().pieces, second));
}

TEST_CASE("with messages and acks lost, the player is never told wrong") {
    for (const std::uint32_t seed : {1u, 2u, 3u, 4u, 5u}) {
        CAPTURE(seed);
        std::mt19937 random(seed);
        const auto chance = [&](double p) {
            return std::uniform_real_distribution<double>(0, 1)(random) < p;
        };
        net::DeltaSender sender;
        net::DeltaReceiver receiver;
        std::vector<std::uint8_t> bytes;
        std::vector<net::Piece> world;
        for (std::uint32_t id = 0; id < 40; ++id) {
            world.push_back(piece(id, static_cast<float>(id), 0));
        }
        std::uint32_t next_id = 40;
        std::uint64_t tick = 0;
        std::size_t used = 0;
        std::size_t deltas = 0;
        for (int step = 0; step < 3000; ++step) {
            tick += 3;
            // the world moves: some pieces move, some leave, some come
            for (net::Piece &p : world) {
                if (chance(0.2)) {
                    p.position[0] += 0.5f;
                }
                if (chance(0.02)) {
                    p.state = static_cast<std::uint16_t>(p.state + 1);
                }
            }
            if (chance(0.3) && !world.empty()) {
                world.erase(world.begin() + random() % world.size());
            }
            if (chance(0.3) && world.size() < net::max_pieces) {
                world.push_back(piece(next_id++, 1, 1));
            }
            deltas += sender.make(snap(tick, world), bytes);
            if (chance(0.3)) {
                continue; // the message is lost
            }
            if (const auto acked = receiver.receive(bytes)) {
                ++used;
                // what the player has is exactly what the world was
                REQUIRE(*acked == tick);
                REQUIRE(equal(receiver.state().pieces, world));
                if (!chance(0.3)) {
                    sender.acknowledge(*acked); // else the ack is lost
                }
            }
        }
        CHECK(used > 1500);
        CHECK(deltas > 500); // deltas were really used
    }
}

TEST_CASE("pieces past what a snapshot holds are left out") {
    net::Snapshot snapshot;
    snapshot.tick = 1;
    for (std::uint32_t i = 0; i < net::max_pieces + 6; ++i) {
        // ids that fall, so that sorting has to move every piece
        snapshot.pieces.push_back({1000 - i, 1, 2, {0.0f, 0.0f, 0.0f}});
    }
    net::DeltaSender sender;
    std::vector<std::uint8_t> bytes;
    CHECK_FALSE(sender.make(snapshot, bytes));
    net::Snapshot got;
    REQUIRE(net::decode(bytes, got));
    REQUIRE(got.pieces.size() == net::max_pieces);
    // the first max_pieces given, by id
    CHECK(got.pieces.front().id == 1000 - (net::max_pieces - 1));
    CHECK(got.pieces.back().id == 1000);
}
