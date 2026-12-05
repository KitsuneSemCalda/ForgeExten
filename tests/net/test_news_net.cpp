#include <doctest/doctest.h>

#include "client/client.hpp"
#include "net/protocol.hpp"
#include "runtime/game.hpp"
#include "runtime/sentence.hpp"
#include "script/script.hpp"
#include "server/server.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <string>
#include <thread>
#include <vector>

using namespace forgeexten;

// The messages as the players of a server hear them.

namespace {

const std::string town = R"(
register.component("t:v", { name = "", age = 40 })
register.machine("t:idle", { initial = "a", states = { a = { on = { ["t:w"] = "a" } } } })
register.machine("t:crier", { initial = "a", states = {
    a = { on = { ["t:cry"] = "b", ["t:hush"] = "h", ["t:die"] = "d" } },
    b = { emit = "t:cried", on = { ["t:back"] = "a" } },
    h = { emit = "t:hushed", on = { ["t:back"] = "a" } },
    d = { emit = "t:died", destroy = true },
} })
register.entity("t:player", { components = { ["engine:position"] = {} }, machine = "t:idle" })
register.entity("t:crier", { components = { ["t:v"] = { name = "Ana" }, ["engine:position"] = {} }, machine = "t:crier" })
register.entity("t:bell", { components = { ["t:v"] = { name = "Bell" } }, machine = "t:crier" })
register.message("t:cried", "{name} cries at {age}.")
register.message("t:hushed", "")
register.message("t:died", "{name} dies.")
register.controls("t:keys", { entity = "t:player", keys = { w = { down = "t:w" } } })
register.scene("t:s", { entities = {} })
)";

struct World {
    runtime::Game game;
    server::Server server;
    content::Content content;
    std::vector<std::string> heard;

    World()
        : game(script::load_script(town), 64),
          server(game, server::ServerOptions{}),
          content(script::load_script(town)) {
        game.load(0);
    }

    void step(client::Client &client) {
        client.poll();
        for (const net::News &news : client.news()) {
            fmt::memory_buffer line;
            runtime::write_sentence(
                content, content.messages[news.message], news.type,
                [&](std::size_t i, content::FieldRef) {
                    return news.values[i];
                },
                line);
            heard.emplace_back(line.data(), line.size());
        }
        server.poll();
        game.tick();
        server.after_tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    void run(client::Client &client, int rounds = 100) {
        for (int i = 0; i < rounds; ++i) {
            step(client);
        }
    }

    ecs::Entity make(const char *type, float x = 0.0f) {
        const auto at = static_cast<std::uint32_t>(
            content::find_named(content.entities, type).value());
        const ecs::Entity entity = game.spawn(at);
        const auto position =
            content::find_named(content.components, content::position_component)
                .value();
        if (game.world().has(entity, position)) {
            game.world().value(entity, position, 0) = x;
        }
        return entity;
    }

    void send(const char *event, ecs::Entity to) {
        const auto found = std::ranges::find(content.events, event);
        REQUIRE(found != content.events.end());
        game.send(static_cast<content::EventId>(found - content.events.begin()),
                  to);
    }
};

bool join(World &world, client::Client &client) {
    for (int i = 0; i < 1500 && client.state() != client::Client::State::joined;
         ++i) {
        world.step(client);
    }
    return client.state() == client::Client::State::joined;
}

} // namespace

TEST_CASE("news comes back the way it went, and only whole") {
    net::News sent{3, 4, 0x1122334455ull, 2, {1.5f, -2.0f}};
    std::vector<std::uint8_t> bytes;
    net::encode(sent, bytes);
    CHECK(bytes.size() == 22);
    CHECK(net::kind_of(bytes) == net::Kind::news);
    net::News got;
    REQUIRE(net::decode(bytes, got));
    CHECK(got.message == 3);
    CHECK(got.type == 4);
    CHECK(got.tick == 0x1122334455ull);
    CHECK(got.count == 2);
    CHECK(got.values == sent.values);
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        CHECK_FALSE(net::decode({bytes.data(), size}, got));
    }
    bytes[13] = 9;
    bytes.resize(14 + 9 * 4);
    CHECK_FALSE(net::decode(bytes, got));
}

TEST_CASE("a player hears what happens near it and what happens nowhere") {
    World world;
    client::Client client(world.content, "127.0.0.1", world.server.port());
    REQUIRE(join(world, client));
    const ecs::Entity near = world.make("t:crier", 10.0f);
    const ecs::Entity far = world.make("t:crier", 500.0f);
    const ecs::Entity bell = world.make("t:bell");
    world.run(client);
    CHECK(world.heard.empty());

    world.send("t:cry", near);
    world.send("t:cry", far);
    world.send("t:cry", bell); // it has no place
    world.run(client);
    std::ranges::sort(world.heard);
    CHECK(world.heard ==
          std::vector<std::string>{"Ana cries at 40.", "Bell cries at 40."});
    CHECK(world.server.stats().news == 2);

    // an empty message says nothing, and a death is heard where it was
    world.heard.clear();
    world.send("t:back", near);
    world.send("t:back", far);
    world.run(client, 5);
    world.send("t:hush", near);
    world.send("t:die", far);
    world.run(client);
    CHECK(world.heard.empty());
    world.send("t:back", near);
    world.run(client, 5);
    world.send("t:die", near);
    world.run(client);
    CHECK(world.heard == std::vector<std::string>{"Ana dies."});
}

TEST_CASE("a turn tells a few, and what is older than the player is not told") {
    World world;
    std::vector<ecs::Entity> bells;
    for (int i = 0; i < 40; ++i) {
        bells.push_back(world.make("t:bell"));
    }
    const ecs::Entity old = world.make("t:bell");
    world.send("t:cry", old);
    world.game.tick();
    world.server.after_tick();

    client::Client client(world.content, "127.0.0.1", world.server.port());
    REQUIRE(join(world, client));
    world.run(client);
    CHECK(world.heard.empty());
    for (const ecs::Entity bell : bells) {
        world.send("t:cry", bell);
    }
    world.run(client);
    CHECK(world.heard.size() == 8); // the rest of that turn is passed over
}
