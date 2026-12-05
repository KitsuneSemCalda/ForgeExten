#include <doctest/doctest.h>

#include "client/client.hpp"
#include "content/fingerprint.hpp"
#include "net/protocol.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"
#include "server/server.hpp"

#include <enet/enet.h>

#include <array>
#include <chrono>
#include <functional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace forgeexten;

// A server and its players over the loopback, in one process (ADR 0033).

namespace {

const std::string world = R"(
register.component("t:walk", { speed = 4, forward = 1 })
register.machine("t:walker", {
    with = { pos = "engine:position", walk = "t:walk" },
    initial = "idle",
    states = {
        idle = { on = { ["t:w_down"] = "forward" } },
        forward = {
            run = behavior.step { value = "pos.z", by = "walk.forward", speed = "walk.speed" },
            on = { ["t:w_up"] = "idle" },
        },
    },
})
register.entity("t:walker", {
    components = { ["engine:position"] = {}, ["t:walk"] = {} },
    machine = "t:walker",
})
register.machine("t:still", { initial = "a", states = { a = {} } })
register.entity("t:rock", { components = { ["engine:position"] = {} }, machine = "t:still" })
register.controls("t:keys", {
    entity = "t:walker",
    keys = { w = { down = "t:w_down", up = "t:w_up" } },
})
register.scene("t:s", { entities = { { name = "rock", type = "t:rock" } } })
)";

// another game: a client of this one must be refused
const std::string other_world =
    world + "register.entity('t:extra', { components = {} })";

content::Content content_of(const std::string &source) {
    return script::load_script(source);
}

struct Rig {
    runtime::Game game;
    server::Server server;

    explicit Rig(server::ServerOptions options = {})
        : game(content_of(world), 16), server(game, options) {
        game.load(0);
    }

    // One round: what the players say, a tick, what the server says.
    void step(std::vector<client::Client *> clients) {
        for (client::Client *client : clients) {
            client->poll();
        }
        server.poll();
        game.tick();
        server.after_tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    bool until(const std::vector<client::Client *> &clients,
               const std::function<bool()> &done, int rounds = 1500) {
        for (int i = 0; i < rounds; ++i) {
            if (done()) {
                return true;
            }
            step(clients);
        }
        return done();
    }
};

} // namespace

TEST_CASE("messages come back the way they went") {
    std::vector<std::uint8_t> bytes;
    net::Hello hello;
    net::encode(net::Hello{1, 0xdeadbeef, 0x0123456789abcdefull}, bytes);
    CHECK(net::kind_of(bytes) == net::Kind::hello);
    REQUIRE(net::decode(bytes, hello));
    CHECK(hello.version == 1);
    CHECK(hello.content == 0xdeadbeef);
    CHECK(hello.ticket == 0x0123456789abcdefull);

    net::Welcome welcome;
    net::encode(net::Welcome{77, 123456789012ull}, bytes);
    REQUIRE(net::decode(bytes, welcome));
    CHECK(welcome.id == 77);
    CHECK(welcome.tick == 123456789012ull);

    net::Refusal refusal{};
    net::encode(net::Refusal::wrong_content, bytes);
    REQUIRE(net::decode(bytes, refusal));
    CHECK(refusal == net::Refusal::wrong_content);

    net::KeyEvent key{};
    net::encode(net::KeyEvent{content::Key::w, true}, bytes);
    REQUIRE(net::decode(bytes, key));
    CHECK(key.key == content::Key::w);
    CHECK(key.down);

    net::Snapshot snapshot;
    snapshot.pieces.reserve(net::max_pieces);
    net::Snapshot sent;
    sent.tick = 99;
    sent.pieces = {{5, 2, 1, {1.5f, -2.0f, 3.25f}}, {6, 0, 0, {0, 0, 0}}};
    net::encode(sent, bytes);
    REQUIRE(net::decode(bytes, snapshot));
    CHECK(snapshot.tick == 99);
    REQUIRE(snapshot.pieces.size() == 2);
    CHECK(snapshot.pieces[0].id == 5);
    CHECK(snapshot.pieces[0].position[2] == 3.25f);
    CHECK(snapshot.pieces[1].state == 0);
}

TEST_CASE("a message that is not one of ours is refused, whatever it holds") {
    std::vector<std::uint8_t> bytes;
    net::Hello hello;
    net::KeyEvent key;
    net::Snapshot snapshot;
    net::Welcome welcome;
    net::Refusal refusal;
    CHECK(net::kind_of({}) == std::nullopt);

    net::encode(net::KeyEvent{content::Key::a, true}, bytes);
    bytes[1] = static_cast<std::uint8_t>(content::key_count); // no such key
    CHECK_FALSE(net::decode(bytes, key));
    net::encode(net::KeyEvent{content::Key::a, true}, bytes);
    bytes[2] = 2; // a bool that is neither
    CHECK_FALSE(net::decode(bytes, key));
    net::encode(net::KeyEvent{content::Key::a, true}, bytes);
    CHECK_FALSE(net::decode(bytes, hello)); // another kind
    bytes.push_back(0);
    CHECK_FALSE(net::decode(bytes, key)); // too long
    bytes.resize(2);
    CHECK_FALSE(net::decode(bytes, key)); // too short

    net::encode(net::Refusal::full, bytes);
    bytes[1] = 0;
    CHECK_FALSE(net::decode(bytes, refusal));
    bytes[1] = 9;
    CHECK_FALSE(net::decode(bytes, refusal));

    // a snapshot of one piece, with a position no camera can use
    net::Snapshot one;
    one.pieces = {{1, 0, 0, {1, 2, 3}}};
    for (const float bad : {std::numeric_limits<float>::quiet_NaN(),
                            std::numeric_limits<float>::infinity(), 1.0e9f}) {
        one.pieces[0].position[1] = bad;
        net::encode(one, bytes);
        snapshot.pieces = {{9, 9, 9, {9, 9, 9}}};
        CHECK_FALSE(net::decode(bytes, snapshot));
        CHECK(snapshot.pieces[0].id == 9); // left as it was
    }
    // a count that does not fit the bytes, or the limit
    one.pieces[0].position[1] = 2;
    net::encode(one, bytes);
    bytes[9] = 2;
    CHECK_FALSE(net::decode(bytes, snapshot));
    bytes[9] = static_cast<std::uint8_t>(net::max_pieces + 1);
    CHECK_FALSE(net::decode(bytes, snapshot));
    (void)welcome;
}

TEST_CASE("random bytes never break a decoder") {
    std::mt19937 random(7);
    std::vector<std::uint8_t> bytes;
    net::Hello hello;
    net::Welcome welcome;
    net::Refusal refusal;
    net::KeyEvent key;
    net::Snapshot snapshot;
    snapshot.pieces.reserve(net::max_pieces);
    net::Delta delta;
    net::Ack ack;
    for (int i = 0; i < 20000; ++i) {
        bytes.resize(random() % 1400);
        for (auto &byte : bytes) {
            byte = static_cast<std::uint8_t>(random());
        }
        // often with a good first byte, so that the rest is read
        if (!bytes.empty() && i % 2 == 0) {
            bytes[0] = static_cast<std::uint8_t>(1 + random() % 5);
        }
        (void)net::kind_of(bytes);
        (void)net::decode(bytes, hello);
        (void)net::decode(bytes, welcome);
        (void)net::decode(bytes, refusal);
        (void)net::decode(bytes, key);
        (void)net::decode(bytes, snapshot);
        (void)net::decode(bytes, delta);
        (void)net::decode(bytes, ack);
        CHECK(snapshot.pieces.size() <= net::max_pieces);
        CHECK(delta.changed.size() <= net::max_pieces);
        CHECK(delta.removed.size() <= net::max_pieces);
    }
}

TEST_CASE("the fingerprint is the same for the same game and not for another") {
    const content::Content a = content_of(world);
    const content::Content b = content_of(world);
    const content::Content c = content_of(other_world);
    CHECK(content::fingerprint(a) == content::fingerprint(b));
    CHECK(content::fingerprint(a) != content::fingerprint(c));
}

TEST_CASE("a server asks the system for the receive buffer it is told to") {
    // sizes that a system gives without being configured for it
    for (const std::size_t asked :
         {std::size_t{64} << 10, std::size_t{128} << 10}) {
        runtime::Game game(content_of(world), 4);
        server::ServerOptions options;
        options.receive_buffer = asked;
        CHECK(server::Server(game, options).receive_buffer() == asked);
    }
    runtime::Game game(content_of(world), 4);
    server::ServerOptions options;
    options.receive_buffer = 0; // what ENet set stays
    CHECK(server::Server(game, options).receive_buffer() > 128u << 10);
    options.receive_buffer = server::max_receive_buffer + 1;
    CHECK_THROWS(server::Server(game, options));
}

TEST_CASE("a server needs controls to have someone join as") {
    runtime::Game game(content_of("register.component('t:c', {})"), 4);
    CHECK_THROWS(server::Server(game, {}));
    runtime::Game with(content_of(world), 4);
    server::ServerOptions none;
    none.max_players = 0;
    CHECK_THROWS(server::Server(with, none));
    none.max_players = 5000;
    CHECK_THROWS(server::Server(with, none));
}

TEST_CASE("a player joins, walks, and is seen walking") {
    Rig rig;
    const content::Content content = content_of(world);
    client::Client client(content, "127.0.0.1", rig.server.port());
    REQUIRE(rig.until({&client}, [&] {
        return client.state() == client::Client::State::joined;
    }));
    CHECK(rig.server.players() == 1);
    // the entity of the player is of the type of the controls
    const auto walker =
        content::find_named(rig.game.content().entities, "t:walker").value();
    REQUIRE(rig.until({&client},
                      [&] { return !client.snapshot().pieces.empty(); }));
    bool found = false;
    for (const net::Piece &piece : client.snapshot().pieces) {
        found = found || (piece.id == client.self() && piece.type == walker);
    }
    CHECK(found);

    CHECK(client.press(content::Key::w, true));
    const auto position =
        content::find_named(rig.game.content().components, "engine:position")
            .value();
    const auto player = rig.game.world().find(client.self());
    REQUIRE(player.has_value());
    REQUIRE(rig.until({&client}, [&] {
        return rig.game.world().value(*player, position, 2) > 0.5f;
    }));
    // what the client sees follows what the server has
    REQUIRE(rig.until({&client}, [&] {
        for (const net::Piece &piece : client.snapshot().pieces) {
            if (piece.id == client.self()) {
                return piece.position[2] > 0.5f;
            }
        }
        return false;
    }));
    CHECK(client.press(content::Key::w, false));
    REQUIRE(rig.until({&client},
                      [&] { return rig.game.state(*player) == "idle"; }));
}

TEST_CASE("a client of another game is refused, and says why") {
    Rig rig;
    const content::Content other = content_of(other_world);
    client::Client client(other, "127.0.0.1", rig.server.port());
    REQUIRE(rig.until({&client}, [&] {
        return client.state() != client::Client::State::connecting;
    }));
    CHECK(client.state() == client::Client::State::refused);
    CHECK(client.refusal() == net::Refusal::wrong_content);
    CHECK(rig.server.players() == 0);
    CHECK_FALSE(client.press(content::Key::w, true));
}

TEST_CASE("a full server refuses the next player") {
    server::ServerOptions options;
    options.max_players = 1;
    Rig rig(options);
    const content::Content content = content_of(world);
    client::Client first(content, "127.0.0.1", rig.server.port());
    REQUIRE(rig.until({&first}, [&] {
        return first.state() == client::Client::State::joined;
    }));
    client::Client second(content, "127.0.0.1", rig.server.port());
    REQUIRE(rig.until({&first, &second}, [&] {
        return second.state() != client::Client::State::connecting;
    }));
    CHECK(second.state() == client::Client::State::refused);
    CHECK(second.refusal() == net::Refusal::full);
    CHECK(rig.server.players() == 1);
    // the one that is in goes on
    CHECK(first.state() == client::Client::State::joined);
}

TEST_CASE("a player that leaves takes its entity with it") {
    Rig rig;
    const content::Content content = content_of(world);
    std::optional<ecs::Entity> entity;
    {
        client::Client client(content, "127.0.0.1", rig.server.port());
        REQUIRE(rig.until({&client}, [&] {
            return client.state() == client::Client::State::joined;
        }));
        entity = rig.game.world().find(client.self());
        REQUIRE(entity.has_value());
        CHECK(rig.game.world().alive(*entity));
    }
    for (int i = 0; i < 200 && rig.server.players() > 0; ++i) {
        rig.step({});
    }
    CHECK(rig.server.players() == 0);
    CHECK_FALSE(rig.game.world().alive(*entity));
}

TEST_CASE("a player is told about what is near, not what is far") {
    server::ServerOptions options;
    options.interest_radius = 20.0f;
    options.snapshot_every = 1;
    Rig rig(options);
    const content::Content content = content_of(world);
    client::Client near_one(content, "127.0.0.1", rig.server.port());
    client::Client far_one(content, "127.0.0.1", rig.server.port());
    REQUIRE(rig.until({&near_one, &far_one}, [&] {
        return near_one.state() == client::Client::State::joined &&
               far_one.state() == client::Client::State::joined;
    }));
    const auto position =
        content::find_named(rig.game.content().components, "engine:position")
            .value();
    const auto far_entity = rig.game.world().find(far_one.self()).value();
    rig.game.world().value(far_entity, position, 0) = 500.0f;
    const auto sees = [&](const client::Client &who, std::uint32_t id) {
        for (const net::Piece &piece : who.snapshot().pieces) {
            if (piece.id == id) {
                return true;
            }
        }
        return false;
    };
    REQUIRE(rig.until({&near_one, &far_one}, [&] {
        return sees(far_one, far_one.self()) &&
               sees(near_one, near_one.self()) &&
               !sees(near_one, far_one.self());
    }));
    CHECK_FALSE(sees(far_one, near_one.self()));
    CHECK(sees(near_one, near_one.self())); // always itself
}

TEST_CASE("a crowd is cut to what fits in a packet, the player kept") {
    server::ServerOptions options;
    options.snapshot_every = 1;
    Rig rig(options);
    const auto rock =
        content::find_named(rig.game.content().entities, "t:rock").value();
    for (int i = 0; i < 200; ++i) {
        rig.game.spawn(rock);
    }
    const content::Content content = content_of(world);
    client::Client client(content, "127.0.0.1", rig.server.port());
    REQUIRE(rig.until({&client}, [&] {
        return client.state() == client::Client::State::joined &&
               client.snapshot().pieces.size() > 0;
    }));
    CHECK(client.snapshot().pieces.size() == net::max_pieces);
    bool itself = false;
    for (const net::Piece &piece : client.snapshot().pieces) {
        itself = itself || piece.id == client.self();
    }
    CHECK(itself);
}

TEST_CASE("junk sent to the server is counted and does nothing else") {
    Rig rig;
    REQUIRE(enet_initialize() == 0);
    ENetHost *host = enet_host_create(nullptr, 1, 2, 0, 0);
    REQUIRE(host != nullptr);
    ENetAddress address;
    REQUIRE(enet_address_set_host_ip(&address, "127.0.0.1") == 0);
    address.port = rig.server.port();
    ENetPeer *peer = enet_host_connect(host, &address, 2, 0);
    REQUIRE(peer != nullptr);
    const auto send = [&](std::vector<std::uint8_t> bytes, enet_uint8 channel) {
        ENetPacket *packet = enet_packet_create(bytes.data(), bytes.size(),
                                                ENET_PACKET_FLAG_RELIABLE);
        REQUIRE(enet_peer_send(peer, channel, packet) == 0);
    };
    bool connected = false;
    for (int i = 0; i < 500 && !connected; ++i) {
        ENetEvent event;
        while (enet_host_service(host, &event, 0) > 0) {
            connected = connected || event.type == ENET_EVENT_TYPE_CONNECT;
            if (event.type == ENET_EVENT_TYPE_RECEIVE) {
                enet_packet_destroy(event.packet);
            }
        }
        rig.step({});
    }
    REQUIRE(connected);
    send({}, 0);                 // empty
    send({0xff, 1, 2, 3}, 0);    // no such kind
    send({4, 0, 1}, 0);          // a key before hello
    send({1, 1, 0, 0, 0, 0}, 1); // a hello on the wrong channel
    std::vector<std::uint8_t> big(1300, 5);
    send(big, 0);
    for (int i = 0; i < 100; ++i) {
        ENetEvent event;
        while (enet_host_service(host, &event, 0) > 0) {
            if (event.type == ENET_EVENT_TYPE_RECEIVE) {
                enet_packet_destroy(event.packet);
            }
        }
        rig.step({});
    }
    CHECK(rig.server.malformed() >= 5);
    CHECK(rig.server.players() == 0);
    enet_peer_disconnect_now(peer, 0);
    enet_host_destroy(host);
    enet_deinitialize();
}

TEST_CASE("each tick tells one share of the players, each every third tick") {
    server::ServerOptions options;
    options.snapshot_every = 3;
    Rig rig(options);
    const content::Content content = content_of(world);
    client::Client a(content, "127.0.0.1", rig.server.port());
    client::Client b(content, "127.0.0.1", rig.server.port());
    client::Client c(content, "127.0.0.1", rig.server.port());
    const std::vector<client::Client *> all = {&a, &b, &c};
    REQUIRE(rig.until(all, [&] {
        return a.state() == client::Client::State::joined &&
               b.state() == client::Client::State::joined &&
               c.state() == client::Client::State::joined;
    }));
    // the ticks at which each player was told something new
    std::vector<std::vector<std::uint64_t>> seen(3);
    std::array<std::uint64_t, 3> last{};
    for (int i = 0; i < 120; ++i) {
        rig.step(all);
        for (std::size_t k = 0; k < 3; ++k) {
            const std::uint64_t tick = all[k]->snapshot().tick;
            if (tick != last[k]) {
                seen[k].push_back(tick);
                last[k] = tick;
            }
        }
    }
    std::set<std::uint64_t> phases;
    for (const auto &ticks : seen) {
        REQUIRE(ticks.size() > 5);
        for (std::size_t i = 1; i < ticks.size(); ++i) {
            CHECK(ticks[i] - ticks[i - 1] == 3); // every third tick
            CHECK(ticks[i] % 3 == ticks[0] % 3); // always on its own tick
        }
        phases.insert(ticks[0] % 3);
    }
    CHECK(phases.size() >= 2); // not all on the same tick
}

TEST_CASE(
    "a player of a world that is mostly still is told little, and right") {
    server::ServerOptions options;
    options.snapshot_every = 1;
    Rig rig(options);
    const auto rock =
        content::find_named(rig.game.content().entities, "t:rock").value();
    for (int i = 0; i < 40; ++i) {
        rig.game.spawn(rock);
    }
    const content::Content content = content_of(world);
    client::Client client(content, "127.0.0.1", rig.server.port());
    REQUIRE(rig.until({&client}, [&] {
        return client.state() == client::Client::State::joined;
    }));
    // let it walk, so that one thing moves among forty-two that do not
    client.press(content::Key::w, true);
    for (int i = 0; i < 300; ++i) {
        rig.step({&client});
    }
    const server::Server::Stats stats = rig.server.stats();
    MESSAGE("whole " << stats.snapshots << ", deltas " << stats.deltas
                     << ", bytes " << stats.bytes);
    CHECK(stats.snapshots >= 1);
    CHECK(stats.deltas > 100);
    // the whole of 42 things is 850 bytes: what was sent is a fraction of that
    const double each = static_cast<double>(stats.bytes) /
                        static_cast<double>(stats.snapshots + stats.deltas);
    CHECK(each < 850.0 / 4.0);

    // and what the player has is what the world has near it
    const auto position =
        content::find_named(rig.game.content().components, "engine:position")
            .value();
    const auto player = rig.game.world().find(client.self()).value();
    const float z = rig.game.world().value(player, position, 2);
    REQUIRE(z > 1.0f);
    std::vector<net::Piece> view;
    REQUIRE(rig.until({&client}, [&] {
        for (const net::Piece &piece : client.snapshot().pieces) {
            if (piece.id == client.self()) {
                // within one tick of the position the world has now
                return std::abs(piece.position[2] -
                                rig.game.world().value(player, position, 2)) <
                       0.5f;
            }
        }
        return false;
    }));
    CHECK(client.snapshot().pieces.size() == 42);
}
