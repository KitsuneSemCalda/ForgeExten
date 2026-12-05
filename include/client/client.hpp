#pragma once

#include "net/delta.hpp"
#include "net/protocol.hpp"
#include "runtime/scenery.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace forgeexten::client {

// A player's side: it joins a server, sends keys and keeps the last snapshot.
class Client {
  public:
    enum class State {
        connecting,
        joined,
        refused, // the server said no: refusal() says why
        lost,    // the connection failed or ended
    };

    // Throws if the address cannot be read. The connection itself happens in
    // poll(). `content` is the game the client loaded, to tell the server.
    Client(const content::Content &content, const std::string &host,
           std::uint16_t port);
    ~Client();
    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;

    State state() const;
    std::optional<net::Refusal> refusal() const;

    // The entity of this player, once joined.
    std::uint32_t self() const;

    // How many times a server sent it on to another process (ADR 0037).
    std::uint32_t hops() const;

    // The newest snapshot that arrived: older ones are dropped.
    const net::Snapshot &snapshot() const;

    // The states that arrived, for Playback to draw between.
    const net::DeltaReceiver &received() const;

    // What the hud of the content shows now, as the server last said: one value
    // for each field of its lines. Nothing while it is not to be shown; a hud
    // with no field is shown while joined.
    std::optional<std::span<const float>> hud() const;

    // What there was to say that arrived in the last poll(), in order. Each
    // fits its message of the content. At most 64; more are lost.
    std::span<const net::News> news() const;

    // The layers of scenery the server told of, made from the content, with the
    // cells that changed near this player as the server last said them.
    const std::vector<runtime::Scenery> &scenery() const;

    void poll();

    // False unless joined.
    bool press(content::Key key, bool down);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace forgeexten::client
