#pragma once

// A layer of scenery kept as one bit a cell (ADR 0043).

#include "content/content.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace forgeexten::runtime {

class Scenery {
  public:
    // The layer `index` of a scene, with every cell as its seed makes it.
    Scenery(const content::Content &content, std::uint32_t scene,
            std::uint32_t index);

    std::uint32_t scene() const { return scene_; }
    std::uint32_t index() const { return index_; }
    const content::SceneryLayer &layer() const { return layer_; }
    std::uint32_t type() const { return layer_.type; }

    // Cells go by rows: cell = row * columns() + column.
    std::uint32_t columns() const { return columns_; }
    std::uint32_t rows() const { return rows_; }
    std::uint32_t cells() const { return columns_ * rows_; }
    float cell_size() const { return size_; }

    // Whether the cell holds a piece now, and whether the seed gave it one.
    bool has(std::uint32_t cell) const {
        return (bits_[cell / 64] >> (cell % 64)) & 1u;
    }
    bool generated(std::uint32_t cell) const;
    void set(std::uint32_t cell, bool piece);

    // Where the piece of a cell stands, in x and z: inside the cell, whole.
    std::array<float, 2> position(std::uint32_t cell) const;

  private:
    std::uint64_t hash(std::uint32_t cell) const;

    content::SceneryLayer layer_;
    std::uint32_t scene_, index_, columns_, rows_;
    float size_, room_; // of a cell, and what a piece may move inside it
    std::uint64_t threshold_;
    std::vector<std::uint64_t> bits_;
};

} // namespace forgeexten::runtime
