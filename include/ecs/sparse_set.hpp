#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace forgeexten::ecs {

// One component type, defined at runtime: a column of floats per field, packed
// densely and found by entity index. A boolean field holds 0 or 1.
// Order is not stable: erase moves the last row into the hole.
// Only reserve() allocates.
class SparseSet {
  public:
    explicit SparseSet(std::size_t fields) : columns_(fields) {}

    void reserve(std::uint32_t capacity);

    std::uint32_t size() const {
        return static_cast<std::uint32_t>(owners_.size());
    }

    bool contains(std::uint32_t entity) const {
        return entity < sparse_.size() && sparse_[entity] != none_;
    }

    // The entity index must be below the capacity and not yet in the set, and
    // there must be one value per field.
    void insert(std::uint32_t entity, std::span<const float> values);

    void erase(std::uint32_t entity);

    // The only operation that reorders rows. An owning group would be built on
    // it.
    void swap_at(std::uint32_t a, std::uint32_t b);

    std::uint32_t owner_at(std::uint32_t position) const;

    // The entity must be in the set. The reference is valid until the next
    // structural change.
    float &value(std::uint32_t entity, std::size_t field);

  private:
    static constexpr std::uint32_t none_ = 0xffffffffu;

    std::vector<std::uint32_t> sparse_;
    std::vector<std::uint32_t> owners_;
    std::vector<std::vector<float>> columns_;
};

} // namespace forgeexten::ecs
