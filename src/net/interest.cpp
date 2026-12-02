#include "net/interest.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace forgeexten::net {

namespace {

bool usable(const runtime::EntityView &view) {
    if (!view.position) {
        return false;
    }
    const auto &p = *view.position;
    return std::isfinite(p[0]) && std::isfinite(p[2]) &&
           std::abs(p[0]) < 1.0e6f && std::abs(p[2]) < 1.0e6f;
}

std::uint32_t table_for(std::uint32_t capacity) {
    std::uint32_t table = 1;
    while (table < 2 * capacity) {
        table *= 2;
    }
    return table;
}

} // namespace

Interest::Interest(std::uint32_t capacity) {
    const std::uint32_t table = table_for(std::max(capacity, 1u));
    start_.resize(std::size_t{table} + 1);
    mask_ = table - 1;
    items_.reserve(capacity);
    candidates_.reserve(capacity);
}

std::uint32_t Interest::bucket(float x, float z, int dx, int dz) const {
    // a tiny cell must not overflow the cast
    const auto cx = static_cast<std::int32_t>(
                        std::clamp(std::floor(x / radius_), -1.0e9f, 1.0e9f)) +
                    dx;
    const auto cz = static_cast<std::int32_t>(
                        std::clamp(std::floor(z / radius_), -1.0e9f, 1.0e9f)) +
                    dz;
    return (static_cast<std::uint32_t>(cx) * 73856093u ^
            static_cast<std::uint32_t>(cz) * 19349663u) &
           mask_;
}

void Interest::build(std::span<const runtime::EntityView> views, float radius) {
    views_ = views;
    radius_ = std::max(radius, 1.0e-3f);
    // the table grows with the world, a power of two of twice the entities
    const std::uint32_t wanted = table_for(
        static_cast<std::uint32_t>(std::max<std::size_t>(views.size(), 1)));
    if (wanted - 1 > mask_) {
        mask_ = wanted - 1;
        start_.resize(std::size_t{wanted} + 1);
    }
    std::fill(start_.begin(), start_.begin() + mask_ + 2, 0);
    std::size_t counted = 0;
    for (const runtime::EntityView &view : views) {
        if (usable(view)) {
            ++start_[bucket((*view.position)[0], (*view.position)[2], 0, 0) +
                     1];
            ++counted;
        }
    }
    for (std::size_t i = 0; i <= mask_; ++i) {
        start_[i + 1] += start_[i];
    }
    items_.resize(counted);
    for (std::uint32_t i = 0; i < views.size(); ++i) {
        if (usable(views[i])) {
            const auto cell =
                bucket((*views[i].position)[0], (*views[i].position)[2], 0, 0);
            items_[start_[cell]++] = {(*views[i].position)[0],
                                      (*views[i].position)[2], i};
        }
    }
    // each start went to the end of its cell: shift them back
    for (std::size_t i = std::size_t{mask_} + 1; i > 0; --i) {
        start_[i] = start_[i - 1];
    }
    start_[0] = 0;
}

void Interest::near(std::uint32_t viewer, std::vector<Piece> &out) {
    out.clear();
    if (viewer >= views_.size() || !usable(views_[viewer])) {
        return;
    }
    const auto &at = *views_[viewer].position;
    std::array<std::uint32_t, 9> cells;
    std::size_t count = 0;
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dx = -1; dx <= 1; ++dx) {
            const std::uint32_t found = bucket(at[0], at[2], dx, dz);
            // different cells can share a bucket, which is read once
            if (std::find(cells.begin(), cells.begin() + count, found) ==
                cells.begin() + count) {
                cells[count++] = found;
            }
        }
    }
    candidates_.clear();
    for (std::size_t c = 0; c < count; ++c) {
        for (std::uint32_t k = start_[cells[c]]; k < start_[cells[c] + 1];
             ++k) {
            const Item &item = items_[k];
            const std::uint32_t i = item.view;
            const float dx = item.x - at[0];
            const float dz = item.z - at[2];
            const float squared = dx * dx + dz * dz;
            if (squared <= radius_ * radius_) {
                candidates_.emplace_back(i == viewer ? -1.0f : squared, i);
            }
        }
    }
    // the nearest fit in a packet, the viewer first of all (-1 is below any
    // distance)
    if (candidates_.size() > max_pieces) {
        std::nth_element(candidates_.begin(), candidates_.begin() + max_pieces,
                         candidates_.end());
        candidates_.resize(max_pieces);
    }
    for (const auto &[squared, i] : candidates_) {
        const runtime::EntityView &view = views_[i];
        out.push_back({view.entity.index, static_cast<std::uint16_t>(view.type),
                       static_cast<std::uint16_t>(view.state), *view.position});
    }
}

} // namespace forgeexten::net
