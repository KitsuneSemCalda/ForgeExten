#include <doctest/doctest.h>

#include "client/client.hpp"
#include "content/fingerprint.hpp"
#include "net/protocol.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"
#include "server/link.hpp"
#include "server/server.hpp"

#include <enet/enet.h>

#include <chrono>
#include <functional>
#include <random>
#include <thread>
#include <vector>

using namespace forgeexten;

// A world of two floors, one process each, and a player that climbs (ADR 0037).

namespace {

const std::string floors = R"(
register.component("t:walk", { speed = 4, forward = 1 })
register.machine("t:walker", {
    with = { pos = "engine:position", walk = "t:walk" },
    initial = "idle",
    states = {
        idle = { on = { ["t:w_down"] = "forward", ["t:e_down"] = "climbing" } },
        forward = {
            run = behavior.step { value = "pos.z", by = "walk.forward", speed = "walk.speed" },
            on = { ["t:w_up"] = "idle", ["t:e_down"] = "climbing" },
        },
        climbing = { emit = "t:go_up", on = { ["t:arrived"] = "idle" } },
    },
})
register.entity("t:walker", { components = { ["engine:position"] = {}, ["t:walk"] = {} }, machine = "t:walker" })
register.machine("t:still", { initial = "a", states = { a = {} } })
register.entity("t:rock", { components = { ["engine:position"] = {} }, machine = "t:still" })
register.controls("t:keys", { entity = "t:walker", keys = {
    w = { down = "t:w_down", up = "t:w_up" }, e = { down = "t:e_down" } } })
register.scene("t:ground", { entities = { { name = "ground_rock", type = "t:rock" } } })
register.scene("t:upper", { entities = {
    { name = "upper_rock", type = "t:rock" }, { name = "upper_rock2", type = "t:rock" } } })
register.zone("t:ground", { scene = "t:ground", neighbors = { "t:upper" },
    exits = { ["t:go_up"] = "t:upper" } })
register.zone("t:upper", { scene = "t:upper", neighbors = { "t:ground" }, arrive = "t:arrived" })
)";

content::Content content_of(const std::string &source = floors) {
    return script::load_script(source);
}

constexpr std::uint64_t key = 0x1234abcd5678ef01ull;

// Both processes of the world, in this one.
struct World {
    runtime::Game ground, upper;
    server::Server a, b;

    explicit World(bool link_them = true, std::uint64_t key_of_b = key)
        : ground(content_of(), 16), upper(content_of(), 16),
          a((ground.load(0), ground), options(0, key)),
          b((upper.load(1), upper), options(1, key_of_b)) {
        if (link_them) {
            a.add_peer({1, "127.0.0.1", b.link_port(), "127.0.0.1", b.port()});
            b.add_peer({0, "127.0.0.1", a.link_port(), "127.0.0.1", a.port()});
        }
    }

    static server::ServerOptions options(std::uint32_t zone, std::uint64_t k) {
        server::ServerOptions options;
        options.snapshot_every = 1;
        options.zone = server::ZoneOptions{};
        options.zone->zone = zone;
        options.zone->key = k;
        return options;
    }

    void step(const std::vector<client::Client *> &clients = {}) {
        for (client::Client *client : clients) {
            client->poll();
        }
        a.poll();
        b.poll();
        ground.tick();
        upper.tick();
        a.after_tick();
        b.after_tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    bool until(const std::vector<client::Client *> &clients,
               const std::function<bool()> &done, int rounds = 3000) {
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

TEST_CASE("a message that tells a player where to go, or hands an entity over, "
          "comes back the way it went") {
    std::vector<std::uint8_t> bytes;
    net::Redirect redirect;
    net::encode(net::Redirect{99, 7778, "floor-two.example.net"}, bytes);
    CHECK(net::kind_of(bytes) == net::Kind::redirect);
    REQUIRE(net::decode(bytes, redirect));
    CHECK(redirect.ticket == 99);
    CHECK(redirect.port == 7778);
    CHECK(redirect.host == "floor-two.example.net");

    net::LinkHello hello;
    net::encode(net::LinkHello{2, 0xabcdef01, key, 3}, bytes);
    REQUIRE(net::decode(bytes, hello));
    CHECK(hello.version == 2);
    CHECK(hello.key == key);
    CHECK(hello.zone == 3);

    net::Handoff handoff;
    net::encode(net::Handoff{5, 1, {1, 2, 3, 4}}, bytes);
    REQUIRE(net::decode(bytes, handoff));
    CHECK(handoff.ticket == 5);
    CHECK(handoff.zone == 1);
    CHECK(handoff.state == std::vector<std::uint8_t>{1, 2, 3, 4});

    net::HandoffAnswer answer;
    net::encode(net::HandoffAnswer{5, true}, bytes);
    CHECK(net::kind_of(bytes) == net::Kind::handoff_ok);
    REQUIRE(net::decode(bytes, answer));
    CHECK(answer.accepted);
    net::encode(net::HandoffAnswer{5, false}, bytes);
    CHECK(net::kind_of(bytes) == net::Kind::handoff_no);
    REQUIRE(net::decode(bytes, answer));
    CHECK_FALSE(answer.accepted);
}

TEST_CASE("a redirect, a handoff or a link hello that is not one is refused") {
    std::vector<std::uint8_t> bytes;
    net::Redirect redirect;
    redirect.host = "keep";
    for (const std::string &host :
         {std::string(""), std::string("a b"), std::string("a;b"),
          std::string("a/b"), std::string("x\n"), std::string(65, 'a'),
          std::string("caf\xc3\xa9")}) {
        CAPTURE(host);
        net::encode(net::Redirect{1, 5, host}, bytes);
        // an empty or a too long host cannot be encoded as asked: what comes
        // out must still not decode into a host that is not good
        if (net::decode(bytes, redirect)) {
            CHECK(redirect.host.size() <= net::max_host);
            CHECK(redirect.host.find(' ') == std::string::npos);
        }
    }
    net::encode(net::Redirect{0, 5, "host"}, bytes); // no ticket
    CHECK_FALSE(net::decode(bytes, redirect));
    net::encode(net::Redirect{1, 0, "host"}, bytes); // no port
    CHECK_FALSE(net::decode(bytes, redirect));
    net::encode(net::Redirect{1, 5, "host"}, bytes);
    bytes.push_back('x');
    CHECK_FALSE(net::decode(bytes, redirect));
    bytes.resize(8);
    CHECK_FALSE(net::decode(bytes, redirect));

    net::Handoff handoff;
    handoff.ticket = 77;
    net::encode(net::Handoff{0, 1, {1}}, bytes); // no ticket
    CHECK_FALSE(net::decode(bytes, handoff));
    net::encode(net::Handoff{3, 1, {}}, bytes); // nothing to hand over
    CHECK_FALSE(net::decode(bytes, handoff));
    net::encode(net::Handoff{3, 1, {1, 2}}, bytes);
    bytes.push_back(0);
    CHECK_FALSE(net::decode(bytes, handoff));
    net::encode(
        net::Handoff{3, 1, std::vector<std::uint8_t>(net::max_state + 1, 1)},
        bytes);
    // cut to the limit when encoded, so it decodes at the limit and no more
    REQUIRE(net::decode(bytes, handoff));
    CHECK(handoff.state.size() == net::max_state);
    CHECK(handoff.ticket == 3);

    net::HandoffAnswer answer;
    net::encode(net::HandoffAnswer{0, true}, bytes);
    CHECK_FALSE(net::decode(bytes, answer));
    bytes = {static_cast<std::uint8_t>(net::Kind::handoff_ok), 1};
    CHECK_FALSE(net::decode(bytes, answer));

    net::LinkHello hello;
    net::encode(net::LinkHello{1, 1, 1, 1}, bytes);
    bytes.pop_back();
    CHECK_FALSE(net::decode(bytes, hello));
}

TEST_CASE("random bytes never break the decoders of zones") {
    std::mt19937 random(9);
    std::vector<std::uint8_t> bytes;
    net::Redirect redirect;
    net::LinkHello hello;
    net::Handoff handoff;
    net::HandoffAnswer answer;
    for (int i = 0; i < 20000; ++i) {
        bytes.resize(random() % 300);
        for (auto &byte : bytes) {
            byte = static_cast<std::uint8_t>(random());
        }
        if (!bytes.empty() && i % 2 == 0) {
            bytes[0] = static_cast<std::uint8_t>(8 + random() % 5);
        }
        (void)net::decode(bytes, redirect);
        (void)net::decode(bytes, hello);
        (void)net::decode(bytes, handoff);
        (void)net::decode(bytes, answer);
        CHECK(redirect.host.size() <= net::max_host);
        CHECK(handoff.state.size() <= net::max_state);
    }
}

TEST_CASE("a player climbs to another process with what it was") {
    World world;
    const content::Content content = content_of();
    client::Client client(content, "127.0.0.1", world.a.port());
    REQUIRE(world.until({&client}, [&] {
        return client.state() == client::Client::State::joined &&
               world.a.linked(1) && world.b.linked(0);
    }));
    const auto position = content::find_named(world.ground.content().components,
                                              "engine:position")
                              .value();
    const auto before = world.ground.world().find(client.self()).value();

    // walks a little, then climbs
    client.press(content::Key::w, true);
    REQUIRE(world.until({&client}, [&] {
        return world.ground.world().value(before, position, 2) > 1.0f;
    }));
    client.press(content::Key::w, false);
    for (int i = 0; i < 20; ++i) {
        world.step({&client});
    }
    const float z = world.ground.world().value(before, position, 2);
    client.press(content::Key::e, true);

    REQUIRE(world.until({&client}, [&] {
        return client.hops() == 1 &&
               client.state() == client::Client::State::joined &&
               world.b.players() == 1;
    }));
    CHECK(world.a.players() == 0);
    CHECK(world.a.stats().handed_out == 1);
    CHECK(world.b.stats().handed_in == 1);
    // it is no more where it was
    CHECK_FALSE(world.ground.world().alive(before));

    // in the new process it has the position it had, and the content has said
    // that it arrived
    const auto arrived = world.upper.world().find(client.self());
    REQUIRE(arrived.has_value());
    CHECK(world.upper.world().value(*arrived, position, 2) ==
          doctest::Approx(z));
    REQUIRE(world.until({&client},
                        [&] { return world.upper.state(*arrived) == "idle"; }));

    // and what it is told now is of the new floor: two rocks and itself
    REQUIRE(world.until({&client},
                        [&] { return client.snapshot().pieces.size() == 3; }));
    // it can walk there
    client.press(content::Key::w, true);
    REQUIRE(world.until({&client}, [&] {
        return world.upper.world().value(*arrived, position, 2) > z + 1.0f;
    }));
}

TEST_CASE("a player of a floor that is not linked stays where it is") {
    World world(false); // the processes do not know each other
    const content::Content content = content_of();
    client::Client client(content, "127.0.0.1", world.a.port());
    REQUIRE(world.until({&client}, [&] {
        return client.state() == client::Client::State::joined;
    }));
    const auto entity = world.ground.world().find(client.self()).value();
    client.press(content::Key::e, true);
    for (int i = 0; i < 100; ++i) {
        world.step({&client});
    }
    CHECK(world.ground.world().alive(entity));
    CHECK(world.a.players() == 1);
    CHECK(world.a.stats().handed_out == 0);
    CHECK(client.hops() == 0);
}

TEST_CASE("only the first floor takes new players") {
    World world;
    const content::Content content = content_of();
    client::Client client(content, "127.0.0.1", world.b.port());
    REQUIRE(world.until({&client}, [&] {
        return client.state() != client::Client::State::connecting;
    }));
    CHECK(client.state() == client::Client::State::refused);
    CHECK(client.refusal() == net::Refusal::no_entry);
    CHECK(world.b.players() == 0);
}

TEST_CASE("a ticket that nobody was given gets nobody in") {
    World world;
    REQUIRE(enet_initialize() == 0);
    ENetHost *host = enet_host_create(nullptr, 1, 2, 0, 0);
    REQUIRE(host != nullptr);
    ENetAddress address;
    REQUIRE(enet_address_set_host_ip(&address, "127.0.0.1") == 0);
    address.port = world.b.port();
    ENetPeer *peer = enet_host_connect(host, &address, 2, 0);
    REQUIRE(peer != nullptr);
    const std::uint32_t fingerprint =
        content::fingerprint(world.upper.content());
    std::optional<net::Refusal> refusal;
    bool sent = false;
    for (int i = 0; i < 1500 && !refusal; ++i) {
        ENetEvent event;
        while (enet_host_service(host, &event, 0) > 0) {
            if (event.type == ENET_EVENT_TYPE_CONNECT && !sent) {
                std::vector<std::uint8_t> bytes;
                net::encode(net::Hello{net::protocol_version, fingerprint,
                                       0x1111222233334444ull},
                            bytes);
                ENetPacket *packet = enet_packet_create(
                    bytes.data(), bytes.size(), ENET_PACKET_FLAG_RELIABLE);
                enet_peer_send(peer, 0, packet);
                sent = true;
            }
            if (event.type == ENET_EVENT_TYPE_RECEIVE) {
                net::Refusal why{};
                if (net::decode({event.packet->data, event.packet->dataLength},
                                why)) {
                    refusal = why;
                }
                enet_packet_destroy(event.packet);
            }
        }
        world.step();
    }
    CHECK(refusal == net::Refusal::bad_ticket);
    CHECK(world.b.players() == 0);
    enet_peer_disconnect_now(peer, 0);
    enet_host_destroy(host);
    enet_deinitialize();
}

TEST_CASE("processes with another key, or another game, do not link") {
    {
        World world(true, key + 1); // b has another key
        for (int i = 0; i < 400; ++i) {
            world.step();
        }
        CHECK_FALSE(world.a.linked(1));
        CHECK_FALSE(world.b.linked(0));
    }
    {
        // the same key and another game
        runtime::Game game_a(content_of(), 8);
        runtime::Game game_b(
            content_of(floors +
                       "register.entity('t:extra', { components = {} })"),
            8);
        game_a.load(0);
        game_b.load(1);
        server::Server a(game_a, World::options(0, key));
        server::Server b(game_b, World::options(1, key));
        a.add_peer({1, "127.0.0.1", b.link_port(), "127.0.0.1", b.port()});
        for (int i = 0; i < 400; ++i) {
            a.poll();
            b.poll();
            game_a.tick();
            game_b.tick();
            a.after_tick();
            b.after_tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK_FALSE(a.linked(1));
        CHECK_FALSE(b.linked(0));
    }
}

TEST_CASE("a process that is not linked cannot be handed an entity") {
    // a message before the hello, sent to the port of the link
    World world;
    REQUIRE(enet_initialize() == 0);
    ENetHost *host = enet_host_create(nullptr, 1, 1, 0, 0);
    REQUIRE(host != nullptr);
    ENetAddress address;
    REQUIRE(enet_address_set_host_ip(&address, "127.0.0.1") == 0);
    address.port = world.b.link_port();
    ENetPeer *peer = enet_host_connect(host, &address, 1, 0);
    REQUIRE(peer != nullptr);
    bool sent = false;
    for (int i = 0; i < 600; ++i) {
        ENetEvent event;
        while (enet_host_service(host, &event, 0) > 0) {
            if (event.type == ENET_EVENT_TYPE_CONNECT && !sent) {
                std::vector<std::uint8_t> bytes;
                net::encode(net::Handoff{42, 1, {'E', 1, 0, 0, 0, 0}}, bytes);
                ENetPacket *packet = enet_packet_create(
                    bytes.data(), bytes.size(), ENET_PACKET_FLAG_RELIABLE);
                enet_peer_send(peer, 0, packet);
                sent = true;
            }
            if (event.type == ENET_EVENT_TYPE_RECEIVE) {
                enet_packet_destroy(event.packet);
            }
        }
        world.step();
    }
    CHECK(sent);
    // nobody is expected: a client with ticket 42 is refused
    const content::Content content = content_of();
    client::Client intruder(content, "127.0.0.1", world.b.port());
    world.until({&intruder}, [&] {
        return intruder.state() != client::Client::State::connecting;
    });
    CHECK(intruder.state() == client::Client::State::refused);
    enet_peer_disconnect_now(peer, 0);
    enet_host_destroy(host);
    enet_deinitialize();
}
