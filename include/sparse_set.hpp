#pragma once

#include "verify.hpp"

#include <cstdint>
#include <utility>
#include <vector>

// Components of one type, packed densely and found by entity index.
// Order is not stable: erase moves the last component into the hole.
// Only reserve() allocates.
template <class T> class SparseSet {
  public:
    void reserve(std::uint32_t capacity) {
        VERIFY(capacity >= sparse_.size());
        sparse_.resize(capacity, none_);
        owners_.reserve(capacity);
        data_.reserve(capacity);
    }

    std::uint32_t size() const {
        return static_cast<std::uint32_t>(data_.size());
    }

    bool contains(std::uint32_t entity) const {
        return entity < sparse_.size() && sparse_[entity] != none_;
    }

    // Returns nullptr when the entity has no component of this type.
    T *find(std::uint32_t entity) {
        return contains(entity) ? &data_[sparse_[entity]] : nullptr;
    }

    // The entity index must be below the capacity and not yet in the set.
    void insert(std::uint32_t entity, T value) {
        VERIFY(entity < sparse_.size());
        VERIFY(!contains(entity));
        sparse_[entity] = size();
        owners_.push_back(entity);
        data_.push_back(std::move(value));
    }

    void erase(std::uint32_t entity) {
        VERIFY(contains(entity));
        swap_at(sparse_[entity], size() - 1);
        sparse_[entity] = none_;
        owners_.pop_back();
        data_.pop_back();
    }

    // The only operation that reorders components. An owning group would be
    // built on it.
    void swap_at(std::uint32_t a, std::uint32_t b) {
        VERIFY(a < size() && b < size());
        std::swap(data_[a], data_[b]);
        std::swap(owners_[a], owners_[b]);
        sparse_[owners_[a]] = a;
        sparse_[owners_[b]] = b;
    }

    std::uint32_t owner_at(std::uint32_t position) const {
        VERIFY(position < size());
        return owners_[position];
    }

  private:
    static constexpr std::uint32_t none_ = 0xffffffffu;

    std::vector<std::uint32_t> sparse_;
    std::vector<std::uint32_t> owners_;
    std::vector<T> data_;
};
