#include "net/delta.hpp"

#include <algorithm>
#include <cstring>

namespace forgeexten::net {

namespace {

bool by_id(const Piece &a, const Piece &b) { return a.id < b.id; }

bool same(const Piece &a, const Piece &b) {
    return a.type == b.type && a.state == b.state &&
           std::memcmp(a.position.data(), b.position.data(),
                       sizeof(a.position)) == 0;
}

constexpr std::size_t piece_bytes = 20;

} // namespace

void DeltaSender::reset() {
    used_ = 0;
    next_ = 0;
    baseline_.reset();
}

bool DeltaSender::make(const Snapshot &snapshot,
                       std::vector<std::uint8_t> &out) {
    // by id: sorting a number for each piece moves less than sorting pieces
    const std::size_t count = std::min(snapshot.pieces.size(), max_pieces);
    std::array<std::uint64_t, max_pieces> order;
    for (std::size_t i = 0; i < count; ++i) {
        order[i] = std::uint64_t{snapshot.pieces[i].id} << 32 | i;
    }
    std::sort(order.begin(),
              order.begin() + static_cast<std::ptrdiff_t>(count));
    sorted_.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        sorted_[i] = snapshot.pieces[static_cast<std::uint32_t>(order[i])];
    }

    bool as_delta = false;
    if (baseline_) {
        const Sent &base = sent_[*baseline_];
        if (snapshot.tick > base.tick && snapshot.tick - base.tick <= max_age) {
            delta_.tick = snapshot.tick;
            delta_.baseline = base.tick;
            delta_.changed.clear();
            delta_.removed.clear();
            // both are by id, so one pass tells what is new, different or gone
            std::size_t a = 0;
            std::size_t b = 0;
            while (a < sorted_.size() || b < base.pieces.size()) {
                if (b == base.pieces.size() ||
                    (a < sorted_.size() && sorted_[a].id < base.pieces[b].id)) {
                    delta_.changed.push_back(sorted_[a++]);
                } else if (a == sorted_.size() ||
                           base.pieces[b].id < sorted_[a].id) {
                    delta_.removed.push_back(base.pieces[b++].id);
                } else {
                    if (!same(sorted_[a], base.pieces[b])) {
                        delta_.changed.push_back(sorted_[a]);
                    }
                    ++a;
                    ++b;
                }
            }
            // a delta that is no smaller than the whole is not worth it
            const std::size_t whole = 10 + piece_bytes * sorted_.size();
            const std::size_t small = 19 + piece_bytes * delta_.changed.size() +
                                      4 * delta_.removed.size();
            as_delta = small < whole;
        }
    }
    if (as_delta) {
        encode(delta_, out);
    } else {
        Snapshot whole;
        whole.tick = snapshot.tick;
        whole.pieces = sorted_;
        encode(whole, out);
        baseline_.reset(); // a whole snapshot waits for its own ack
    }

    // the baseline is not written over: it is dropped if the ring comes to it
    if (baseline_ && *baseline_ == next_) {
        baseline_.reset();
    }
    sent_[next_].tick = snapshot.tick;
    sent_[next_].pieces = sorted_;
    next_ = (next_ + 1) % kept;
    used_ = std::min(used_ + 1, kept);
    return as_delta;
}

void DeltaSender::acknowledge(std::uint64_t tick) {
    for (std::size_t i = 0; i < used_; ++i) {
        if (sent_[i].tick == tick) {
            if (!baseline_ || tick > sent_[*baseline_].tick) {
                baseline_ = i;
            }
            return;
        }
    }
}

DeltaReceiver::DeltaReceiver() {
    for (Snapshot &state : states_) {
        state.pieces.reserve(max_pieces);
    }
    snapshot_.pieces.reserve(max_pieces);
    delta_.changed.reserve(max_pieces);
    delta_.removed.reserve(max_pieces);
    merged_.reserve(2 * max_pieces);
}

void DeltaReceiver::keep(std::uint64_t tick, std::vector<Piece> &&pieces) {
    states_[next_].tick = tick;
    states_[next_].pieces.assign(pieces.begin(), pieces.end());
    newest_ = next_;
    next_ = (next_ + 1) % kept;
    used_ = std::min(used_ + 1, kept);
}

std::pair<const Snapshot *, const Snapshot *>
DeltaReceiver::around(double tick) const {
    const Snapshot *before = nullptr;
    const Snapshot *after = nullptr;
    const Snapshot *oldest = nullptr;
    for (std::size_t i = 0; i < used_; ++i) {
        const Snapshot &held = states_[i];
        if (oldest == nullptr || held.tick < oldest->tick) {
            oldest = &held;
        }
        if (static_cast<double>(held.tick) <= tick) {
            if (before == nullptr || held.tick > before->tick) {
                before = &held;
            }
        } else if (after == nullptr || held.tick < after->tick) {
            after = &held;
        }
    }
    if (before == nullptr) {
        return {oldest, nullptr};
    }
    return {before, after};
}

std::optional<std::uint64_t>
DeltaReceiver::receive(std::span<const std::uint8_t> bytes) {
    const auto kind = kind_of(bytes);
    if (kind == Kind::snapshot) {
        if (!decode(bytes, snapshot_) ||
            (used_ > 0 && snapshot_.tick <= state().tick)) {
            return std::nullopt;
        }
        std::ranges::sort(snapshot_.pieces, by_id);
        merged_.assign(snapshot_.pieces.begin(), snapshot_.pieces.end());
        keep(snapshot_.tick, std::move(merged_));
        return snapshot_.tick;
    }
    if (kind != Kind::delta || !decode(bytes, delta_) ||
        (used_ > 0 && delta_.tick <= state().tick)) {
        return std::nullopt;
    }
    const Snapshot *base = nullptr;
    for (std::size_t i = 0; i < used_; ++i) {
        if (states_[i].tick == delta_.baseline) {
            base = &states_[i];
        }
    }
    if (base == nullptr) {
        return std::nullopt;
    }
    merged_.clear();
    for (const Piece &piece : base->pieces) {
        if (std::ranges::find(delta_.removed, piece.id) ==
            delta_.removed.end()) {
            merged_.push_back(piece);
        }
    }
    for (const Piece &piece : delta_.changed) {
        const auto at = std::ranges::lower_bound(merged_, piece, by_id);
        if (at != merged_.end() && at->id == piece.id) {
            *at = piece;
        } else {
            merged_.insert(at, piece);
        }
    }
    if (merged_.size() > max_pieces) {
        return std::nullopt;
    }
    keep(delta_.tick, std::move(merged_));
    return delta_.tick;
}

} // namespace forgeexten::net
