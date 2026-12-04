#include <doctest/doctest.h>

#include "net/client.hpp"
#include "net/protocol.hpp"
#include "net/server.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"

#include <chrono>
#include <functional>
#include <string>
#include <thread>
#include <vector>

using namespace forgeexten;

// The scenery as the clients of a server see it (ADR 0043).

namespace {

// A player that only looks, and an axe the test puts next to trees.
const std::string forest = R"(
register.machine("t:idle", { initial = "a", states = { a = { on = { ["t:w"] = "a" } } } })
register.machine("t:fallen", { initial = "a", states = { a = { on = { ["t:chopped"] = "a" } } } })
register.entity("t:player", { components = { ["engine:position"] = {} }, machine = "t:idle" })
register.entity("t:axe", { components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.5 } } })
register.entity("t:struck", {
    components = { ["engine:position"] = {}, ["engine:body"] = { radius = 0.5, fixed = 1 } },
    machine = "t:fallen",
})
register.scenery("t:tree", { cell = 4, becomes = "t:struck" })
register.contact("t:chop", { a = "t:axe", b = "t:tree", event = "t:chopped" })
register.controls("t:keys", { entity = "t:player", keys = { w = { down = "t:w" } } })
register.scene("t:s", { scenery = {
    { type = "t:tree", x = -64, z = -64, width = 1024, depth = 128, density = 0.5, seed = 3 },
} })
)";

struct World {
    runtime::Game game;
    net::Server server;
    content::Content content;
    ecs::ComponentId position;

    World()
        : game(script::load_script(forest), 32),
          server(game, net::ServerOptions{}),
          content(script::load_script(forest)) {
        game.load(0);
        position =
            content::find_named(content.components, content::position_component)
                .value();
    }

    bool until(const std::vector<net::Client *> &clients,
               const std::function<bool()> &done, int rounds = 1500) {
        for (int i = 0; i < rounds && !done(); ++i) {
            for (net::Client *client : clients) {
                client->poll();
            }
            server.poll();
            game.tick();
            server.after_tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return done();
    }

    // Takes down the first tree at or after x, and says its cell.
    std::uint32_t chop_near(float x) {
        const runtime::Scenery &layer = game.scenery().at(0);
        for (std::uint32_t cell = 0; cell < layer.cells(); ++cell) {
            if (!layer.has(cell) || layer.position(cell)[0] < x) {
                continue;
            }
            const ecs::Entity axe = game.spawn(static_cast<std::uint32_t>(
                content::find_named(content.entities, "t:axe").value()));
            game.world().value(axe, position, 0) = layer.position(cell)[0];
            game.world().value(axe, position, 2) = layer.position(cell)[1];
            game.tick();
            REQUIRE_FALSE(layer.has(cell));
            REQUIRE(game.world().destroy(axe));
            return cell;
        }
        FAIL("no tree past " << x);
        return 0;
    }
};

bool sees(const net::Client &client, std::uint32_t cell) {
    return !client.scenery().empty() && client.scenery()[0].has(cell);
}

} // namespace

TEST_CASE("layers and chunks come back the way they went, and only whole") {
    std::vector<std::uint8_t> bytes;
    net::Layer layer;
    net::encode(net::Layer{3, 7}, bytes);
    CHECK(net::kind_of(bytes) == net::Kind::layer);
    REQUIRE(net::decode(bytes, layer));
    CHECK(layer.scene == 3);
    CHECK(layer.index == 7);
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        CHECK_FALSE(net::decode({bytes.data(), size}, layer));
    }

    net::Chunk sent{1, 2, 0xabcdef, {}};
    sent.bits[0] = 5;
    sent.bits[15] = 0x8000000000000001ull;
    net::encode(sent, bytes);
    CHECK(net::kind_of(bytes) == net::Kind::chunk);
    net::Chunk got;
    REQUIRE(net::decode(bytes, got));
    CHECK(got.scene == 1);
    CHECK(got.index == 2);
    CHECK(got.chunk == 0xabcdef);
    CHECK(got.bits == sent.bits);
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        CHECK_FALSE(net::decode({bytes.data(), size}, got));
    }
}

TEST_CASE("a chunk is read and written whole, even at the edge of a layer") {
    const content::Content content = script::load_script(forest);
    content::SceneryLayer odd = content.scenes[0].scenery[0];
    odd.width = 140; // 35 cells: a chunk and a bit
    odd.depth = 12;
    runtime::Scenery small(content.scenery[0], odd, 0, 0);
    runtime::Scenery copy(content.scenery[0], odd, 0, 0);
    CHECK(small.chunks() == 2);
    CHECK(small.version(1) == 0);
    for (std::uint32_t cell = 0; cell < small.cells(); ++cell) {
        small.set(cell, !small.generated(cell));
    }
    CHECK(small.version(1) == 9); // 3 columns of 3 rows
    for (std::uint32_t chunk = 0; chunk < small.chunks(); ++chunk) {
        content::ChunkBits bits;
        small.read_chunk(chunk, bits);
        copy.write_chunk(chunk, bits);
    }
    for (std::uint32_t cell = 0; cell < small.cells(); ++cell) {
        CHECK(copy.has(cell) == small.has(cell));
    }
}

TEST_CASE("a client makes the layers of its content and hears of what changed "
          "near it") {
    World world;
    net::Client early(world.content, "127.0.0.1", world.server.port());
    REQUIRE(world.until({&early}, [&] { return !early.scenery().empty(); }));
    const std::uint32_t near = world.chop_near(0.0f);
    const std::uint32_t far = world.chop_near(500.0f);
    // the layer is as the content makes it, but for the cell that fell nearby
    REQUIRE(world.until({&early}, [&] { return !sees(early, near); }));
    world.until({&early}, [] { return false; }, 100);
    CHECK(sees(early, far)); // too far to be told
    // the changed chunk once, however many turns have passed
    CHECK(world.server.stats().chunks == 1);
    const runtime::Scenery &layer = world.game.scenery()[0];
    for (std::uint32_t cell = 0; cell < layer.cells(); ++cell) {
        if (cell != far) {
            REQUIRE(early.scenery()[0].has(cell) == layer.has(cell));
        }
    }

    // one that joins later hears of it too
    net::Client late(world.content, "127.0.0.1", world.server.port());
    REQUIRE(world.until({&early, &late}, [&] {
        return !late.scenery().empty() && !sees(late, near);
    }));

    // going there, the player is told
    const auto player = world.game.world().find(early.self());
    REQUIRE(player.has_value());
    world.game.world().value(*player, world.position, 0) =
        layer.position(far)[0];
    REQUIRE(world.until({&early, &late}, [&] { return !sees(early, far); }));
    CHECK(sees(late, far));
}
