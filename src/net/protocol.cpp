#include "net/protocol.hpp"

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

void put_float(std::vector<std::uint8_t> &out, float value) {
    put(out, std::bit_cast<std::uint32_t>(value), 4);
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
        bytes[0] > static_cast<std::uint8_t>(Kind::ack)) {
        return std::nullopt;
    }
    return static_cast<Kind>(bytes[0]);
}

void encode(const Hello &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::hello), 1);
    put(out, message.version, 1);
    put(out, message.content, 4);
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

void encode(const Snapshot &message, std::vector<std::uint8_t> &out) {
    out.clear();
    put(out, static_cast<std::uint8_t>(Kind::snapshot), 1);
    put(out, message.tick, 8);
    const std::size_t count = std::min(message.pieces.size(), max_pieces);
    put(out, count, 1);
    for (std::size_t i = 0; i < count; ++i) {
        const Piece &piece = message.pieces[i];
        put(out, piece.id, 4);
        put(out, piece.type, 2);
        put(out, piece.state, 2);
        for (const float axis : piece.position) {
            put_float(out, axis);
        }
    }
}

namespace {

void put_piece(std::vector<std::uint8_t> &out, const Piece &piece) {
    put(out, piece.id, 4);
    put(out, piece.type, 2);
    put(out, piece.state, 2);
    for (const float axis : piece.position) {
        put_float(out, axis);
    }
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

bool decode(std::span<const std::uint8_t> bytes, Hello &out) {
    auto reader = open(bytes, Kind::hello, 5);
    if (!reader) {
        return false;
    }
    out.version = static_cast<std::uint8_t>(reader->get(1));
    out.content = static_cast<std::uint32_t>(reader->get(4));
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
    if (reason < 1 || reason > static_cast<std::uint8_t>(Refusal::full)) {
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

std::uint32_t fingerprint(const content::Content &content) {
    // FNV-1a over what makes two games the same game for a client
    std::uint32_t hash = 2166136261u;
    const auto add = [&](std::string_view text) {
        for (const char c : text) {
            hash = (hash ^ static_cast<std::uint8_t>(c)) * 16777619u;
        }
        hash = (hash ^ 0xffu) * 16777619u; // where a name ends
    };
    for (const content::ComponentType &component : content.components) {
        add(component.name);
        for (const content::Field &field : component.fields) {
            add(field.name);
        }
    }
    for (const content::EntityType &entity : content.entities) {
        add(entity.name);
    }
    for (const content::Machine &machine : content.machines) {
        add(machine.name);
        for (const content::State &state : machine.states) {
            add(state.name);
        }
    }
    for (const std::string &event : content.events) {
        add(event);
    }
    if (content.controls) {
        add(content.controls->name);
        for (const auto &[key, events] : content.controls->keys) {
            add(content::key_names[static_cast<std::size_t>(key)]);
            add(events.down ? content.events[*events.down] : "");
            add(events.up ? content.events[*events.up] : "");
        }
    }
    return hash;
}

} // namespace forgeexten::net
