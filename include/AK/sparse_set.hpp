#pragma once

#include "AK/verify.hpp"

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
    // What row_of() says of an index that is not in the set.
    static constexpr std::uint32_t none = 0xffffffffu;

    explicit SparseSet(std::size_t fields) : columns_(fields) {}

    void reserve(std::uint32_t capacity);

    std::uint32_t size() const {
        return static_cast<std::uint32_t>(owners_.size());
    }

    bool contains(std::uint32_t index) const { return row_of(index) != none; }

    // The row of the index, or none. Valid until the next structural change.
    std::uint32_t row_of(std::uint32_t index) const {
        return index < sparse_.size() ? sparse_[index] : none;
    }

    // The values of a field, by row. Valid until the next structural change.
    float *column(std::size_t field) {
        VERIFY(field < columns_.size());
        return columns_[field].data();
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
    std::vector<std::uint32_t> sparse_;
    std::vector<std::uint32_t> owners_;
    std::vector<std::vector<float>> columns_;
};

} // namespace AK
