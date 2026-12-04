#include "runtime/scenery.hpp"

#include <cmath>

namespace forgeexten::runtime {

Scenery::Scenery(const content::SceneryType &type,
                 const content::SceneryLayer &layer, std::uint32_t scene,
                 std::uint32_t index)
    : layer_(layer), scene_(scene), index_(index) {
    size_ = type.cell;
    room_ = type.cell - 2.0f * type.radius;
    columns_ = content::cells_along(layer_.width, size_);
    rows_ = content::cells_along(layer_.depth, size_);
    // a cell holds a piece when 32 bits of its hash fall under this
    threshold_ = static_cast<std::uint64_t>(
        static_cast<double>(layer_.density) * 4294967296.0);
    bits_.assign((std::size_t{cells()} + 63) / 64, 0);
    for (std::uint32_t cell = 0; cell < cells(); ++cell) {
        if (generated(cell)) {
            bits_[cell / 64] |= std::uint64_t{1} << (cell % 64);
        }
    }
    versions_.assign(chunks(), 0);
}

// SplitMix64 of the seed and the place: integers only, so that every process
// and client makes the same layer.
std::uint64_t Scenery::hash(std::uint32_t cell) const {
    std::uint64_t value =
        (std::uint64_t{cell / columns_} << 32 | cell % columns_) +
        (std::uint64_t{layer_.seed} + 1) * 0x9e3779b97f4a7c15ull;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    return value ^ (value >> 31);
}

bool Scenery::generated(std::uint32_t cell) const {
    return (hash(cell) >> 32) < threshold_;
}

void Scenery::set(std::uint32_t cell, bool piece) {
    if (has(cell) == piece) {
        return;
    }
    bits_[cell / 64] ^= std::uint64_t{1} << (cell % 64);
    ++versions_[cell / columns_ / content::chunk_side * chunk_columns() +
                cell % columns_ / content::chunk_side];
}

std::uint32_t Scenery::chunk_columns() const {
    return (columns_ + content::chunk_side - 1) / content::chunk_side;
}

std::uint32_t Scenery::chunks() const {
    return chunk_columns() *
           ((rows_ + content::chunk_side - 1) / content::chunk_side);
}

void Scenery::read_chunk(std::uint32_t chunk, content::ChunkBits &bits) const {
    constexpr std::uint32_t side = content::chunk_side;
    const std::uint32_t column = chunk % chunk_columns() * side;
    const std::uint32_t row = chunk / chunk_columns() * side;
    bits.fill(0);
    for (std::uint32_t r = 0; r < side && row + r < rows_; ++r) {
        for (std::uint32_t c = 0; c < side && column + c < columns_; ++c) {
            if (has((row + r) * columns_ + column + c)) {
                const std::uint32_t at = r * side + c;
                bits[at / 64] |= std::uint64_t{1} << (at % 64);
            }
        }
    }
}

void Scenery::write_chunk(std::uint32_t chunk, const content::ChunkBits &bits) {
    constexpr std::uint32_t side = content::chunk_side;
    const std::uint32_t column = chunk % chunk_columns() * side;
    const std::uint32_t row = chunk / chunk_columns() * side;
    for (std::uint32_t r = 0; r < side && row + r < rows_; ++r) {
        for (std::uint32_t c = 0; c < side && column + c < columns_; ++c) {
            const std::uint32_t at = r * side + c;
            set((row + r) * columns_ + column + c,
                (bits[at / 64] >> (at % 64)) & 1u);
        }
    }
}

std::array<float, 2> Scenery::position(std::uint32_t cell) const {
    const std::uint64_t value = hash(cell);
    // two parts of 16 bits, from -0.5 to 0.5
    const auto part = [](std::uint64_t bits) {
        return static_cast<float>(bits & 0xffffu) / 65535.0f - 0.5f;
    };
    return {layer_.x + (static_cast<float>(cell % columns_) + 0.5f) * size_ +
                part(value) * room_,
            layer_.z + (static_cast<float>(cell / columns_) + 0.5f) * size_ +
                part(value >> 16) * room_};
}

} // namespace forgeexten::runtime
