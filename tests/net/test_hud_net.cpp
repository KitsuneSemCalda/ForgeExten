#include <doctest/doctest.h>

#include "client/client.hpp"
#include "net/protocol.hpp"
#include "runtime/game.hpp"
#include "runtime/sentence.hpp"
#include "script/script.hpp"
#include "server/server.hpp"

#include <chrono>
#include <functional>
#include <limits>
#include <string>
#include <thread>
#include <vector>

using namespace forgeexten;

// The hud as the players of a server see it.

namespace {

std::string world_with(const std::string &hud) {
    return R"(
register.component("t:v", { hp = 7.5, ready = true, part = 0.25, name = "Ana" })
register.component("t:store", { gold = 30 })
register.machine("t:idle", { initial = "a", states = { a = { on = { ["t:w"] = "a" } } } })
register.entity("t:player", { components = { ["t:v"] = {}, ["engine:position"] = {} }, machine = "t:idle" })
-- a machine of its own: a hud asks its fields of every type with the machine
register.machine("t:still", { initial = "a", states = { a = {} } })
register.entity("t:village", { components = { ["t:store"] = {} }, machine = "t:still" })
register.controls("t:keys", { entity = "t:player", keys = { w = { down = "t:w" } } })
register.scene("t:s", { entities = { { name = "v", type = "t:village" } } })
)" + hud;
}

const std::string own = R"(register.hud("t:hud", { entity = "t:player",
    lines = { "{name}: {hp} hp, {part%}%", "ready {ready}" } }))";

struct World {
    runtime::Game game;
    server::Server server;
    content::Content content;

    explicit World(const std::string &text)
        : game(script::load_script(text), 16),
          server(game, server::ServerOptions{}),
          content(script::load_script(text)) {
        game.load(0);
    }

    bool until(const std::vector<client::Client *> &clients,
               const std::function<bool()> &done, int rounds = 1500) {
        for (int i = 0; i < rounds && !done(); ++i) {
            for (client::Client *client : clients) {
                client->poll();
            }
            server.poll();
            game.tick();
            server.after_tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return done();
    }

    float &value(std::uint32_t id, const char *component, std::size_t field) {
        const auto at =
            content::find_named(game.content().components, component);
        return game.world().value(game.world().find(id).value(), at.value(),
                                  field);
    }

    std::size_t field(const char *component, std::string_view name) const {
        const auto at =
            content::find_named(content.components, component).value();
        const auto &fields = content.components[at].fields;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            if (fields[i].name == name) {
                return i;
            }
        }
        FAIL("no field " << name);
        return 0;
    }
};

// The lines of the hud as the client would write them.
std::vector<std::string> lines(const client::Client &client,
                               const content::Content &content) {
    std::vector<std::string> out;
    const auto values = client.hud();
    if (!values) {
        return out;
    }
    const auto type = static_cast<std::uint32_t>(content.hud->entity);
    std::size_t at = 0;
    for (const content::Sentence &line : content.hud->lines) {
        fmt::memory_buffer text;
        runtime::write_sentence(
            content, line, type,
            [&](std::size_t i, content::FieldRef) { return (*values)[at + i]; },
            text);
        at += line.refs[type].size();
        out.emplace_back(text.data(), text.size());
    }
    return out;
}

} // namespace

TEST_CASE("the values of a hud come back the way they went, and only whole") {
    net::HudValues sent;
    sent.count = 2;
    sent.values = {-1.5f, std::numeric_limits<float>::infinity()};
    std::vector<std::uint8_t> bytes;
    net::encode(sent, bytes);
    CHECK(bytes.size() == 10);
    CHECK(net::kind_of(bytes) == net::Kind::hud);
    net::HudValues got;
    REQUIRE(net::decode(bytes, got));
    CHECK(got.count == 2);
    CHECK(got.values == sent.values);
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        CHECK_FALSE(net::decode({bytes.data(), size}, got));
    }
    bytes[1] = 65;
    bytes.resize(2 + 65 * 4);
    CHECK_FALSE(net::decode(bytes, got));
    net::encode(net::HudValues{}, bytes);
    CHECK(bytes.size() == 2);
    REQUIRE(net::decode(bytes, got));
    CHECK(got.count == 0);
}

TEST_CASE("each player sees its own values, told when what is shown changes") {
    World world(world_with(own));
    client::Client first(world.content, "127.0.0.1", world.server.port());
    client::Client second(world.content, "127.0.0.1", world.server.port());
    const std::vector<client::Client *> both{&first, &second};
    REQUIRE(world.until(both, [&] {
        return first.hud().has_value() && second.hud().has_value();
    }));
    CHECK(lines(first, world.content) ==
          std::vector<std::string>{"Ana: 7 hp, 25%", "ready true"});
    CHECK(world.server.stats().huds == 2);

    // what cannot be seen is not told
    const std::size_t hp = world.field("t:v", "hp");
    world.value(first.self(), "t:v", hp) = 7.9f;
    world.until(both, [] { return false; }, 100);
    CHECK(world.server.stats().huds == 2);

    world.value(first.self(), "t:v", hp) = 3.0f;
    REQUIRE(world.until(both, [&] {
        return lines(first, world.content).at(0) == "Ana: 3 hp, 25%";
    }));
    world.until(both, [] { return false; }, 100);
    CHECK(world.server.stats().huds == 3);
    CHECK(lines(second, world.content).at(0) == "Ana: 7 hp, 25%");

    // without its entity there is nothing to show
    REQUIRE(world.game.world().destroy(
        world.game.world().find(first.self()).value()));
    REQUIRE(world.until(both, [&] { return !first.hud().has_value(); }));
    CHECK(second.hud().has_value());
}

TEST_CASE("a hud about another type is the same for every player") {
    World world(world_with(R"(register.hud("t:hud", { entity = "t:village",
        lines = { "gold {gold}" } }))"));
    client::Client client(world.content, "127.0.0.1", world.server.port());
    REQUIRE(world.until({&client}, [&] { return client.hud().has_value(); }));
    CHECK(lines(client, world.content) == std::vector<std::string>{"gold 30"});
}

TEST_CASE("a hud of fixed text is shown while joined, and none without one") {
    World still(world_with(R"(register.hud("t:hud", { entity = "t:player",
        lines = { "welcome" } }))"));
    client::Client one(still.content, "127.0.0.1", still.server.port());
    CHECK_FALSE(one.hud().has_value()); // not yet joined
    REQUIRE(still.until({&one}, [&] { return one.hud().has_value(); }));
    CHECK(lines(one, still.content) == std::vector<std::string>{"welcome"});

    World none(world_with(""));
    client::Client other(none.content, "127.0.0.1", none.server.port());
    REQUIRE(none.until({&other}, [&] {
        return other.state() == client::Client::State::joined;
    }));
    none.until({&other}, [] { return false; }, 100);
    CHECK_FALSE(other.hud().has_value());
    CHECK(none.server.stats().huds == 0);
}
