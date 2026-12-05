#include "client/client.hpp"

#include "content/fingerprint.hpp"
#include "net/delta.hpp"

#include <enet/enet.h>
#include <spdlog/spdlog.h>

#include <stdexcept>

namespace forgeexten::client {

using namespace forgeexten::net;

namespace {

constexpr enet_uint8 reliable_channel = 0;
constexpr enet_uint8 snapshot_channel = 1;
constexpr int max_events_per_poll = 1024;

} // namespace

struct Client::Impl {
    ENetHost *host = nullptr;
    ENetPeer *peer = nullptr;
    State state = State::connecting;
    std::optional<Refusal> refusal;
    std::uint32_t self = 0;
    std::uint32_t fingerprint_ = 0;
    DeltaReceiver receiver;
    HudValues hud;
    std::vector<content::Message> messages; // of the content
    std::vector<News> news;                 // of the last poll()
    std::optional<std::size_t> hud_fields;  // of the content, if it has a hud
    // what makes a layer of scenery, from the content, and those told of
    std::vector<content::SceneryType> types;
    std::vector<std::vector<content::SceneryLayer>> layers; // per scene
    std::vector<runtime::Scenery> scenery;
    std::uint64_t ticket = 0; // from a redirect, until the new server answers
    std::uint32_t hops = 0;
    std::vector<std::uint8_t> bytes;

    ~Impl() {
        if (peer != nullptr && peer->state != ENET_PEER_STATE_DISCONNECTED) {
            enet_peer_disconnect_now(peer, 0);
        }
        if (host != nullptr) {
            enet_host_destroy(host);
        }
        enet_deinitialize();
    }

    void send(enet_uint8 channel, enet_uint32 flags) {
        ENetPacket *packet =
            enet_packet_create(bytes.data(), bytes.size(), flags);
        if (packet != nullptr && enet_peer_send(peer, channel, packet) < 0) {
            enet_packet_destroy(packet);
        }
    }

    runtime::Scenery *find_layer(std::uint16_t scene, std::uint16_t index) {
        for (runtime::Scenery &layer : scenery) {
            if (layer.scene() == scene && layer.index() == index) {
                return &layer;
            }
        }
        return nullptr;
    }

    void on_scenery(std::span<const std::uint8_t> message) {
        Layer told;
        Chunk chunk;
        Cells cells;
        if (decode(message, cells)) {
            runtime::Scenery *layer = find_layer(cells.scene, cells.index);
            if (layer != nullptr && cells.chunk < layer->chunks()) {
                for (std::uint8_t i = 0; i < cells.count; ++i) {
                    layer->apply_change(cells.chunk, cells.changes[i]);
                }
            }
        } else if (decode(message, told)) {
            if (told.scene < layers.size() &&
                told.index < layers[told.scene].size() &&
                find_layer(told.scene, told.index) == nullptr) {
                const content::SceneryLayer &made =
                    layers[told.scene][told.index];
                scenery.emplace_back(types[made.type], made, told.scene,
                                     told.index);
            }
        } else if (decode(message, chunk)) {
            runtime::Scenery *layer = find_layer(chunk.scene, chunk.index);
            if (layer != nullptr && chunk.chunk < layer->chunks()) {
                layer->write_chunk(chunk.chunk, chunk.bits);
            }
        }
    }

    void on_receive(std::span<const std::uint8_t> message) {
        Welcome welcome;
        Refusal reason;
        Redirect redirect;
        switch (kind_of(message).value_or(Kind::hello)) {
        case Kind::redirect:
            // the server we are in hands us to another: go there with the
            // ticket
            if (state == State::joined && decode(message, redirect)) {
                ENetAddress address;
                enet_peer_disconnect_now(peer, 0);
                if (enet_address_set_host(&address, redirect.host.c_str()) !=
                    0) {
                    state = State::lost;
                    break;
                }
                address.port = redirect.port;
                peer = enet_host_connect(host, &address, 2, 0);
                if (peer == nullptr) {
                    state = State::lost;
                    break;
                }
                ticket = redirect.ticket;
                state = State::connecting;
                receiver = DeltaReceiver(); // another world, another ticks
                scenery.clear();
                hud = {};
                ++hops;
            }
            break;
        case Kind::welcome:
            if (state == State::connecting && decode(message, welcome)) {
                self = welcome.id;
                ticket = 0;
                state = State::joined;
            }
            break;
        case Kind::refuse:
            if (state == State::connecting && decode(message, reason)) {
                refusal = reason;
                state = State::refused;
            }
            break;
        case Kind::hud:
            if (state == State::joined) {
                // a message that does not fit leaves what was there
                decode(message, hud);
            }
            break;
        case Kind::news: {
            News told;
            if (state != State::joined || news.size() == news.capacity() ||
                !decode(message, told) || told.message >= messages.size()) {
                break;
            }
            // as many values as that message has fields for that type
            const content::Message &said = messages[told.message];
            if (told.type < said.refs.size() &&
                said.refs[told.type].size() == told.count &&
                said.texts.size() == std::size_t{told.count} + 1) {
                news.push_back(told);
            }
            break;
        }
        case Kind::layer:
        case Kind::chunk:
        case Kind::cells:
            if (state == State::joined) {
                on_scenery(message);
            }
            break;
        case Kind::snapshot:
        case Kind::delta:
            if (state == State::joined) {
                // older news that arrives late, and a delta of a snapshot that
                // was never had, are left out; the rest is answered with the
                // tick that the server may now count on
                if (const auto tick = receiver.receive(message)) {
                    encode(Ack{*tick}, bytes);
                    send(snapshot_channel, 0);
                }
            }
            break;
        default:
            break;
        }
    }

    void poll() {
        ENetEvent event;
        for (int i = 0;
             i < max_events_per_poll && enet_host_service(host, &event, 0) > 0;
             ++i) {
            switch (event.type) {
            case ENET_EVENT_TYPE_CONNECT:
                encode(Hello{protocol_version, fingerprint_, ticket}, bytes);
                send(reliable_channel, ENET_PACKET_FLAG_RELIABLE);
                break;
            case ENET_EVENT_TYPE_RECEIVE:
                on_receive({event.packet->data, event.packet->dataLength});
                enet_packet_destroy(event.packet);
                break;
            case ENET_EVENT_TYPE_DISCONNECT:
                if (state != State::refused) {
                    state = State::lost;
                }
                break;
            case ENET_EVENT_TYPE_NONE:
                break;
            }
        }
    }
};

Client::Client(const content::Content &content, const std::string &host,
               std::uint16_t port)
    : impl_(std::make_unique<Impl>()) {
    if (enet_initialize() != 0) {
        throw std::runtime_error("ENet did not start");
    }
    Impl &impl = *impl_;
    impl.fingerprint_ = content::fingerprint(content);
    impl.types = content.scenery;
    impl.messages = content.messages;
    impl.news.reserve(64);
    if (content.hud) {
        std::size_t fields = 0;
        for (const content::Sentence &line : content.hud->lines) {
            fields += line.refs[content.hud->entity].size();
        }
        impl.hud_fields = fields;
    }
    std::size_t layers = 0;
    for (const content::Scene &scene : content.scenes) {
        impl.layers.push_back(scene.scenery);
        layers += scene.scenery.size();
    }
    impl.scenery.reserve(layers);
    ENetAddress address;
    if (enet_address_set_host(&address, host.c_str()) != 0) {
        throw std::runtime_error("cannot find the host '" + host + "'");
    }
    address.port = port;
    impl.host = enet_host_create(nullptr, 1, 2, 0, 0);
    if (impl.host == nullptr) {
        throw std::runtime_error("cannot make a client");
    }
    impl.peer = enet_host_connect(impl.host, &address, 2, 0);
    if (impl.peer == nullptr) {
        throw std::runtime_error("cannot connect");
    }
    impl.bytes.reserve(1 + 8 + 1 + max_pieces * 20);
}

Client::~Client() = default;

Client::State Client::state() const { return impl_->state; }
std::optional<Refusal> Client::refusal() const { return impl_->refusal; }
std::uint32_t Client::self() const { return impl_->self; }
std::uint32_t Client::hops() const { return impl_->hops; }
const std::vector<runtime::Scenery> &Client::scenery() const {
    return impl_->scenery;
}
const Snapshot &Client::snapshot() const { return impl_->receiver.state(); }
std::span<const News> Client::news() const { return impl_->news; }
const DeltaReceiver &Client::received() const { return impl_->receiver; }
std::optional<std::span<const float>> Client::hud() const {
    const Impl &impl = *impl_;
    if (!impl.hud_fields || impl.state != State::joined ||
        impl.hud.count != *impl.hud_fields) {
        return std::nullopt;
    }
    return std::span<const float>(impl.hud.values.data(), impl.hud.count);
}
void Client::poll() {
    impl_->news.clear();
    impl_->poll();
}

bool Client::press(content::Key key, bool down) {
    if (impl_->state != State::joined) {
        return false;
    }
    encode(KeyEvent{key, down}, impl_->bytes);
    impl_->send(reliable_channel, ENET_PACKET_FLAG_RELIABLE);
    return true;
}

} // namespace forgeexten::client
