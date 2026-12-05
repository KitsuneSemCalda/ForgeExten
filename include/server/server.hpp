#pragma once

#include "net/protocol.hpp"
#include "runtime/game.hpp"
#include "server/link.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace forgeexten::server {

// The server is one process of a world that is divided in zones (ADR 0037).
struct ZoneOptions {
    std::uint32_t zone = 0; // the zone this process runs: an index into zones
    std::uint16_t link_port = 0; // where the other processes connect
    bool link_any = false;       // from the network, and not only this machine
    std::uint64_t key = 0;       // shared by the processes of the world
    std::vector<LinkPeer> peers; // the others, which can also be added later
};

// The most that ServerOptions::receive_buffer can ask for.
constexpr std::size_t max_receive_buffer = 64u << 20;

struct ServerOptions {
    // Where to listen. 0 asks for any free port; port() says which.
    std::uint16_t port = 0;
    // Only this machine by default: `any` opens the server to the network.
    bool any = false;
    std::size_t max_players = 64;
    // Entities farther than this from a player are not told to it.
    float interest_radius = 60.0f;
    // Bytes the system is asked to keep for what arrives between two polls:
    // what does not fit is lost (ADR 0042). 0 leaves what ENet sets, 256 KiB.
    // The system may give less, and then the server warns.
    std::size_t receive_buffer = 4u << 20;
    // Each player gets a snapshot every this many ticks, and one share of the
    // players is told on each tick.
    unsigned snapshot_every = 3;
    // Set when the content has zones and this is one of the processes. The
    // game must have been loaded with the scene of that zone.
    std::optional<ZoneOptions> zone;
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

    // The bytes the system gave for what arrives, as it was asked for them.
    std::size_t receive_buffer() const;

    // How many packets were not messages of ours, since the start.
    std::uint64_t malformed() const;

    // What was sent as snapshots since the start, the chunks of scenery told,
    // and the players that went
    // to another zone and came from one.
    struct Stats {
        std::uint64_t snapshots = 0; // whole
        std::uint64_t deltas = 0;
        std::uint64_t bytes = 0;  // of both
        std::uint64_t chunks = 0; // messages: whole or only the changed cells
        std::uint64_t chunk_bytes = 0;
        std::uint64_t huds = 0; // messages
        std::uint64_t news = 0; // messages
        std::uint64_t handed_out = 0;
        std::uint64_t handed_in = 0;
    };
    Stats stats() const;

    // Takes what has arrived: players that join, leave or press keys. Call it
    // between ticks.
    void poll();

    // The port the other processes of the world connect to, another process of
    // it to connect to, and whether a process of a zone is connected. Only
    // with ServerOptions::zone.
    std::uint16_t link_port() const;
    void add_peer(const LinkPeer &peer);
    bool linked(std::uint32_t zone) const;

    // Sends the snapshots that are due. Call it after each tick.
    void after_tick();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace forgeexten::server
