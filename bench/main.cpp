// Timings of the hot paths with a mixed load, not checks. Build in release:
//   xmake f -m release && xmake build bench && xmake run bench
// Nothing here is part of `xmake test`.

#include "net/delta.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"
#include "server/interest.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

using namespace forgeexten;

namespace {

// Four states, one behavior each. An entity goes round them at its own pace, so
// that at any tick the states are mixed and a few entities change state.
const std::string machine = R"(
register.component("b:v", { value = 0, top = 1, speed = 0.6, zero = 0, one = 0.1 })
register.machine("b:logic", {
    with = { v = "b:v" },
    initial = "falling",
    states = {
        falling = { run = behavior.move { value = "v.value", to = "v.zero", speed = "v.speed" },
                    done = "clearing", on = { ["b:touched"] = "falling" } },
        clearing = { run = behavior.set { value = "v.value", to = "v.zero" }, done = "starting" },
        starting = { run = behavior.add { value = "v.value", by = "v.one" }, done = "rising" },
        rising = { run = behavior.step { value = "v.value", by = "v.top", speed = "v.speed" },
                   when = { { value = "v.value", at_least = "v.top", to = "falling" } } },
    },
})
)";

const std::string plain = R"(
register.entity("b:thing", { components = { ["b:v"] = {} }, machine = "b:logic" })
)";

const std::string solid = R"(
register.entity("b:thing", {
    components = { ["b:v"] = {}, ["engine:position"] = {}, ["engine:body"] = { radius = 0.5 } },
    machine = "b:logic",
})
register.contact("b:bump", { a = "b:thing", b = "b:thing", event = "b:touched" })
)";

double now_us() {
    return std::chrono::duration<double, std::micro>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// The best of `rounds` timings of fn(), in microseconds for each call: what
// the code takes when nothing else on the machine gets in the way.
template <class Fn> double best(int rounds, int calls, Fn &&fn) {
    std::vector<double> times;
    for (int r = 0; r < rounds; ++r) {
        const double start = now_us();
        for (int i = 0; i < calls; ++i) {
            fn();
        }
        times.push_back((now_us() - start) / calls);
    }
    std::ranges::sort(times);
    return times.front();
}

// `count` entities with their own pace and place. Bodies are spread at about
// `density` for each square meter. `churn` destroys and makes again a part of
// them, so that rows are no longer in the order of the indices.
void fill(runtime::Game &game, std::uint32_t count, bool shuffled) {
    const auto &components = game.content().components;
    const auto value = content::find_named(components, "b:v").value();
    const auto position =
        content::find_named(components, content::position_component);
    const auto field = [&](const char *name) {
        return content::find_named(components[value].fields, name).value();
    };
    std::mt19937 random(11);
    std::uniform_real_distribution<float> part(0.0f, 1.0f);
    const float side = std::sqrt(static_cast<float>(count) / 0.05f);
    std::vector<ecs::Entity> made;
    const auto make = [&] {
        const ecs::Entity entity = game.spawn(0);
        ecs::World &world = game.world();
        world.value(entity, value, field("value")) = part(random);
        world.value(entity, value, field("speed")) = 0.3f + 0.6f * part(random);
        if (position) {
            world.value(entity, *position, 0) = side * part(random);
            world.value(entity, *position, 2) = side * part(random);
        }
        return entity;
    };
    for (std::uint32_t i = 0; i < count; ++i) {
        made.push_back(make());
    }
    if (shuffled) {
        std::ranges::shuffle(made, random);
        for (std::uint32_t i = 0; i < count / 2; ++i) {
            (void)game.world().destroy(made[i]);
        }
        for (std::uint32_t i = 0; i < count / 2; ++i) {
            make();
        }
    }
    for (int i = 0; i < 600; ++i) { // lets the states mix
        game.tick();
    }
}

void ticks(const char *what, const std::string &content, std::uint32_t count,
           bool shuffled) {
    runtime::Game game(script::load_script(machine + content), count);
    fill(game, count, shuffled);
    const double us = best(7, 100, [&] { game.tick(); });
    spdlog::info("{:<10} {:>7} {:<8} {:>9.1f} us/tick", what, count,
                 shuffled ? "shuffled" : "in order", us);
}

// What a server does to make the message of every player, all in one go:
// `moving` in a hundred of what each one sees moved since the one before, which
// it has acknowledged.
void messages(std::vector<net::Snapshot> &seen, unsigned moving) {
    std::vector<net::DeltaSender> senders(seen.size());
    std::vector<std::uint8_t> bytes;
    std::uint64_t tick = 0;
    std::size_t sent = 0;
    std::vector<double> times;
    for (int round = 0; round < 12; ++round) {
        tick += 3;
        for (net::Snapshot &snapshot : seen) {
            snapshot.tick = tick;
            for (std::size_t i = 0; i < snapshot.pieces.size(); ++i) {
                if (i % 100 < moving) {
                    snapshot.pieces[i].position[0] += 0.1f;
                }
            }
        }
        sent = 0;
        const double start = now_us();
        for (std::size_t p = 0; p < seen.size(); ++p) {
            senders[p].make(seen[p], bytes);
            sent += bytes.size();
            senders[p].acknowledge(tick);
        }
        times.push_back(now_us() - start);
    }
    // the first rounds fill what each sender keeps
    const double us = *std::min_element(times.begin() + 6, times.end());
    spdlog::info("messages   {:>7} players, {:>3}% moving: {:.0f} us "
                 "({:.2f} us and {} bytes each)",
                 seen.size(), moving, us, us / seen.size(), sent / seen.size());
}

// What a server does to tell `players` what is near them, all in one go.
void interest(std::uint32_t count, std::uint32_t players) {
    runtime::Game game(script::load_script(machine + solid), count);
    fill(game, count, false);
    std::vector<runtime::EntityView> views;
    views.reserve(count);
    server::Interest grid(count);
    std::vector<net::Piece> pieces;
    pieces.reserve(net::max_pieces);
    // about 190 entities within the radius of each player
    const float radius = std::sqrt(190.0f / (3.14159f * 0.05f));
    const double view = best(7, 20, [&] { game.snapshot(views); });
    const double build = best(7, 20, [&] { grid.build(views, radius); });
    std::size_t told = 0;
    const double near = best(7, 1, [&] {
        for (std::uint32_t p = 0; p < players; ++p) {
            grid.near(p * (count / players), pieces);
            told += pieces.size();
        }
    });
    spdlog::info("interest   {:>7} {:>5} players: views {:.0f} us, grid "
                 "{:.0f} us, near {:.0f} us ({:.2f} us each, {} told)",
                 count, players, view, build, near, near / players,
                 told / (7 * players));
    std::vector<net::Snapshot> seen(players);
    for (std::uint32_t p = 0; p < players; ++p) {
        grid.near(p * (count / players), seen[p].pieces);
    }
    for (const unsigned moving : {0u, 10u, 100u}) {
        messages(seen, moving);
    }
}

} // namespace

int main() {
    for (const std::uint32_t count : {10'000u, 100'000u}) {
        for (const bool shuffled : {false, true}) {
            ticks("machines", plain, count, shuffled);
            ticks("bodies", solid, count, shuffled);
        }
    }
    interest(10'000, 1'000);
    interest(110'000, 10'000);
}
