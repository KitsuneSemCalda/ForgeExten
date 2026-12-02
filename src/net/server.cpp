#include "net/server.hpp"

#include "content/fingerprint.hpp"
#include "net/delta.hpp"
#include "net/interest.hpp"

#include <enet/enet.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace forgeexten::net {

namespace {

constexpr enet_uint8 reliable_channel = 0;
constexpr enet_uint8 snapshot_channel = 1;
constexpr int max_events_per_poll = 1024;
// ENet drops a connection it has no place for, without a word. A few more
// places than players let the server say that it is full.
constexpr std::size_t spare_places = 8;
constexpr std::size_t max_places = 4095; // ENet's limit
// A peer that has not said hello by then is a stranger holding a place.
constexpr enet_uint32 hello_timeout_ms = 5000;

} // namespace

struct Server::Impl {
    struct Player {
        bool joined = false;
        bool used = false;
        ecs::Entity entity{};
        enet_uint32 since = 0; // when the peer connected
        DeltaSender sender;
    };

    runtime::Game &game;
    ServerOptions options;
    ENetHost *host = nullptr;
    std::uint16_t port = 0;
    std::uint32_t fingerprint_ = 0;
    std::vector<Player> players; // by the id of the peer
    std::size_t joined = 0;
    std::uint64_t malformed = 0;
    Server::Stats stats;
    unsigned ticks_since = 0;

    std::vector<std::uint8_t> bytes;
    std::vector<runtime::EntityView> views;
    std::vector<std::uint32_t> slot_of; // per entity index: its place in views
    Interest interest;
    Snapshot snapshot;

    Impl(runtime::Game &g, const ServerOptions &o)
        : game(g), options(o), interest(g.world().capacity()) {}
    ~Impl() {
        if (host != nullptr) {
            for (std::size_t i = 0; i < host->peerCount; ++i) {
                if (host->peers[i].state != ENET_PEER_STATE_DISCONNECTED) {
                    enet_peer_disconnect_now(&host->peers[i], 0);
                }
            }
            enet_host_destroy(host);
        }
        enet_deinitialize();
    }

    void send(ENetPeer *peer, enet_uint8 channel, enet_uint32 flags) {
        ENetPacket *packet =
            enet_packet_create(bytes.data(), bytes.size(), flags);
        if (packet == nullptr || enet_peer_send(peer, channel, packet) < 0) {
            if (packet != nullptr) {
                enet_packet_destroy(packet);
            }
        }
    }

    void refuse(ENetPeer *peer, Refusal reason) {
        encode(reason, bytes);
        send(peer, reliable_channel, ENET_PACKET_FLAG_RELIABLE);
        enet_peer_disconnect_later(peer, 0);
    }

    void on_hello(ENetPeer *peer, Player &player,
                  std::span<const std::uint8_t> message) {
        Hello hello;
        if (player.joined || !decode(message, hello)) {
            ++malformed;
            return;
        }
        if (hello.version != protocol_version) {
            return refuse(peer, Refusal::wrong_version);
        }
        if (hello.content != fingerprint_) {
            return refuse(peer, Refusal::wrong_content);
        }
        if (joined >= options.max_players) {
            return refuse(peer, Refusal::full);
        }
        player.entity = game.spawn(game.content().controls->entity);
        player.joined = true;
        ++joined;
        player.sender.reset();
        const Welcome welcome{player.entity.index, game.now()};
        encode(welcome, bytes);
        send(peer, reliable_channel, ENET_PACKET_FLAG_RELIABLE);
        spdlog::info("player {} joined", player.entity.index);
    }

    void on_receive(ENetPeer *peer, enet_uint8 channel,
                    std::span<const std::uint8_t> message) {
        Player &player = players[peer->incomingPeerID];
        const auto kind = kind_of(message);
        // only the news that a snapshot arrived goes the unreliable way
        if (channel == snapshot_channel) {
            Ack ack;
            if (kind == Kind::ack && player.joined && decode(message, ack)) {
                player.sender.acknowledge(ack.tick);
            } else {
                ++malformed;
            }
            return;
        }
        if (channel != reliable_channel) {
            ++malformed;
            return;
        }
        if (kind == Kind::hello) {
            on_hello(peer, player, message);
        } else if (kind == Kind::key && player.joined) {
            KeyEvent key;
            if (decode(message, key)) {
                game.press(key.key, key.down, player.entity);
            } else {
                ++malformed;
            }
        } else {
            ++malformed;
        }
    }

    void on_gone(ENetPeer *peer) {
        Player &player = players[peer->incomingPeerID];
        if (player.joined) {
            // the entity may be gone already: the world has the last word
            if (game.world().destroy(player.entity)) {
                spdlog::info("player {} left", player.entity.index);
            }
            --joined;
        }
        player = {};
    }

    void poll() {
        ENetEvent event;
        for (int i = 0;
             i < max_events_per_poll && enet_host_service(host, &event, 0) > 0;
             ++i) {
            switch (event.type) {
            case ENET_EVENT_TYPE_CONNECT: {
                Player &player = players[event.peer->incomingPeerID];
                player = {};
                player.used = true;
                player.since = enet_time_get();
                break;
            }
            case ENET_EVENT_TYPE_RECEIVE:
                on_receive(event.peer, event.channelID,
                           {event.packet->data, event.packet->dataLength});
                enet_packet_destroy(event.packet);
                break;
            case ENET_EVENT_TYPE_DISCONNECT:
                on_gone(event.peer);
                break;
            case ENET_EVENT_TYPE_NONE:
                break;
            }
        }
    }

    // The world is looked at once for every `snapshot_every` ticks, and each
    // tick tells one share of the players what it saw: a tenth of a second of
    // news is not worth a tick that is three times longer. Players are shared
    // out by the place of their peer.
    void send_snapshots(unsigned share, unsigned shares) {
        if (share == 0) {
            look();
        }
        for (std::size_t p = share; p < players.size(); p += shares) {
            tell(p);
        }
    }

    void look() {
        game.snapshot(views);
        std::uint32_t most = 0;
        for (const runtime::EntityView &view : views) {
            most = std::max(most, view.entity.index + 1);
        }
        slot_of.assign(most, 0xffffffffu);
        for (std::uint32_t i = 0; i < views.size(); ++i) {
            slot_of[views[i].entity.index] = i;
        }
        interest.build(views, options.interest_radius);
    }

    // What was seen at the last look() is told to the player of peer `p`. A
    // thing that has gone since is still in it: the next one will not have it.
    void tell(std::size_t p) {
        Player &player = players[p];
        if (!player.joined || player.entity.index >= slot_of.size() ||
            slot_of[player.entity.index] == 0xffffffffu) {
            return;
        }
        const std::uint32_t slot = slot_of[player.entity.index];
        // the look was before this player came, if its index was someone's
        if (views[slot].entity != player.entity) {
            return;
        }
        interest.near(slot, snapshot.pieces);
        if (snapshot.pieces.empty()) {
            return;
        }
        snapshot.tick = game.now();
        const bool as_delta = player.sender.make(snapshot, bytes);
        ++(as_delta ? stats.deltas : stats.snapshots);
        stats.bytes += bytes.size();
        send(&host->peers[p], snapshot_channel, 0);
    }

    void after_tick() {
        const enet_uint32 now = enet_time_get();
        for (std::size_t p = 0; p < players.size(); ++p) {
            if (players[p].used && !players[p].joined &&
                now - players[p].since > hello_timeout_ms) {
                enet_peer_disconnect_now(&host->peers[p], 0);
                players[p] = {};
            }
        }
        const unsigned shares = std::max(options.snapshot_every, 1u);
        send_snapshots(ticks_since, shares);
        ticks_since = (ticks_since + 1) % shares;
        enet_host_flush(host);
    }
};

Server::Server(runtime::Game &game, const ServerOptions &options)
    : impl_(std::make_unique<Impl>(game, options)) {
    if (!game.content().controls) {
        throw std::runtime_error(
            "the game has no controls, so there is nothing to join as");
    }
    if (options.max_players == 0 ||
        options.max_players > max_places - spare_places) {
        throw std::runtime_error("max_players must be from 1 to " +
                                 std::to_string(max_places - spare_places));
    }
    if (enet_initialize() != 0) {
        throw std::runtime_error("ENet did not start");
    }
    Impl &impl = *impl_;
    impl.fingerprint_ = content::fingerprint(game.content());
    ENetAddress address;
    address.port = options.port;
    if (options.any) {
        address.host = ENET_HOST_ANY;
    } else if (enet_address_set_host_ip(&address, "127.0.0.1") != 0) {
        throw std::runtime_error("no address to listen on");
    }
    const std::size_t places = options.max_players + spare_places;
    impl.host = enet_host_create(&address, places, 2, 0, 0);
    if (impl.host == nullptr) {
        throw std::runtime_error("cannot listen on port " +
                                 std::to_string(options.port));
    }
    ENetAddress bound;
    if (enet_socket_get_address(impl.host->socket, &bound) != 0) {
        throw std::runtime_error("cannot read the port that was taken");
    }
    impl.port = bound.port;
    impl.players.resize(places);
    impl.views.reserve(game.world().capacity());
    impl.snapshot.pieces.reserve(max_pieces);
    impl.bytes.reserve(1 + 8 + 1 + max_pieces * 20);
    spdlog::info("server on port {}", impl.port);
}

Server::~Server() = default;

std::uint16_t Server::port() const { return impl_->port; }
std::size_t Server::players() const { return impl_->joined; }
std::uint64_t Server::malformed() const { return impl_->malformed; }
Server::Stats Server::stats() const { return impl_->stats; }
void Server::poll() { impl_->poll(); }
void Server::after_tick() { impl_->after_tick(); }

} // namespace forgeexten::net
