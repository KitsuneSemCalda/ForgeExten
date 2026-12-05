#include "server/server.hpp"
#include "runtime/sentence.hpp"

#include "content/fingerprint.hpp"
#include "net/delta.hpp"
#include "server/interest.hpp"

#include <enet/enet.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <optional>
#include <random>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace forgeexten::server {

using namespace forgeexten::net;

namespace {

constexpr enet_uint8 reliable_channel = 0;
constexpr enet_uint8 snapshot_channel = 1;
constexpr int max_events_per_poll = 1024;
// ENet drops a connection it has no place for, without a word. A few more
// places than players let the server say that it is full.
constexpr std::size_t spare_places = 8;
constexpr std::size_t max_places = 4095; // ENet's limit
// Of the scenery: how many changed chunks near a player are remembered as told,
// how many are sent in one turn, and how many are looked at for it.
constexpr std::size_t chunks_remembered = 256;
constexpr int chunks_a_turn = 8;
constexpr int chunks_looked_at = 4096;
// Of messages: how many are kept for the players' turns, and how many a player
// is told in one turn.
constexpr std::size_t news_kept = 4096;
constexpr int news_a_turn = 8;
// A peer that has not said hello by then is a stranger holding a place.
constexpr enet_uint32 hello_timeout_ms = 5000;

// What the system keeps for arriving datagrams, in the terms of SO_RCVBUF. ENet
// can set it but not read it. 0 when it cannot be read.
std::size_t receive_buffer_of(ENetSocket socket) {
    int bytes = 0;
#ifdef _WIN32
    int size = sizeof bytes;
    const int failed = getsockopt(socket, SOL_SOCKET, SO_RCVBUF,
                                  reinterpret_cast<char *>(&bytes), &size);
#else
    socklen_t size = sizeof bytes;
    const int failed = getsockopt(socket, SOL_SOCKET, SO_RCVBUF, &bytes, &size);
#endif
#ifdef __linux__
    bytes /= 2; // Linux keeps, and reports, twice what was asked
#endif
    return failed == 0 && bytes > 0 ? static_cast<std::size_t>(bytes) : 0;
}

} // namespace

struct Server::Impl {
    struct Player {
        bool joined = false;
        bool used = false;
        ecs::Entity entity{};
        enet_uint32 since = 0; // when the peer connected
        DeltaSender sender;
        // while its entity is on the way to another zone: the ticket, and the
        // zone it goes to
        std::uint64_t leaving = 0;
        std::uint32_t destination = 0;
        // the scenery it was told of: the layers so far, and the versions of
        // changed chunks, the oldest overwritten first
        struct Seen {
            std::uint32_t layer, chunk, version;
        };
        std::size_t layers = 0;
        std::vector<Seen> seen;
        std::size_t oldest = 0;
        // the hud it was last told, as shown; nothing before the first
        std::optional<std::uint8_t> hud_count;
        std::array<float, content::max_hud_values> hud_shown{};
        // how far in the news it was told, or passed over
        std::uint64_t heard = 0;
    };

    // A player that another process handed over and is to come: its entity.
    struct Expected {
        std::vector<std::uint8_t> state;
        enet_uint32 since = 0;
    };
    // how long the process waits for a player that is on the way
    static constexpr enet_uint32 ticket_ms = 10000;
    static constexpr std::size_t max_expected = 1024;

    runtime::Game &game;
    ServerOptions options;
    ENetHost *host = nullptr;
    std::uint16_t port = 0;
    std::uint32_t fingerprint_ = 0;
    std::vector<Player> players; // by the id of the peer
    std::optional<ecs::Entity> shared_hud;
    // what there was to say, the oldest overwritten first
    struct Item {
        News message;
        bool placed = false;
        float x = 0.0f, z = 0.0f;
    };
    std::vector<Item> news; // empty when the content has no message
    std::uint64_t news_seen = 0;
    // per event, its message, if it has one that says something
    std::vector<std::optional<std::uint16_t>> says;
    std::size_t joined = 0;
    std::uint64_t malformed = 0;
    Server::Stats stats;
    unsigned ticks_since = 0;

    std::vector<std::uint8_t> bytes;
    std::vector<runtime::EntityView> views;
    std::vector<std::uint32_t> slot_of; // per entity index: its place in views
    Interest interest;
    Snapshot snapshot;
    std::unique_ptr<Link> link;
    std::uint32_t zone = 0;
    std::unordered_map<std::uint64_t, Expected> expected; // by ticket
    std::unordered_map<std::uint32_t, std::size_t> owner; // entity -> peer
    std::random_device entropy; // the operating system's, for the tickets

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
        if (hello.ticket != 0) {
            const auto found = expected.find(hello.ticket);
            if (!link || found == expected.end()) {
                return refuse(peer, Refusal::bad_ticket);
            }
            const auto made = game.import_entity(found->second.state);
            expected.erase(found);
            if (!made) {
                spdlog::warn(
                    "a player came with an entity that cannot be made: {}",
                    made.error());
                return refuse(peer, Refusal::bad_ticket);
            }
            player.entity = *made;
            ++stats.handed_in;
            // the content says where the player stands, in the new zone
            if (const auto arrive = game.content().zones[zone].arrive) {
                game.send(*arrive, player.entity);
            }
        } else {
            // players start in the first zone
            if (link && zone != 0) {
                return refuse(peer, Refusal::no_entry);
            }
            player.entity = game.spawn(game.content().controls->entity);
        }
        player.joined = true;
        owner[player.entity.index] = peer->incomingPeerID;
        ++joined;
        player.sender.reset();
        player.layers = 0;
        player.seen.clear();
        player.oldest = 0;
        player.hud_count.reset();
        player.heard = news_seen; // not what happened before it came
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
            owner.erase(player.entity.index);
            // the entity may be gone already: the world has the last word
            if (game.world().destroy(player.entity)) {
                spdlog::info("player {} left", player.entity.index);
            }
            --joined;
        }
        player = {};
    }

    // The entity of a player that emitted an exit of the zone goes to the
    // process of the zone it leads to, which is asked first; the player is told
    // where to go when that process says yes.
    void look_for_exits() {
        const content::Zone &here = game.content().zones[zone];
        for (const runtime::EmittedEvent &emitted : game.emitted()) {
            const auto exit = std::ranges::find(
                here.exits, emitted.event,
                &std::pair<content::EventId, std::size_t>::first);
            const auto who = owner.find(emitted.entity.index);
            if (exit == here.exits.end() || who == owner.end()) {
                continue;
            }
            Player &player = players[who->second];
            if (!player.joined || player.leaving != 0 ||
                player.entity != emitted.entity) {
                continue;
            }
            const auto destination = static_cast<std::uint32_t>(exit->second);
            // 64 bits from the system: a player is let in on this alone
            std::uint64_t ticket = 0;
            while (ticket == 0) {
                ticket = (std::uint64_t{entropy()} << 32) | entropy();
            }
            const std::vector<std::uint8_t> state =
                game.export_entity(player.entity);
            if (!link->send(destination, ticket, state)) {
                spdlog::warn("player {} cannot go to {}: not there",
                             player.entity.index,
                             game.content().zones[destination].name);
                continue;
            }
            player.leaving = ticket;
            player.destination = destination;
        }
    }

    // What the process we handed an entity to said.
    void on_result(std::uint64_t ticket, bool accepted) {
        for (std::size_t p = 0; p < players.size(); ++p) {
            Player &player = players[p];
            if (!player.joined || player.leaving != ticket) {
                continue;
            }
            const auto address = link->client_address(player.destination);
            if (!accepted || !address) {
                player.leaving = 0; // it stays where it is
                return;
            }
            encode(Redirect{ticket, address->second, address->first}, bytes);
            send(&host->peers[p], reliable_channel, ENET_PACKET_FLAG_RELIABLE);
            // the entity is on the other side now, and nowhere here
            owner.erase(player.entity.index);
            game.world().destroy(player.entity).value();
            spdlog::info("player {} went to {}", player.entity.index,
                         game.content().zones[player.destination].name);
            player.joined = false;
            player.leaving = 0;
            --joined;
            ++stats.handed_out;
            enet_peer_disconnect_later(&host->peers[p], 0);
            return;
        }
    }

    // Another process hands us an entity: it waits for its player.
    bool on_handoff(std::uint64_t ticket, std::span<const std::uint8_t> state) {
        if (expected.size() >= max_expected || expected.contains(ticket)) {
            return false;
        }
        expected[ticket] = {{state.begin(), state.end()}, enet_time_get()};
        return true;
    }

    void poll() {
        if (link) {
            link->poll();
        }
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
        // a hud about a type that players do not have is about one entity
        shared_hud = hud_is_own() ? std::nullopt : game.hud_entity();
    }

    // Keeps what the last tick has to say, for the turns of the players.
    void gather_news() {
        if (news.empty()) {
            return;
        }
        for (const runtime::EmittedEvent &event : game.emitted()) {
            const auto message = says[event.event];
            if (!message) {
                continue;
            }
            Item &item = news[news_seen++ % news.size()];
            item.message.message = *message;
            item.message.type = static_cast<std::uint16_t>(event.type);
            item.message.tick = game.now() - 1; // the tick that ran
            item.message.count = static_cast<std::uint8_t>(
                game.content().messages[*message].refs[event.type].size());
            item.message.values = event.fields;
            item.placed = event.placed;
            item.x = event.position[0];
            item.z = event.position[2];
        }
    }

    // What there is to say, since its last turn, to the player of peer `p`:
    // what happened near `at`, and what happened nowhere. Past the most for a
    // turn, the rest is passed over.
    void tell_news(std::size_t p,
                   const std::optional<std::array<float, 3>> &at) {
        Player &player = players[p];
        std::uint64_t from = player.heard;
        if (news_seen - from > news.size()) {
            from = news_seen - news.size();
        }
        const float reach = options.interest_radius * options.interest_radius;
        int sent = 0;
        for (; from != news_seen && sent < news_a_turn; ++from) {
            const Item &item = news[from % news.size()];
            if (item.placed) {
                if (!at) {
                    continue;
                }
                const float x = item.x - (*at)[0];
                const float z = item.z - (*at)[2];
                if (!(x * x + z * z <= reach)) {
                    continue;
                }
            }
            encode(item.message, bytes);
            ++stats.news;
            send(&host->peers[p], reliable_channel, ENET_PACKET_FLAG_RELIABLE);
            ++sent;
        }
        player.heard = news_seen;
    }

    // Whether the hud of the content is about the entity of each player.
    bool hud_is_own() const {
        const content::Content &content = game.content();
        return content.hud && content.controls &&
               content.hud->entity == content.controls->entity;
    }

    // What the hud shows, told to the player of peer `p` when what can be seen
    // in it is not what it was last told.
    void tell_hud(std::size_t p) {
        const content::Content &content = game.content();
        if (!content.hud) {
            return;
        }
        Player &player = players[p];
        const std::optional<ecs::Entity> about =
            hud_is_own() ? std::optional(player.entity) : shared_hud;
        HudValues message;
        std::array<float, content::max_hud_values> shown{};
        if (about && game.world().alive(*about)) {
            for (const content::Sentence &line : content.hud->lines) {
                const auto &refs = line.refs[content.hud->entity];
                for (std::size_t i = 0; i < refs.size(); ++i) {
                    const float value = game.world().value(
                        *about, refs[i].component, refs[i].field);
                    shown[message.count] =
                        runtime::shown_value(content, line, i, refs[i], value);
                    message.values[message.count++] = value;
                }
            }
        }
        // bits, so that what is not a number is the same as itself
        const auto same = [](float a, float b) {
            return std::bit_cast<std::uint32_t>(a) ==
                   std::bit_cast<std::uint32_t>(b);
        };
        if (player.hud_count == message.count &&
            std::equal(shown.begin(), shown.begin() + message.count,
                       player.hud_shown.begin(), same)) {
            return;
        }
        player.hud_count = message.count;
        player.hud_shown = shown;
        encode(message, bytes);
        ++stats.huds;
        send(&host->peers[p], reliable_channel, ENET_PACKET_FLAG_RELIABLE);
    }

    // The layers that the player does not know of, and the changed chunks near
    // it that it was not told of as they are now. Both go the reliable way.
    void tell_scenery(std::size_t p, const std::array<float, 3> &at) {
        Player &player = players[p];
        const std::vector<runtime::Scenery> &layers = game.scenery();
        for (; player.layers < layers.size(); ++player.layers) {
            const runtime::Scenery &layer = layers[player.layers];
            encode(Layer{static_cast<std::uint16_t>(layer.scene()),
                         static_cast<std::uint16_t>(layer.index())},
                   bytes);
            send(&host->peers[p], reliable_channel, ENET_PACKET_FLAG_RELIABLE);
        }
        int to_send = chunks_a_turn;
        int to_look = chunks_looked_at;
        for (std::uint32_t l = 0; l < layers.size(); ++l) {
            const runtime::Scenery &layer = layers[l];
            const float size = layer.cell_size() * content::chunk_side;
            const std::uint32_t columns = layer.chunk_columns();
            const std::uint32_t rows = layer.chunks() / columns;
            // the first and the last chunk along one side that are near
            const auto span = [&](float from, std::uint32_t count) {
                const float first =
                    std::floor((from - options.interest_radius) / size);
                const float last =
                    std::floor((from + options.interest_radius) / size);
                const float top = static_cast<float>(count - 1);
                if (!(last >= 0.0f && first <= top)) {
                    return std::pair<std::uint32_t, std::uint32_t>{1, 0};
                }
                return std::pair{
                    static_cast<std::uint32_t>(std::max(first, 0.0f)),
                    static_cast<std::uint32_t>(std::min(last, top))};
            };
            const auto [left, right] = span(at[0] - layer.layer().x, columns);
            const auto [near, far] = span(at[2] - layer.layer().z, rows);
            for (std::uint32_t row = near; row <= far; ++row) {
                for (std::uint32_t column = left; column <= right; ++column) {
                    if (to_send == 0 || to_look-- == 0) {
                        return; // the rest goes at the next turn
                    }
                    const std::uint32_t chunk = row * columns + column;
                    const std::uint32_t version = layer.version(chunk);
                    if (version == 0) {
                        continue;
                    }
                    const auto found = std::ranges::find_if(
                        player.seen, [&](const Player::Seen &one) {
                            return one.layer == l && one.chunk == chunk;
                        });
                    // what it was told before, if it was
                    std::optional<std::uint32_t> since;
                    if (found != player.seen.end()) {
                        if (found->version == version) {
                            continue;
                        }
                        since = found->version;
                        found->version = version;
                    } else if (player.seen.size() < chunks_remembered) {
                        player.seen.push_back({l, chunk, version});
                    } else {
                        player.seen[player.oldest] = {l, chunk, version};
                        player.oldest = (player.oldest + 1) % chunks_remembered;
                    }
                    tell_chunk(layer, chunk, since);
                    stats.chunk_bytes += bytes.size();
                    send(&host->peers[p], reliable_channel,
                         ENET_PACKET_FLAG_RELIABLE);
                    ++stats.chunks;
                    --to_send;
                }
            }
        }
    }

    // Writes to `bytes` what changed in a chunk since the version `since`, or
    // all of it: to one that never heard of it, or that missed too much.
    void tell_chunk(const runtime::Scenery &layer, std::uint32_t chunk,
                    std::optional<std::uint32_t> since) {
        const auto scene = static_cast<std::uint16_t>(layer.scene());
        const auto index = static_cast<std::uint16_t>(layer.index());
        if (since) {
            Cells cells{scene, index, chunk, 0, {}};
            cells.count = static_cast<std::uint8_t>(
                layer.changes_since(chunk, *since, cells.changes));
            if (cells.count > 0) {
                encode(cells, bytes);
                return;
            }
        }
        Chunk whole{scene, index, chunk, {}};
        layer.read_chunk(chunk, whole.bits);
        encode(whole, bytes);
    }

    // What was seen at the last look() is told to the player of peer `p`. A
    // thing that has gone since is still in it: the next one will not have it.
    void tell(std::size_t p) {
        Player &player = players[p];
        if (player.joined) {
            tell_hud(p); // even if its entity is gone
            if (player.heard != news_seen) {
                std::optional<std::array<float, 3>> at;
                if (player.entity.index < slot_of.size() &&
                    slot_of[player.entity.index] != 0xffffffffu &&
                    views[slot_of[player.entity.index]].entity ==
                        player.entity) {
                    at = views[slot_of[player.entity.index]].position;
                }
                tell_news(p, at);
            }
        }
        if (!player.joined || player.entity.index >= slot_of.size() ||
            slot_of[player.entity.index] == 0xffffffffu) {
            return;
        }
        const std::uint32_t slot = slot_of[player.entity.index];
        // the look was before this player came, if its index was someone's
        if (views[slot].entity != player.entity) {
            return;
        }
        if (!game.scenery().empty() && views[slot].position) {
            tell_scenery(p, *views[slot].position);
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
        if (link) {
            for (auto it = expected.begin(); it != expected.end();) {
                it = now - it->second.since > ticket_ms ? expected.erase(it)
                                                        : std::next(it);
            }
            look_for_exits();
        }
        gather_news();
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
    if (options.receive_buffer > max_receive_buffer) {
        throw std::runtime_error("receive_buffer must be at most " +
                                 std::to_string(max_receive_buffer) + " bytes");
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
    if (options.receive_buffer != 0) {
        enet_socket_set_option(impl.host->socket, ENET_SOCKOPT_RCVBUF,
                               static_cast<int>(options.receive_buffer));
        const std::size_t given = receive_buffer_of(impl.host->socket);
        if (given < options.receive_buffer) {
            spdlog::warn("the system gave {} bytes of receive buffer, not {}: "
                         "with many players messages are lost",
                         given, options.receive_buffer);
        }
    }
    ENetAddress bound;
    if (enet_socket_get_address(impl.host->socket, &bound) != 0) {
        throw std::runtime_error("cannot read the port that was taken");
    }
    impl.port = bound.port;
    impl.players.resize(places);
    const content::Content &content = game.content();
    impl.says.resize(content.events.size());
    for (std::size_t m = 0; m < content.messages.size(); ++m) {
        const content::Message &message = content.messages[m];
        // an empty line hides the event
        if (!message.fields.empty() || !message.texts.front().empty()) {
            impl.says[message.event] = static_cast<std::uint16_t>(m);
            impl.news.resize(news_kept);
        }
    }
    if (!game.content().scenery.empty()) {
        for (auto &player : impl.players) {
            player.seen.reserve(chunks_remembered);
        }
    }
    impl.views.reserve(game.world().capacity());
    impl.snapshot.pieces.reserve(max_pieces);
    impl.bytes.reserve(1 + 8 + 1 + max_pieces * 20);
    if (options.zone) {
        const auto &zones = game.content().zones;
        if (options.zone->zone >= zones.size()) {
            throw std::runtime_error("this process has no such zone");
        }
        impl.zone = options.zone->zone;
        LinkOptions link;
        link.port = options.zone->link_port;
        link.any = options.zone->link_any;
        link.key = options.zone->key;
        link.zone = impl.zone;
        link.content = impl.fingerprint_;
        Impl *self = &impl;
        impl.link = std::make_unique<Link>(
            link,
            [self](std::uint64_t ticket, std::span<const std::uint8_t> state) {
                return self->on_handoff(ticket, state);
            },
            [self](std::uint64_t ticket, bool accepted) {
                self->on_result(ticket, accepted);
            });
        for (const LinkPeer &peer : options.zone->peers) {
            impl.link->add_peer(peer);
        }
    }
    spdlog::info("server on port {}", impl.port);
}

Server::~Server() = default;

std::uint16_t Server::link_port() const {
    return impl_->link ? impl_->link->port() : 0;
}
void Server::add_peer(const LinkPeer &peer) {
    if (impl_->link) {
        impl_->link->add_peer(peer);
    }
}
bool Server::linked(std::uint32_t zone) const {
    return impl_->link && impl_->link->ready(zone);
}

std::uint16_t Server::port() const { return impl_->port; }
std::size_t Server::players() const { return impl_->joined; }
std::size_t Server::receive_buffer() const {
    return receive_buffer_of(impl_->host->socket);
}
std::uint64_t Server::malformed() const { return impl_->malformed; }
Server::Stats Server::stats() const { return impl_->stats; }
void Server::poll() { impl_->poll(); }
void Server::after_tick() { impl_->after_tick(); }

} // namespace forgeexten::server
