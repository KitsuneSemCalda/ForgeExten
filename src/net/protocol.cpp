#include "net/protocol.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstring>

namespace forgeexten::net {

namespace {

// All numbers go little-endian, whatever the machine.
void put(std::vector<std::uint8_t> &out, std::uint64_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) {
        out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
}

class Reader {
  public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    std::uint64_t get(int count) {
        std::uint64_t value = 0;
        for (int i = 0; i < count; ++i) {
            value |= static_cast<std::uint64_t>(bytes_[at_++]) << (8 * i);
        }
        return value;
    }
    float get_float() {
        return std::bit_cast<float>(static_cast<std::uint32_t>(get(4)));
    }
    std::size_t left() const { return bytes_.size() - at_; }

  private:
    std::span<const std::uint8_t> bytes_;
    std::size_t at_ = 0;
};

// The reader for a message of `kind` with exactly `size` bytes after the kind.
std::optional<Reader> open(std::span<const std::uint8_t> bytes, Kind kind,
                           std::size_t size) {
    if (bytes.size() != 1 + size ||
        bytes[0] != static_cast<std::uint8_t>(kind)) {
        return std::nullopt;
    }
    Reader reader(bytes);
    reader.get(1);
    return reader;
}

constexpr std::size_t piece_size = 4 + 2 + 2 + 12;

// A position that a client could draw: not a number that breaks the camera.
bool usable(float value) {
    return std::isfinite(value) && std::abs(value) < 1.0e6f;
}

} // namespace

std::optional<Kind> kind_of(std::span<const std::uint8_t> bytes) {
    if (bytes.empty() || bytes[0] < 1 ||
        bytes[0] > static_cast<std::uint8_t>(Kind::news)) {
        return std::nullopt;
    }
    return static_cast<Kind>(bytes[0]);
}

void encode(const Hello &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::hello), 1);
    put(out, message.version, 1);
    put(out, message.content, 4);
    put(out, message.ticket, 8);
}

void encode(const Welcome &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::welcome), 1);
    put(out, message.id, 4);
    put(out, message.tick, 8);
}

void encode(Refusal reason, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::refuse), 1);
    put(out, static_cast<std::uint8_t>(reason), 1);
}

void encode(const KeyEvent &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::key), 1);
    put(out, static_cast<std::uint8_t>(message.key), 1);
    put(out, message.down ? 1 : 0, 1);
}

namespace {

// A piece is put in one go: it is most of what a server writes.
template <int Bytes>
std::uint8_t *store(std::uint8_t *to, std::uint64_t value) {
    for (int i = 0; i < Bytes; ++i)
        *to++ = static_cast<std::uint8_t>(value >> (8 * i));
    return to;
}

void put_piece(std::vector<std::uint8_t> &out, const Piece &piece) {
    std::array<std::uint8_t, piece_size> bytes;
    std::uint8_t *to = store<4>(bytes.data(), piece.id);
    to = store<2>(to, piece.type);
    to = store<2>(to, piece.state);
    for (const float axis : piece.position)
        to = store<4>(to, std::bit_cast<std::uint32_t>(axis));
    out.insert(out.end(), bytes.begin(), bytes.end());
}

// False for a position no camera could use.
bool get_piece(Reader &reader, Piece &piece) {
    piece.id = static_cast<std::uint32_t>(reader.get(4));
    piece.type = static_cast<std::uint16_t>(reader.get(2));
    piece.state = static_cast<std::uint16_t>(reader.get(2));
    for (float &axis : piece.position) {
        axis = reader.get_float();
        if (!usable(axis)) {
            return false;
        }
    }
    return true;
}

} // namespace

void encode(const Snapshot &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::snapshot), 1);
    put(out, message.tick, 8);
    const std::size_t count = std::min(message.pieces.size(), max_pieces);
    put(out, count, 1);
    for (std::size_t i = 0; i < count; ++i) {
        put_piece(out, message.pieces[i]);
    }
}

void encode(const Delta &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::delta), 1);
    put(out, message.tick, 8);
    put(out, message.baseline, 8);
    const std::size_t changed = std::min(message.changed.size(), max_pieces);
    const std::size_t removed = std::min(message.removed.size(), max_pieces);
    put(out, changed, 1);
    put(out, removed, 1);
    for (std::size_t i = 0; i < changed; ++i) {
        put_piece(out, message.changed[i]);
    }
    for (std::size_t i = 0; i < removed; ++i) {
        put(out, message.removed[i], 4);
    }
}

void encode(const Ack &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::ack), 1);
    put(out, message.tick, 8);
}

void encode(const Redirect &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::redirect), 1);
    put(out, message.ticket, 8);
    put(out, message.port, 2);
    const std::size_t length = std::min(message.host.size(), max_host);
    put(out, length, 1);
    out.insert(out.end(), message.host.begin(), message.host.begin() + length);
}

bool decode(std::span<const std::uint8_t> bytes, Redirect &out) {
    constexpr std::size_t head = 1 + 8 + 2 + 1;
    if (bytes.size() < head ||
        bytes[0] != static_cast<std::uint8_t>(Kind::redirect)) {
        return false;
    }
    const std::size_t length = bytes[11];
    if (length == 0 || length > max_host || bytes.size() != head + length) {
        return false;
    }
    Reader reader(bytes);
    reader.get(1);
    const std::uint64_t ticket = reader.get(8);
    const auto port = static_cast<std::uint16_t>(reader.get(2));
    reader.get(1);
    std::string host;
    for (std::size_t i = 0; i < length; ++i) {
        const char c = static_cast<char>(reader.get(1));
        // a name or an address: no spaces, controls, or anything that could be
        // taken for more than a host
        const bool good = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == '.' || c == '-' ||
                          c == '_';
        if (!good) {
            return false;
        }
        host.push_back(c);
    }
    if (port == 0 || ticket == 0) {
        return false;
    }
    out.ticket = ticket;
    out.port = port;
    out.host = std::move(host);
    return true;
}

void encode(const LinkHello &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::link_hello), 1);
    put(out, message.version, 1);
    put(out, message.content, 4);
    put(out, message.key, 8);
    put(out, message.zone, 4);
}

bool decode(std::span<const std::uint8_t> bytes, LinkHello &out) {
    auto reader = open(bytes, Kind::link_hello, 17);
    if (!reader) {
        return false;
    }
    out.version = static_cast<std::uint8_t>(reader->get(1));
    out.content = static_cast<std::uint32_t>(reader->get(4));
    out.key = reader->get(8);
    out.zone = static_cast<std::uint32_t>(reader->get(4));
    return true;
}

void encode(const Handoff &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::handoff), 1);
    put(out, message.ticket, 8);
    put(out, message.zone, 4);
    const std::size_t length = std::min(message.state.size(), max_state);
    put(out, length, 2);
    out.insert(out.end(), message.state.begin(),
               message.state.begin() + length);
}

bool decode(std::span<const std::uint8_t> bytes, Handoff &out) {
    constexpr std::size_t head = 1 + 8 + 4 + 2;
    if (bytes.size() < head ||
        bytes[0] != static_cast<std::uint8_t>(Kind::handoff)) {
        return false;
    }
    Reader reader(bytes);
    reader.get(1);
    const std::uint64_t ticket = reader.get(8);
    const auto zone = static_cast<std::uint32_t>(reader.get(4));
    const std::size_t length = reader.get(2);
    if (ticket == 0 || length == 0 || length > max_state ||
        bytes.size() != head + length) {
        return false;
    }
    out.ticket = ticket;
    out.zone = zone;
    out.state.assign(bytes.begin() + head, bytes.end());
    return true;
}

void encode(const HandoffAnswer &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out,
        static_cast<std::uint8_t>(message.accepted ? Kind::handoff_ok
                                                   : Kind::handoff_no),
        1);
    put(out, message.ticket, 8);
}

bool decode(std::span<const std::uint8_t> bytes, HandoffAnswer &out) {
    if (bytes.size() != 9 ||
        (bytes[0] != static_cast<std::uint8_t>(Kind::handoff_ok) &&
         bytes[0] != static_cast<std::uint8_t>(Kind::handoff_no))) {
        return false;
    }
    Reader reader(bytes);
    const auto kind = static_cast<std::uint8_t>(reader.get(1));
    out.accepted = kind == static_cast<std::uint8_t>(Kind::handoff_ok);
    out.ticket = reader.get(8);
    return out.ticket != 0;
}

bool decode(std::span<const std::uint8_t> bytes, Ack &out) {
    auto reader = open(bytes, Kind::ack, 8);
    if (!reader) {
        return false;
    }
    out.tick = reader->get(8);
    return true;
}

bool decode(std::span<const std::uint8_t> bytes, Delta &out) {
    // the kind, two ticks and two counts come first
    constexpr std::size_t head = 1 + 8 + 8 + 1 + 1;
    if (bytes.size() < head ||
        bytes[0] != static_cast<std::uint8_t>(Kind::delta)) {
        return false;
    }
    const std::size_t changed = bytes[17];
    const std::size_t removed = bytes[18];
    if (changed > max_pieces || removed > max_pieces ||
        bytes.size() != head + changed * piece_size + removed * 4) {
        return false;
    }
    Reader reader(bytes);
    reader.get(1);
    const std::uint64_t tick = reader.get(8);
    const std::uint64_t baseline = reader.get(8);
    reader.get(2);
    std::array<Piece, max_pieces> pieces;
    for (std::size_t i = 0; i < changed; ++i) {
        if (!get_piece(reader, pieces[i])) {
            return false;
        }
    }
    // a delta that goes back in time is not one
    if (baseline >= tick) {
        return false;
    }
    out.tick = tick;
    out.baseline = baseline;
    out.changed.assign(pieces.begin(), pieces.begin() + changed);
    out.removed.clear();
    for (std::size_t i = 0; i < removed; ++i) {
        out.removed.push_back(static_cast<std::uint32_t>(reader.get(4)));
    }
    return true;
}

void encode(const Layer &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::layer), 1);
    put(out, message.scene, 2);
    put(out, message.index, 2);
}

void encode(const Chunk &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::chunk), 1);
    put(out, message.scene, 2);
    put(out, message.index, 2);
    put(out, message.chunk, 4);
    for (const std::uint64_t word : message.bits) {
        put(out, word, 8);
    }
}

void encode(const Cells &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::cells), 1);
    put(out, message.scene, 2);
    put(out, message.index, 2);
    put(out, message.chunk, 4);
    const std::size_t count =
        std::min<std::size_t>(message.count, content::chunk_changes);
    put(out, count, 1);
    for (std::size_t i = 0; i < count; ++i) {
        put(out, message.changes[i], 2);
    }
}

bool decode(std::span<const std::uint8_t> bytes, Cells &out) {
    // the kind, the layer, the chunk and the count come first
    constexpr std::size_t head = 1 + 2 + 2 + 4 + 1;
    if (bytes.size() < head ||
        bytes[0] != static_cast<std::uint8_t>(Kind::cells)) {
        return false;
    }
    const std::size_t count = bytes[head - 1];
    if (count == 0 || count > content::chunk_changes ||
        bytes.size() != head + count * 2) {
        return false;
    }
    Reader reader(bytes);
    reader.get(1);
    Cells result;
    result.scene = static_cast<std::uint16_t>(reader.get(2));
    result.index = static_cast<std::uint16_t>(reader.get(2));
    result.chunk = static_cast<std::uint32_t>(reader.get(4));
    result.count = static_cast<std::uint8_t>(reader.get(1));
    for (std::size_t i = 0; i < count; ++i) {
        const auto change = static_cast<std::uint16_t>(reader.get(2));
        // only a cell of a chunk and whether it has a piece
        if ((change & ~content::change_has_piece) >=
            content::chunk_side * content::chunk_side) {
            return false;
        }
        result.changes[i] = change;
    }
    out = result;
    return true;
}

void encode(const HudValues &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::hud), 1);
    const std::size_t count =
        std::min<std::size_t>(message.count, content::max_hud_values);
    put(out, count, 1);
    for (std::size_t i = 0; i < count; ++i) {
        put(out, std::bit_cast<std::uint32_t>(message.values[i]), 4);
    }
}

bool decode(std::span<const std::uint8_t> bytes, HudValues &out) {
    // the kind and the count come first
    if (bytes.size() < 2 || bytes[0] != static_cast<std::uint8_t>(Kind::hud)) {
        return false;
    }
    const std::size_t count = bytes[1];
    if (count > content::max_hud_values || bytes.size() != 2 + count * 4) {
        return false;
    }
    Reader reader(bytes);
    reader.get(2);
    out.count = static_cast<std::uint8_t>(count);
    for (std::size_t i = 0; i < count; ++i) {
        // only ever written as text, so any number will do
        out.values[i] = reader.get_float();
    }
    return true;
}

void encode(const News &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::news), 1);
    put(out, message.message, 2);
    put(out, message.type, 2);
    put(out, message.tick, 8);
    const std::size_t count =
        std::min<std::size_t>(message.count, content::max_message_fields);
    put(out, count, 1);
    for (std::size_t i = 0; i < count; ++i) {
        put(out, std::bit_cast<std::uint32_t>(message.values[i]), 4);
    }
}

bool decode(std::span<const std::uint8_t> bytes, News &out) {
    // the kind, the message, the type, the tick and the count come first
    constexpr std::size_t head = 1 + 2 + 2 + 8 + 1;
    if (bytes.size() < head ||
        bytes[0] != static_cast<std::uint8_t>(Kind::news)) {
        return false;
    }
    const std::size_t count = bytes[head - 1];
    if (count > content::max_message_fields ||
        bytes.size() != head + count * 4) {
        return false;
    }
    Reader reader(bytes);
    reader.get(1);
    out.message = static_cast<std::uint16_t>(reader.get(2));
    out.type = static_cast<std::uint16_t>(reader.get(2));
    out.tick = reader.get(8);
    out.count = static_cast<std::uint8_t>(reader.get(1));
    for (std::size_t i = 0; i < count; ++i) {
        out.values[i] = reader.get_float();
    }
    return true;
}

bool decode(std::span<const std::uint8_t> bytes, Layer &out) {
    auto reader = open(bytes, Kind::layer, 4);
    if (!reader) {
        return false;
    }
    out.scene = static_cast<std::uint16_t>(reader->get(2));
    out.index = static_cast<std::uint16_t>(reader->get(2));
    return true;
}

bool decode(std::span<const std::uint8_t> bytes, Chunk &out) {
    auto reader = open(bytes, Kind::chunk, 8 + sizeof(content::ChunkBits));
    if (!reader) {
        return false;
    }
    out.scene = static_cast<std::uint16_t>(reader->get(2));
    out.index = static_cast<std::uint16_t>(reader->get(2));
    out.chunk = static_cast<std::uint32_t>(reader->get(4));
    for (std::uint64_t &word : out.bits) {
        word = reader->get(8);
    }
    return true;
}

bool decode(std::span<const std::uint8_t> bytes, Hello &out) {
    auto reader = open(bytes, Kind::hello, 13);
    if (!reader) {
        return false;
    }
    out.version = static_cast<std::uint8_t>(reader->get(1));
    out.content = static_cast<std::uint32_t>(reader->get(4));
    out.ticket = reader->get(8);
    return true;
}

bool decode(std::span<const std::uint8_t> bytes, Welcome &out) {
    auto reader = open(bytes, Kind::welcome, 12);
    if (!reader) {
        return false;
    }
    out.id = static_cast<std::uint32_t>(reader->get(4));
    out.tick = reader->get(8);
    return true;
}

bool decode(std::span<const std::uint8_t> bytes, Refusal &out) {
    auto reader = open(bytes, Kind::refuse, 1);
    if (!reader) {
        return false;
    }
    const auto reason = static_cast<std::uint8_t>(reader->get(1));
    if (reason < 1 || reason > static_cast<std::uint8_t>(Refusal::no_entry)) {
        return false;
    }
    out = static_cast<Refusal>(reason);
    return true;
}

bool decode(std::span<const std::uint8_t> bytes, KeyEvent &out) {
    auto reader = open(bytes, Kind::key, 2);
    if (!reader) {
        return false;
    }
    const auto key = static_cast<std::uint8_t>(reader->get(1));
    const auto down = static_cast<std::uint8_t>(reader->get(1));
    if (key >= content::key_count || down > 1) {
        return false;
    }
    out = {static_cast<content::Key>(key), down == 1};
    return true;
}

bool decode(std::span<const std::uint8_t> bytes, Snapshot &out) {
    // the kind, the tick and the count come first
    if (bytes.size() < 1 + 8 + 1 ||
        bytes[0] != static_cast<std::uint8_t>(Kind::snapshot)) {
        return false;
    }
    const std::size_t count = bytes[9];
    if (count > max_pieces || bytes.size() != 10 + count * piece_size) {
        return false;
    }
    Reader reader(bytes);
    reader.get(1);
    Snapshot result;
    result.tick = reader.get(8);
    reader.get(1);
    // not into `out` until every piece is known to be good
    std::array<Piece, max_pieces> pieces;
    for (std::size_t i = 0; i < count; ++i) {
        Piece &piece = pieces[i];
        piece.id = static_cast<std::uint32_t>(reader.get(4));
        piece.type = static_cast<std::uint16_t>(reader.get(2));
        piece.state = static_cast<std::uint16_t>(reader.get(2));
        for (float &axis : piece.position) {
            axis = reader.get_float();
            if (!usable(axis)) {
                return false;
            }
        }
    }
    out.tick = result.tick;
    out.pieces.assign(pieces.begin(), pieces.begin() + count);
    return true;
}

} // namespace forgeexten::net
