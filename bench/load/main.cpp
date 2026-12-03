// How many players one server process carries: a real server and real ENet
// clients on loopback, the clients in a process of their own. Linux only.
//   xmake f -m release && xmake build load && xmake run load PLAYERS [THINGS]
// PLAYERS join (half of them walking) a world of THINGS solid entities. Nothing
// here is part of `xmake test`.

#include "net/client.hpp"
#include "net/server.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace forgeexten;
using Clock = std::chrono::steady_clock;

namespace {

// The machine of `bench`, so that the two can be compared, and a walker.
const std::string content_text = R"(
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
register.entity("b:thing", {
    components = { ["b:v"] = {}, ["engine:position"] = {}, ["engine:body"] = { radius = 0.5 } },
    machine = "b:logic",
})
register.contact("b:bump", { a = "b:thing", b = "b:thing", event = "b:touched" })
register.component("b:walk", { speed = 4, forward = 1 })
register.machine("b:walker", {
    with = { pos = "engine:position", walk = "b:walk" },
    initial = "idle",
    states = {
        idle = { on = { ["b:w_down"] = "forward" } },
        forward = {
            run = behavior.step { value = "pos.z", by = "walk.forward", speed = "walk.speed" },
            on = { ["b:w_up"] = "idle" },
        },
    },
})
register.entity("b:player", {
    components = { ["engine:position"] = {}, ["b:walk"] = {} },
    machine = "b:walker",
})
register.controls("b:keys", {
    entity = "b:player",
    keys = { w = { down = "b:w_down", up = "b:w_up" } },
})
)";

constexpr float density = 0.05f; // things for each square meter, as in `bench`
constexpr auto join_limit = std::chrono::seconds(60);
constexpr auto warmup = std::chrono::seconds(3);
constexpr auto measured = std::chrono::seconds(10);

volatile std::sig_atomic_t counting = 0, done = 0;

// The other process: `count` clients, joining a few at a time.
void players_side(const content::Content &content, std::uint16_t port,
                  std::uint32_t count) {
    std::signal(SIGUSR1, [](int) { counting = 1; });
    std::signal(SIGUSR2, [](int) { done = 1; });
    std::vector<std::unique_ptr<net::Client>> clients;
    std::vector<std::uint64_t> seen(count, 0);
    std::vector<char> pressed(count, 0);
    std::uint64_t news = 0, loops = 0;
    Clock::time_point since{};
    while (done == 0) {
        const auto start = Clock::now();
        for (int i = 0; i < 16 && clients.size() < count; ++i) {
            clients.push_back(
                std::make_unique<net::Client>(content, "127.0.0.1", port));
        }
        if (counting != 0 && since == Clock::time_point{}) {
            since = start;
            news = loops = 0;
        }
        for (std::size_t i = 0; i < clients.size(); ++i) {
            net::Client &client = *clients[i];
            client.poll();
            if (i % 2 == 0 && pressed[i] == 0) {
                pressed[i] = client.press(content::Key::w, true) ? 1 : 0;
            }
            if (client.snapshot().tick != seen[i]) {
                seen[i] = client.snapshot().tick;
                ++news;
            }
        }
        ++loops;
        std::this_thread::sleep_until(start + std::chrono::milliseconds(5));
    }
    const double seconds =
        std::chrono::duration<double>(Clock::now() - since).count();
    const auto lost = std::ranges::count_if(clients, [](const auto &client) {
        return client->state() != net::Client::State::joined;
    });
    spdlog::info("clients: {:.1f} snapshots/s each (20 asked), {} not joined, "
                 "{:.1f} ms a round of polls",
                 static_cast<double>(news) / seconds / count, lost,
                 1000.0 * seconds / static_cast<double>(loops));
}

struct Phase {
    std::vector<float> ms;
    void report(const char *what) {
        std::ranges::sort(ms);
        double sum = 0;
        for (const float value : ms) {
            sum += value;
        }
        spdlog::info("{:<10} mean {:>6.2f}  p99 {:>6.2f}  max {:>6.2f} ms",
                     what, sum / static_cast<double>(ms.size()),
                     ms[ms.size() * 99 / 100], ms.back());
    }
};

// A number of the command line, from 0 to `most`.
bool number(const char *text, std::uint32_t most, std::uint32_t &out) {
    const char *end = text + std::string_view(text).size();
    const auto [stop, error] = std::from_chars(text, end, out);
    return error == std::errc() && stop == end && out <= most;
}

} // namespace

int main(int argc, char **argv) {
    std::uint32_t count = 0, things = 27'500;
    if (argc < 2 || argc > 3 || !number(argv[1], 4000, count) || count == 0 ||
        (argc == 3 && !number(argv[2], 4'000'000, things))) {
        spdlog::error("usage: load PLAYERS(1-4000) [THINGS]");
        return 1;
    }
    // each client has a socket of its own
    rlimit files{};
    if (getrlimit(RLIMIT_NOFILE, &files) == 0) {
        files.rlim_cur = files.rlim_max;
        setrlimit(RLIMIT_NOFILE, &files);
    }

    runtime::Game game(script::load_script(content_text), things + count);
    const auto &types = game.content().entities;
    const std::size_t thing = content::find_named(types, "b:thing").value();
    const std::size_t player = content::find_named(types, "b:player").value();
    const std::size_t position =
        content::find_named(game.content().components,
                            content::position_component)
            .value();
    const float side =
        std::sqrt(static_cast<float>(std::max(things, count)) / density);
    std::mt19937 random(11);
    std::uniform_real_distribution<float> place(0.0f, side);
    const auto put = [&](ecs::Entity entity) {
        game.world().value(entity, position, 0) = place(random);
        game.world().value(entity, position, 2) = place(random);
    };
    for (std::uint32_t i = 0; i < things; ++i) {
        put(game.spawn(thing));
    }

    net::ServerOptions options;
    options.max_players = count;
    net::Server server(game, options);
    // the clients must not start with the log lines of the server buffered
    spdlog::default_logger()->flush();
    const pid_t child = fork();
    if (child < 0) {
        spdlog::error("cannot start the process of the clients");
        return 1;
    }
    if (child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        players_side(game.content(), server.port(), count);
        spdlog::default_logger()->flush();
        _exit(0); // the server is the parent's to close
    }
    spdlog::set_level(spdlog::level::info);

    std::vector<char> placed(things + count + 1024, 0);
    std::vector<runtime::EntityView> views;
    std::size_t known = 0;
    // Players start where the content says, all in one spot: spread them.
    const auto spread = [&] {
        if (server.players() == known) {
            return;
        }
        known = server.players();
        game.snapshot(views);
        for (const runtime::EntityView &view : views) {
            if (view.type == player && view.entity.index < placed.size() &&
                placed[view.entity.index] == 0) {
                placed[view.entity.index] = 1;
                put(view.entity);
            }
        }
    };

    Phase poll, tick, send, whole;
    net::Server::Stats before{};
    const auto began = Clock::now();
    auto step = began;
    std::optional<Clock::time_point> full, measuring;
    std::uint64_t late = 0;
    for (;;) {
        step = runtime::next_step(step, Clock::now());
        std::this_thread::sleep_until(step);
        const auto a = Clock::now();
        server.poll();
        spread();
        const auto b = Clock::now();
        game.tick();
        const auto c = Clock::now();
        server.after_tick();
        const auto d = Clock::now();
        if (!full && (server.players() == count || d - began > join_limit)) {
            full = d;
            spdlog::info("{} of {} players joined in {:.1f} s",
                         server.players(), count,
                         std::chrono::duration<double>(d - began).count());
        }
        if (full && !measuring && d - *full > warmup) {
            measuring = d;
            before = server.stats();
            kill(child, SIGUSR1);
        } else if (measuring) {
            const auto ms = [](Clock::duration time) {
                return std::chrono::duration<float, std::milli>(time).count();
            };
            poll.ms.push_back(ms(b - a));
            tick.ms.push_back(ms(c - b));
            send.ms.push_back(ms(d - c));
            whole.ms.push_back(ms(d - a));
            late += ms(d - a) > 1000.0f * runtime::fixed_step_seconds ? 1u : 0u;
            if (d - *measuring > measured) {
                break;
            }
        }
    }
    const double seconds =
        std::chrono::duration<double>(Clock::now() - *measuring).count();
    const net::Server::Stats after = server.stats();
    const auto sent =
        after.snapshots + after.deltas - before.snapshots - before.deltas;
    kill(child, SIGUSR2);
    // the server keeps answering nothing while the clients report
    waitpid(child, nullptr, 0);
    spdlog::info("{} players, {} things, square of {:.0f} m", server.players(),
                 things, side);
    poll.report("poll");
    tick.report("tick");
    send.report("send");
    whole.report("all");
    spdlog::info("{:.1f} ticks/s, {} of {} ticks over budget",
                 static_cast<double>(whole.ms.size()) / seconds, late,
                 whole.ms.size());
    spdlog::info("sent {:.1f} messages/s a player, {:.1f} MB/s in all, {} "
                 "malformed",
                 static_cast<double>(sent) / seconds /
                     static_cast<double>(std::max<std::size_t>(known, 1)),
                 static_cast<double>(after.bytes - before.bytes) / seconds /
                     1e6,
                 server.malformed());
    return 0;
}
