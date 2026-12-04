#pragma once

// What a server and its clients say to each other (ADR 0033). No sockets here:
// bytes in, bytes out, every number checked.

#include "content/content.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace forgeexten::net {

constexpr std::uint8_t protocol_version = 6;

// The most things one snapshot tells about, so that it fits in one packet.
constexpr std::size_t max_pieces = 64;

enum class Kind : std::uint8_t {
    hello = 1,    // client to server, first
    welcome = 2,  // server to client, answers hello
    refuse = 3,   // server to client, answers hello
    key = 4,      // client to server
    snapshot = 5, // server to client: everything near
    delta = 6,    // server to client: what changed since a snapshot of ours
    ack = 7,      // client to server: the newest snapshot it has
    redirect = 8, // server to client: go on in another process
    // between servers
    link_hello = 9,  // who I am, and the key
    handoff = 10,    // a player's entity is coming to you
    handoff_ok = 11, // yes, it can come
    handoff_no = 12, // no
    // server to client, about the scenery
    layer = 13, // there is such a layer, as its seed makes it
    chunk = 14, // and these cells of it are now like this
    cells = 15, // or only these few cells changed
    hud = 16,   // server to client: what the hud shows now
    news = 17,  // server to client: something to say happened
};

enum class Refusal : std::uint8_t {
    wrong_version = 1,
    wrong_content = 2,
    full = 3,
    bad_ticket = 4, // no player is expected with that ticket
    no_entry = 5,   // players start in another zone
};

struct Hello {
    std::uint8_t version = protocol_version;
    std::uint32_t content = 0; // content::fingerprint()
    // From a redirect: the player that the server was told to expect. 0: a new
    // player, who starts in the entry zone.
    std::uint64_t ticket = 0;
};

// Go on in another process: connect to `host`:`port` and say hello with the
// ticket. The host is text of at most max_host bytes.
constexpr std::size_t max_host = 64;
struct Redirect {
    std::uint64_t ticket = 0;
    std::uint16_t port = 0;
    std::string host;
};

// The first thing one server says to another. `key` is the secret that the
// servers of one world share; `zone` is the index of the sender's zone.
struct LinkHello {
    std::uint8_t version = protocol_version;
    std::uint32_t content = 0;
    std::uint64_t key = 0;
    std::uint32_t zone = 0;
};

// A player's entity (`state` is Game::export_entity) is coming to `zone`.
constexpr std::size_t max_state = 2048;
struct Handoff {
    std::uint64_t ticket = 0;
    std::uint32_t zone = 0; // the zone it goes to
    std::vector<std::uint8_t> state;
};

// The answer, with the same ticket, to a handoff.
struct HandoffAnswer {
    std::uint64_t ticket = 0;
    bool accepted = false;
};

struct Welcome {
    std::uint32_t id = 0; // the entity of the player, as engine:self has it
    std::uint64_t tick = 0;
};

struct KeyEvent {
    content::Key key;
    bool down;
};

// One entity as a client needs to draw it.
struct Piece {
    std::uint32_t id = 0;
    std::uint16_t type = 0;  // index into Content::entities
    std::uint16_t state = 0; // of its machine
    std::array<float, 3> position{};
};

struct Snapshot {
    std::uint64_t tick = 0;
    std::vector<Piece> pieces; // at most max_pieces
};

// What changed since the snapshot of tick `baseline`, which the client has: the
// pieces that are new or different, and the ids of those that are gone.
struct Delta {
    std::uint64_t tick = 0;
    std::uint64_t baseline = 0;
    std::vector<Piece> changed;         // at most max_pieces
    std::vector<std::uint32_t> removed; // at most max_pieces
};

// A layer of scenery is in the world: the layer `index` of the scene `scene`.
// The client makes it from its content.
struct Layer {
    std::uint16_t scene = 0;
    std::uint16_t index = 0;
};

// The cells of one chunk of a layer, all of them, so that it can be told again.
struct Chunk {
    std::uint16_t scene = 0;
    std::uint16_t index = 0;
    std::uint32_t chunk = 0;
    content::ChunkBits bits{};
};

// The few cells of a chunk that changed since the client was last told of it,
// as Scenery::changes_since() gives them: 1 to content::chunk_changes.
struct Cells {
    std::uint16_t scene = 0;
    std::uint16_t index = 0;
    std::uint32_t chunk = 0;
    std::uint8_t count = 0;
    content::ChunkChanges changes{};
};

// The values that the hud of the content shows, one for each field of its
// lines, in order. None: there is nothing to show.
struct HudValues {
    std::uint8_t count = 0;
    std::array<float, content::max_hud_values> values{};
};

// An entity of `type` emitted an event that has the message `message` of the
// content, at `tick`, with the values its fields had.
struct News {
    std::uint16_t message = 0; // index into Content::messages
    std::uint16_t type = 0;    // index into Content::entities
    std::uint64_t tick = 0;
    std::uint8_t count = 0;
    std::array<float, content::max_message_fields> values{};
};

// The newest snapshot or delta that the client could use, by its tick.
struct Ack {
    std::uint64_t tick = 0;
};

// The kind of a message, if its first byte names one.
std::optional<Kind> kind_of(std::span<const std::uint8_t> bytes);

// Each encoder replaces `out`. Each decoder says false for a message of another
// kind, of the wrong size, or with a number out of its range, and then leaves
// `out` as it was.
void encode(const Hello &message, std::vector<std::uint8_t> &out);
void encode(const Welcome &message, std::vector<std::uint8_t> &out);
void encode(Refusal reason, std::vector<std::uint8_t> &out);
void encode(const KeyEvent &message, std::vector<std::uint8_t> &out);
void encode(const Snapshot &message, std::vector<std::uint8_t> &out);
void encode(const Redirect &message, std::vector<std::uint8_t> &out);
void encode(const LinkHello &message, std::vector<std::uint8_t> &out);
void encode(const Handoff &message, std::vector<std::uint8_t> &out);
void encode(const HandoffAnswer &message, std::vector<std::uint8_t> &out);
void encode(const Delta &message, std::vector<std::uint8_t> &out);
void encode(const Ack &message, std::vector<std::uint8_t> &out);
void encode(const Layer &message, std::vector<std::uint8_t> &out);
void encode(const Chunk &message, std::vector<std::uint8_t> &out);
void encode(const Cells &message, std::vector<std::uint8_t> &out);
void encode(const HudValues &message, std::vector<std::uint8_t> &out);
void encode(const News &message, std::vector<std::uint8_t> &out);

bool decode(std::span<const std::uint8_t> bytes, Hello &out);
bool decode(std::span<const std::uint8_t> bytes, Welcome &out);
bool decode(std::span<const std::uint8_t> bytes, Refusal &out);
bool decode(std::span<const std::uint8_t> bytes, KeyEvent &out);
// `out.pieces` keeps its capacity: reserve max_pieces and nothing allocates.
bool decode(std::span<const std::uint8_t> bytes, Snapshot &out);
bool decode(std::span<const std::uint8_t> bytes, Redirect &out);
bool decode(std::span<const std::uint8_t> bytes, LinkHello &out);
bool decode(std::span<const std::uint8_t> bytes, Handoff &out);
// Answers are of kind handoff_ok or handoff_no.
bool decode(std::span<const std::uint8_t> bytes, HandoffAnswer &out);
bool decode(std::span<const std::uint8_t> bytes, Delta &out);
bool decode(std::span<const std::uint8_t> bytes, Ack &out);
bool decode(std::span<const std::uint8_t> bytes, Layer &out);
bool decode(std::span<const std::uint8_t> bytes, Chunk &out);
bool decode(std::span<const std::uint8_t> bytes, Cells &out);
bool decode(std::span<const std::uint8_t> bytes, HudValues &out);
bool decode(std::span<const std::uint8_t> bytes, News &out);

} // namespace forgeexten::net
