#pragma once

// How the processes of one world talk to each other (ADR 0037): they hand a
// player's entity over, and nothing else. It is for a private network: there
// is a shared key but no encryption.

#include "net/protocol.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace forgeexten::server {

// Another process of the world: where to reach it as a server (link) and where
// players are told to go (client).
struct LinkPeer {
    std::uint32_t zone = 0;
    std::string link_host;
    std::uint16_t link_port = 0;
    std::string client_host;
    std::uint16_t client_port = 0;
};

struct LinkOptions {
    std::uint16_t port = 0;    // where to listen; 0 for any free one
    bool any = false;          // the network, and not only this machine
    std::uint64_t key = 0;     // the same in all the processes of a world
    std::uint32_t zone = 0;    // the zone this process runs
    std::uint32_t content = 0; // content::fingerprint(): the same game
};

class Link {
  public:
    // Someone hands over an entity, with the ticket of the player. True to take
    // it.
    using Receive = std::function<bool(std::uint64_t ticket,
                                       std::span<const std::uint8_t> state)>;
    // What a process that was handed an entity of ours said.
    using Result = std::function<void(std::uint64_t ticket, bool accepted)>;

    // Throws if the port cannot be taken.
    Link(const LinkOptions &options, Receive receive, Result result);
    ~Link();
    Link(const Link &) = delete;
    Link &operator=(const Link &) = delete;

    std::uint16_t port() const;

    // Starts to connect to `peer` and goes on trying while it is not there.
    void add_peer(const LinkPeer &peer);

    // Whether a process of that zone is connected and has proved the key.
    bool ready(std::uint32_t zone) const;

    // Where players of that zone go, from add_peer().
    std::optional<std::pair<std::string, std::uint16_t>>
    client_address(std::uint32_t zone) const;

    // Hands the entity over. False if that zone is not ready, or the state is
    // too big to send.
    bool send(std::uint32_t zone, std::uint64_t ticket,
              std::span<const std::uint8_t> state);

    void poll();

    // Messages that were not what a process of ours says, and hellos with a
    // wrong key, game or version, since the start.
    std::uint64_t refused() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace forgeexten::server
