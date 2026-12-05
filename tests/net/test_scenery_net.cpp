#include <doctest/doctest.h>

#include "client/client.hpp"
#include "net/protocol.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"
#include "server/server.hpp"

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
    server::Server server;
    content::Content content;
    ecs::ComponentId position;

    World()
        : game(script::load_script(forest), 32),
          server(game, server::ServerOptions{}),
          content(script::load_script(forest)) {
        game.load(0);
        position =
            content::find_named(content.components, content::position_component)
                .value();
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

bool sees(const client::Client &client, std::uint32_t cell) {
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

TEST_CASE("changed cells come back the way they went, and only whole") {
    net::Cells sent{1, 2, 7, 3, {}};
    sent.changes = {5, 1023, content::change_has_piece | 40};
    std::vector<std::uint8_t> bytes;
    net::encode(sent, bytes);
    CHECK(bytes.size() == 16);
    CHECK(net::kind_of(bytes) == net::Kind::cells);
    net::Cells got;
    REQUIRE(net::decode(bytes, got));
    CHECK(got.scene == 1);
    CHECK(got.index == 2);
    CHECK(got.chunk == 7);
    CHECK(got.count == 3);
    CHECK(got.changes == sent.changes);
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        CHECK_FALSE(net::decode({bytes.data(), size}, got));
    }
    // no cell past a chunk, no count of 0 or past the most
    std::vector<std::uint8_t> bad = bytes;
    bad[11] = 0x04; // the first change becomes cell 1029
    CHECK_FALSE(net::decode(bad, got));
    bad.assign(bytes.begin(), bytes.begin() + 10);
    bad[9] = 0;
    CHECK_FALSE(net::decode(bad, got));
    bad.resize(10 + 2 * 9, 0);
    bad[9] = 9;
    CHECK_FALSE(net::decode(bad, got));
    CHECK(got.count == 3); // a refusal leaves it as it was
}

TEST_CASE("the last changes of a chunk are kept, and no more") {
    const content::Content content = script::load_script(forest);
    content::SceneryLayer odd = content.scenes[0].scenery[0];
    odd.width = 276; // 69 cells: rows that cross words, and a narrow chunk
    odd.depth = 160;
    runtime::Scenery layer(content.scenery[0], odd, 0, 0);
    runtime::Scenery copy(content.scenery[0], odd, 0, 0);
    CHECK(layer.chunks() == 6);
    // read whole, a chunk says what each of its cells says
    for (std::uint32_t chunk = 0; chunk < layer.chunks(); ++chunk) {
        content::ChunkBits bits;
        layer.read_chunk(chunk, bits);
        const std::uint32_t column = chunk % 3 * 32, row = chunk / 3 * 32;
        for (std::uint32_t at = 0; at < 1024; ++at) {
            const std::uint32_t c = column + at % 32, r = row + at / 32;
            const bool piece = c < 69 && r < 40 && layer.has(r * 69 + c);
            REQUIRE(((bits[at / 64] >> (at % 64)) & 1u) == (piece ? 1u : 0u));
        }
    }
    content::ChunkChanges changes{};
    CHECK(layer.changes_since(1, 0, changes) == 0); // nothing yet
    std::uint32_t told = 0;
    // chunk 1 starts at column 32; change its cells again and again
    for (std::uint32_t round = 0; round < 30; ++round) {
        const std::uint32_t many = round % content::chunk_changes + 1;
        for (std::uint32_t i = 0; i < many; ++i) {
            const std::uint32_t cell = (round + i) % 5 * 69 + 32 + i;
            layer.set(cell, !layer.has(cell));
        }
        REQUIRE(layer.changes_since(1, told, changes) == many);
        for (std::uint32_t i = 0; i < many; ++i) {
            copy.apply_change(1, changes[i]);
        }
        told = layer.version(1);
        for (std::uint32_t cell = 0; cell < layer.cells(); ++cell) {
            REQUIRE(copy.has(cell) == layer.has(cell));
        }
    }
    CHECK(layer.changes_since(1, told, changes) == 0);
    CHECK(layer.changes_since(1, told - 8, changes) == 8);
    CHECK(layer.changes_since(1, told - 9, changes) == 0);
    // a change outside the layer does nothing: chunk 2 has 5 columns
    const std::uint32_t before = copy.version(2);
    copy.apply_change(2, content::change_has_piece | 31);
    CHECK(copy.version(2) == before);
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
    client::Client early(world.content, "127.0.0.1", world.server.port());
    REQUIRE(world.until({&early}, [&] { return !early.scenery().empty(); }));
    const std::uint32_t near = world.chop_near(0.0f);
    const std::uint32_t far = world.chop_near(500.0f);
    // the layer is as the content makes it, but for the cell that fell nearby
    REQUIRE(world.until({&early}, [&] { return !sees(early, near); }));
    world.until({&early}, [] { return false; }, 100);
    CHECK(sees(early, far)); // too far to be told
    // the changed chunk once, however many turns have passed
    CHECK(world.server.stats().chunks == 1);
    CHECK(world.server.stats().chunk_bytes == 137); // all of it, the first time
    const runtime::Scenery &layer = world.game.scenery()[0];
    for (std::uint32_t cell = 0; cell < layer.cells(); ++cell) {
        if (cell != far) {
            REQUIRE(early.scenery()[0].has(cell) == layer.has(cell));
        }
    }

    // one that joins later hears of it too
    client::Client late(world.content, "127.0.0.1", world.server.port());
    REQUIRE(world.until({&early, &late}, [&] {
        return !late.scenery().empty() && !sees(late, near);
    }));

    // one more change of a chunk it knows is told as that cell alone
    const auto told = world.server.stats();
    const std::uint32_t again = world.chop_near(0.0f);
    REQUIRE(world.until({&early, &late}, [&] {
        return !sees(early, again) && !sees(late, again);
    }));
    CHECK(world.server.stats().chunks == told.chunks + 2);
    CHECK(world.server.stats().chunk_bytes == told.chunk_bytes + 2 * 12);

    // going there, the player is told
    const auto player = world.game.world().find(early.self());
    REQUIRE(player.has_value());
    world.game.world().value(*player, world.position, 0) =
        layer.position(far)[0];
    REQUIRE(world.until({&early, &late}, [&] { return !sees(early, far); }));
    CHECK(sees(late, far));
}
