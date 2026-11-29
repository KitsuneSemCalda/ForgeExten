#include "AK/sparse_set.hpp"

#include "AK/verify.hpp"

#include <utility>

namespace AK {

void SparseSet::reserve(std::uint32_t capacity) {
    VERIFY(capacity >= sparse_.size());
    sparse_.resize(capacity, none_);
    owners_.reserve(capacity);
    for (std::vector<float> &column : columns_) {
        column.reserve(capacity);
    }
}

void SparseSet::insert(std::uint32_t index, std::span<const float> values) {
    VERIFY(index < sparse_.size());
    VERIFY(!contains(index));
    VERIFY(values.size() == columns_.size());
    sparse_[index] = size();
    owners_.push_back(index);
    for (std::size_t i = 0; i < columns_.size(); ++i) {
        columns_[i].push_back(values[i]);
    }
}

void SparseSet::erase(std::uint32_t index) {
    VERIFY(contains(index));
    swap_at(sparse_[index], size() - 1);
    sparse_[index] = none_;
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

float &SparseSet::value(std::uint32_t index, std::size_t field) {
    VERIFY(contains(index));
    VERIFY(field < columns_.size());
    return columns_[field][sparse_[index]];
}

} // namespace AK
