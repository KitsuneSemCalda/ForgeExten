#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace AK {

// Rows of floats, one column per field, packed densely and found by an index
// below the capacity.
// Order is not stable: erase moves the last row into the hole.
// Only reserve() allocates.
class SparseSet {
  public:
    explicit SparseSet(std::size_t fields) : columns_(fields) {}

    void reserve(std::uint32_t capacity);

    std::uint32_t size() const {
        return static_cast<std::uint32_t>(owners_.size());
    }

    bool contains(std::uint32_t index) const {
        return index < sparse_.size() && sparse_[index] != none_;
    }

    // The index must be below the capacity and not yet in the set, and
    // there must be one value per field.
    void insert(std::uint32_t index, std::span<const float> values);

    void erase(std::uint32_t index);

    // The only operation that reorders rows. An owning group would be built on
    // it.
    void swap_at(std::uint32_t a, std::uint32_t b);

    std::uint32_t owner_at(std::uint32_t position) const;

    // The index must be in the set. The reference is valid until the next
    // structural change.
    float &value(std::uint32_t index, std::size_t field);

  private:
    static constexpr std::uint32_t none_ = 0xffffffffu;

    std::vector<std::uint32_t> sparse_;
    std::vector<std::uint32_t> owners_;
    std::vector<std::vector<float>> columns_;
};

} // namespace AK
