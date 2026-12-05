#include "server/serve.hpp"

#include "app/command.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"
#include "server/server.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace forgeexten::server {

namespace {

// A host and a port from "host:port".
bool read_address(std::string_view text, std::string &host,
                  std::uint16_t &port) {
    const std::size_t colon = text.rfind(':');
    if (colon == std::string_view::npos || colon == 0 ||
        !app::read_port(text.substr(colon + 1), port)) {
        return false;
    }
    host = std::string(text.substr(0, colon));
    return true;
}

// The key that the processes of a world share, from the text given.
std::uint64_t key_of(std::string_view text) {
    std::uint64_t hash = 14695981039346656037ull; // FNV-1a
    for (const char c : text) {
        hash = (hash ^ static_cast<std::uint8_t>(c)) * 1099511628211ull;
    }
    return hash;
}

} // namespace

// Runs the world in real time and lets players join, until interrupted or
// after `ticks`.
int serve(int argc, char **argv) {
    const char *directory = "packages";
    std::optional<std::uint64_t> ticks;
    ServerOptions options;
    options.port = app::default_port;
    app::Keep keep;
    // the zone of this process, and how the others are reached (ADR 0037)
    std::string zone_name;
    std::string link_key;
    std::uint16_t link_port = 0;
    bool link_any = false;
    std::vector<std::string> peer_texts;
    for (int i = 0; i < argc; ++i) {
        const std::string_view argument = argv[i];
        const auto next = [&]() -> std::string_view {
            return i + 1 < argc ? argv[++i] : "";
        };
        bool consumed = false;
        if (!app::keep_option(argument, i, argc, argv, keep, consumed,
                              runtime::ticks_per_second)) {
            return 1;
        }
        if (consumed) {
            continue;
        }
        if (argument == "--zone") {
            zone_name = std::string(next());
        } else if (argument == "--link-key") {
            link_key = std::string(next());
        } else if (argument == "--link-port") {
            if (!app::read_port(next(), link_port)) {
                spdlog::error("--link-port needs a number from 1 to 65535");
                return 1;
            }
        } else if (argument == "--link-public") {
            link_any = true;
        } else if (argument == "--peer") {
            peer_texts.emplace_back(next());
        } else if (argument == "--port") {
            if (!app::read_port(next(), options.port)) {
                spdlog::error("--port needs a number from 1 to 65535");
                return 1;
            }
        } else if (argument == "--public") {
            options.any = true;
        } else if (argument == "--max-players") {
            std::uint64_t count = 0;
            if (!app::read_count(next(), count) || count < 1) {
                spdlog::error("--max-players needs a number");
                return 1;
            }
            options.max_players = static_cast<std::size_t>(count);
        } else if (argument == "--receive-buffer") {
            std::uint64_t kib = 0;
            if (!app::read_count(next(), kib) ||
                kib > max_receive_buffer / 1024) {
                spdlog::error("--receive-buffer needs KiB from 0 to {}",
                              max_receive_buffer / 1024);
                return 1;
            }
            options.receive_buffer = static_cast<std::size_t>(kib) * 1024;
        } else if (argument == "--ticks") {
            std::uint64_t count = 0;
            if (!app::read_count(next(), count)) {
                spdlog::error("--ticks needs a number");
                return 1;
            }
            ticks = count;
        } else {
            directory = argv[i];
        }
    }
    try {
        content::Content content = script::load_packages(directory);
        if (content.scenes.empty()) {
            spdlog::info("no scene is registered, nothing to serve");
            return 0;
        }
        spdlog::flush_on(spdlog::level::debug);
        // room for the scene and for the players, and as much again
        const std::uint32_t capacity = std::max<std::uint32_t>(
            app::capacity_for(content),
            static_cast<std::uint32_t>(2 * options.max_players));
        // the zone this process runs, if the game has zones
        std::size_t scene = 0;
        if (!content.zones.empty() || !zone_name.empty()) {
            const auto zone = content::find_named(content.zones, zone_name);
            if (!zone) {
                spdlog::error("this game has zones: say which one with "
                              "--zone ({})",
                              content.zones.empty() ? "it has none"
                                                    : content.zones[0].name);
                return 1;
            }
            if (link_key.empty()) {
                spdlog::error("a zone needs --link-key, the secret that the "
                              "processes of the world share");
                return 1;
            }
            scene = content.zones[*zone].scene;
            ZoneOptions zone_options;
            zone_options.zone = static_cast<std::uint32_t>(*zone);
            zone_options.link_port = link_port;
            zone_options.link_any = link_any;
            zone_options.key = key_of(link_key);
            for (const std::string &text : peer_texts) {
                // zone=linkhost:linkport,clienthost:clientport
                const std::size_t equals = text.find('=');
                const std::size_t comma = text.find(',');
                LinkPeer peer;
                const auto other =
                    equals == std::string::npos
                        ? std::nullopt
                        : content::find_named(
                              content.zones,
                              std::string_view(text).substr(0, equals));
                if (!other || comma == std::string::npos ||
                    !read_address(std::string_view(text).substr(
                                      equals + 1, comma - equals - 1),
                                  peer.link_host, peer.link_port) ||
                    !read_address(std::string_view(text).substr(comma + 1),
                                  peer.client_host, peer.client_port)) {
                    spdlog::error("--peer needs zone=linkhost:linkport,"
                                  "clienthost:clientport");
                    return 1;
                }
                peer.zone = static_cast<std::uint32_t>(*other);
                zone_options.peers.push_back(peer);
            }
            options.zone = zone_options;
        }
        runtime::Game game(std::move(content), capacity);
        if (!keep.load.empty()) {
            if (!app::load_saved(game, keep.load)) {
                return 1;
            }
            // the players of that run are gone: their entities are not kept,
            // and each player that joins gets a new one
            std::vector<runtime::EntityView> views;
            game.snapshot(views);
            const std::size_t player_type = game.content().controls->entity;
            for (const runtime::EntityView &view : views) {
                if (view.type == player_type) {
                    game.world().destroy(view.entity).value();
                }
            }
        } else {
            game.load(scene);
        }
        Server server(game, options);
        std::signal(SIGINT, app::on_interrupt);
        auto due = std::chrono::steady_clock::now();
        while ((!ticks || game.now() < *ticks) && app::interrupted == 0) {
            std::this_thread::sleep_until(due);
            due = runtime::next_step(due, std::chrono::steady_clock::now());
            server.poll();
            game.tick();
            server.after_tick();
            if (game.now() % keep.every == 0) {
                app::save_now(game, keep);
            }
        }
        app::save_now(game, keep);
    } catch (const std::exception &error) {
        spdlog::error("serve failed: {}", error.what());
        return 1;
    }
    return 0;
}

} // namespace forgeexten::server
