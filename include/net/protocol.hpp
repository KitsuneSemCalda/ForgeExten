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

constexpr std::uint8_t protocol_version = 1;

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
};

enum class Refusal : std::uint8_t {
    wrong_version = 1,
    wrong_content = 2,
    full = 3,
};

struct Hello {
    std::uint8_t version = protocol_version;
    std::uint32_t content = 0; // fingerprint()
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
void encode(const Delta &message, std::vector<std::uint8_t> &out);
void encode(const Ack &message, std::vector<std::uint8_t> &out);

bool decode(std::span<const std::uint8_t> bytes, Hello &out);
bool decode(std::span<const std::uint8_t> bytes, Welcome &out);
bool decode(std::span<const std::uint8_t> bytes, Refusal &out);
bool decode(std::span<const std::uint8_t> bytes, KeyEvent &out);
// `out.pieces` keeps its capacity: reserve max_pieces and nothing allocates.
bool decode(std::span<const std::uint8_t> bytes, Snapshot &out);
bool decode(std::span<const std::uint8_t> bytes, Delta &out);
bool decode(std::span<const std::uint8_t> bytes, Ack &out);

// A number that is the same for the same content, so that a client and a
// server that loaded different games refuse each other.
std::uint32_t fingerprint(const content::Content &content);

} // namespace forgeexten::net
