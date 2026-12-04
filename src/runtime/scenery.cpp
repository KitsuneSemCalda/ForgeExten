#include "runtime/scenery.hpp"

#include <cmath>

namespace forgeexten::runtime {

Scenery::Scenery(const content::Content &content, std::uint32_t scene,
                 std::uint32_t index)
    : layer_(content.scenes[scene].scenery[index]), scene_(scene),
      index_(index) {
    const content::SceneryType &type = content.scenery[layer_.type];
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
            set(cell, true);
        }
    }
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
    const std::uint64_t bit = std::uint64_t{1} << (cell % 64);
    if (piece) {
        bits_[cell / 64] |= bit;
    } else {
        bits_[cell / 64] &= ~bit;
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
