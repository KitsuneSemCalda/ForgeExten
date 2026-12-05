#include "server/link.hpp"

#include <enet/enet.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <map>
#include <stdexcept>
#include <vector>

namespace forgeexten::server {

using namespace forgeexten::net;

namespace {

constexpr int max_events_per_poll = 256;
constexpr enet_uint32 retry_ms = 1000;
// More places than the processes we know, for the ones that connect to us.
constexpr std::size_t places = 64;

} // namespace

struct Link::Impl {
    struct Seat {
        bool outgoing = false;      // we connected to it
        bool authenticated = false; // it proved the key
        std::uint32_t zone = 0;     // of the other, once it did
    };

    LinkOptions options;
    Receive receive;
    Result result;
    ENetHost *host = nullptr;
    std::uint16_t port = 0;
    std::vector<LinkPeer> peers;
    std::vector<ENetPeer *> outgoing;          // for each of peers
    std::vector<Seat> seats;                   // by the id of the peer
    std::map<std::uint32_t, ENetPeer *> ready; // zone -> peer
    enet_uint32 last_try = 0;
    std::uint64_t refused = 0;
    std::vector<std::uint8_t> bytes;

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

    void send(ENetPeer *peer) {
        ENetPacket *packet = enet_packet_create(bytes.data(), bytes.size(),
                                                ENET_PACKET_FLAG_RELIABLE);
        if (packet != nullptr && enet_peer_send(peer, 0, packet) < 0) {
            enet_packet_destroy(packet);
        }
    }

    Seat &seat(ENetPeer *peer) { return seats[peer->incomingPeerID]; }

    void say_hello(ENetPeer *peer) {
        encode(LinkHello{protocol_version, options.content, options.key,
                         options.zone},
               bytes);
        send(peer);
    }

    void on_hello(ENetPeer *peer, std::span<const std::uint8_t> message) {
        Seat &s = seat(peer);
        LinkHello hello;
        if (s.authenticated || !decode(message, hello) ||
            hello.version != protocol_version ||
            hello.content != options.content || hello.key != options.key ||
            hello.zone == options.zone) {
            ++refused;
            enet_peer_disconnect_now(peer, 0);
            s = {};
            return;
        }
        s.authenticated = true;
        s.zone = hello.zone;
        ready[hello.zone] = peer;
        // the one that connected has said hello; the one that was connected to
        // answers with its own, so that both know
        if (!s.outgoing) {
            say_hello(peer);
        }
    }

    void on_receive(ENetPeer *peer, std::span<const std::uint8_t> message) {
        const auto kind = kind_of(message);
        if (kind == Kind::link_hello) {
            return on_hello(peer, message);
        }
        if (!seat(peer).authenticated) {
            // anything before the hello is a stranger
            ++refused;
            enet_peer_disconnect_now(peer, 0);
            seat(peer) = {};
            return;
        }
        Handoff handoff;
        HandoffAnswer answer;
        if (kind == Kind::handoff && decode(message, handoff)) {
            const bool taken = handoff.zone == options.zone &&
                               receive(handoff.ticket, handoff.state);
            encode(HandoffAnswer{handoff.ticket, taken}, bytes);
            send(peer);
        } else if ((kind == Kind::handoff_ok || kind == Kind::handoff_no) &&
                   decode(message, answer)) {
            result(answer.ticket, answer.accepted);
        } else {
            ++refused;
        }
    }

    void gone(ENetPeer *peer) {
        Seat &s = seat(peer);
        if (s.authenticated) {
            const auto found = ready.find(s.zone);
            if (found != ready.end() && found->second == peer) {
                ready.erase(found);
            }
        }
        for (ENetPeer *&mine : outgoing) {
            if (mine == peer) {
                mine = nullptr;
            }
        }
        s = {};
    }

    void connect(std::size_t i) {
        ENetAddress address;
        if (enet_address_set_host(&address, peers[i].link_host.c_str()) != 0) {
            return;
        }
        address.port = peers[i].link_port;
        outgoing[i] = enet_host_connect(host, &address, 1, 0);
        if (outgoing[i] != nullptr) {
            seat(outgoing[i]) = {true, false, 0};
        }
    }

    void poll() {
        const enet_uint32 now = enet_time_get();
        if (now - last_try >= retry_ms) {
            last_try = now;
            for (std::size_t i = 0; i < peers.size(); ++i) {
                if (outgoing[i] == nullptr && !ready.contains(peers[i].zone)) {
                    connect(i);
                }
            }
        }
        ENetEvent event;
        for (int i = 0;
             i < max_events_per_poll && enet_host_service(host, &event, 0) > 0;
             ++i) {
            switch (event.type) {
            case ENET_EVENT_TYPE_CONNECT:
                if (seat(event.peer).outgoing) {
                    say_hello(event.peer);
                }
                break;
            case ENET_EVENT_TYPE_RECEIVE:
                on_receive(event.peer,
                           {event.packet->data, event.packet->dataLength});
                enet_packet_destroy(event.packet);
                break;
            case ENET_EVENT_TYPE_DISCONNECT:
                gone(event.peer);
                break;
            case ENET_EVENT_TYPE_NONE:
                break;
            }
        }
    }
};

Link::Link(const LinkOptions &options, Receive receive, Result result)
    : impl_(std::make_unique<Impl>()) {
    if (enet_initialize() != 0) {
        throw std::runtime_error("ENet did not start");
    }
    Impl &impl = *impl_;
    impl.options = options;
    impl.receive = std::move(receive);
    impl.result = std::move(result);
    ENetAddress address;
    address.port = options.port;
    if (options.any) {
        address.host = ENET_HOST_ANY;
    } else if (enet_address_set_host_ip(&address, "127.0.0.1") != 0) {
        throw std::runtime_error("no address to link on");
    }
    impl.host = enet_host_create(&address, places, 1, 0, 0);
    if (impl.host == nullptr) {
        throw std::runtime_error("cannot link on port " +
                                 std::to_string(options.port));
    }
    ENetAddress bound;
    if (enet_socket_get_address(impl.host->socket, &bound) != 0) {
        throw std::runtime_error("cannot read the link port that was taken");
    }
    impl.port = bound.port;
    impl.seats.resize(places);
    spdlog::info("link on port {}", impl.port);
}

Link::~Link() = default;

std::uint16_t Link::port() const { return impl_->port; }

void Link::add_peer(const LinkPeer &peer) {
    impl_->peers.push_back(peer);
    impl_->outgoing.push_back(nullptr);
    impl_->connect(impl_->peers.size() - 1);
}

bool Link::ready(std::uint32_t zone) const {
    return impl_->ready.contains(zone);
}

std::optional<std::pair<std::string, std::uint16_t>>
Link::client_address(std::uint32_t zone) const {
    for (const LinkPeer &peer : impl_->peers) {
        if (peer.zone == zone) {
            return std::pair{peer.client_host, peer.client_port};
        }
    }
    return std::nullopt;
}

bool Link::send(std::uint32_t zone, std::uint64_t ticket,
                std::span<const std::uint8_t> state) {
    const auto found = impl_->ready.find(zone);
    if (found == impl_->ready.end() || state.empty() ||
        state.size() > max_state || ticket == 0) {
        return false;
    }
    encode(Handoff{ticket, zone,
                   std::vector<std::uint8_t>(state.begin(), state.end())},
           impl_->bytes);
    impl_->send(found->second);
    return true;
}

void Link::poll() { impl_->poll(); }
std::uint64_t Link::refused() const { return impl_->refused; }

} // namespace forgeexten::server
