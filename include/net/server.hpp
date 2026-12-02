#pragma once

#include "net/protocol.hpp"
#include "runtime/game.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace forgeexten::net {

struct ServerOptions {
    // Where to listen. 0 asks for any free port; port() says which.
    std::uint16_t port = 0;
    // Only this machine by default: `any` opens the server to the network.
    bool any = false;
    std::size_t max_players = 64;
    // Entities farther than this from a player are not told to it.
    float interest_radius = 60.0f;
    // Each player gets a snapshot every this many ticks, and one share of the
    // players is told on each tick.
    unsigned snapshot_every = 3;
};

// The server of a game: it runs the world and tells each player what is near
// it. The world is the Game it is given, which only the caller ticks.
class Server {
  public:
    // Throws if the content has no controls (nothing to join as) or the port
    // cannot be taken.
    Server(runtime::Game &game, const ServerOptions &options);
    ~Server();
    Server(const Server &) = delete;
    Server &operator=(const Server &) = delete;

    std::uint16_t port() const;
    std::size_t players() const;

    // How many packets were not messages of ours, since the start.
    std::uint64_t malformed() const;

    // What was sent as snapshots since the start.
    struct Stats {
        std::uint64_t snapshots = 0; // whole
        std::uint64_t deltas = 0;
        std::uint64_t bytes = 0; // of both
    };
    Stats stats() const;

    // Takes what has arrived: players that join, leave or press keys. Call it
    // between ticks.
    void poll();

    // Sends the snapshots that are due. Call it after each tick.
    void after_tick();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace forgeexten::net
