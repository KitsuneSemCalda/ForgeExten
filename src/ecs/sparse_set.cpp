#include "ecs/sparse_set.hpp"

#include "core/verify.hpp"

#include <utility>

namespace forgeexten::ecs {

void SparseSet::reserve(std::uint32_t capacity) {
    VERIFY(capacity >= sparse_.size());
    sparse_.resize(capacity, none_);
    owners_.reserve(capacity);
    for (std::vector<float> &column : columns_) {
        column.reserve(capacity);
    }
}

void SparseSet::insert(std::uint32_t entity, std::span<const float> values) {
    VERIFY(entity < sparse_.size());
    VERIFY(!contains(entity));
    VERIFY(values.size() == columns_.size());
    sparse_[entity] = size();
    owners_.push_back(entity);
    for (std::size_t i = 0; i < columns_.size(); ++i) {
        columns_[i].push_back(values[i]);
    }
}

void SparseSet::erase(std::uint32_t entity) {
    VERIFY(contains(entity));
    swap_at(sparse_[entity], size() - 1);
    sparse_[entity] = none_;
    owners_.pop_back();
    for (std::vector<float> &column : columns_) {
        column.pop_back();
    }
}

void SparseSet::swap_at(std::uint32_t a, std::uint32_t b) {
    VERIFY(a < size() && b < size());
    std::swap(owners_[a], owners_[b]);
    for (std::vector<float> &column : columns_) {
        std::swap(column[a], column[b]);
    }
    sparse_[owners_[a]] = a;
    sparse_[owners_[b]] = b;
}

std::uint32_t SparseSet::owner_at(std::uint32_t position) const {
    VERIFY(position < size());
    return owners_[position];
}

float &SparseSet::value(std::uint32_t entity, std::size_t field) {
    VERIFY(contains(entity));
    VERIFY(field < columns_.size());
    return columns_[field][sparse_[entity]];
}

} // namespace forgeexten::ecs
