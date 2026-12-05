#include "client/playback.hpp"

#include <algorithm>
#include <cmath>

namespace forgeexten::client {

using namespace forgeexten::net;

namespace {

// Past this, in ticks, the clock jumps: another world, or a long silence.
constexpr double lost_thread = 30.0;
// The part of the error that the clock makes up when a state arrives.
constexpr double catch_up = 0.2;

} // namespace

void Playback::frame(const DeltaReceiver &received, std::vector<Piece> &out) {
    out.clear();
    const std::uint64_t newest = received.state().tick;
    if (received.around(0.0).first == nullptr) {
        started_ = false;
        return;
    }
    const double wanted = static_cast<double>(newest) - delay;
    if (!started_ || std::abs(wanted - (clock_ + 1.0)) > lost_thread) {
        clock_ = wanted;
        started_ = true;
    } else {
        // corrected only on news: between two states the newest stands while
        // the clock goes on, which is not an error
        double step = 1.0;
        if (newest != newest_) {
            step += (wanted - (clock_ + 1.0)) * catch_up;
        }
        // never backwards, and never past what is known
        clock_ = std::min(clock_ + std::max(step, 0.0),
                          std::max(clock_, static_cast<double>(newest)));
    }
    newest_ = newest;

    const auto [from, to] = received.around(clock_);
    out.assign(from->pieces.begin(), from->pieces.end());
    if (to == nullptr || clock_ <= static_cast<double>(from->tick)) {
        return;
    }
    const auto part =
        static_cast<float>((clock_ - static_cast<double>(from->tick)) /
                           static_cast<double>(to->tick - from->tick));
    // both are by id
    auto next = to->pieces.begin();
    for (Piece &piece : out) {
        while (next != to->pieces.end() && next->id < piece.id) {
            ++next;
        }
        if (next == to->pieces.end() || next->id != piece.id ||
            next->type != piece.type) {
            continue;
        }
        float squared = 0.0f;
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const float way = next->position[axis] - piece.position[axis];
            squared += way * way;
        }
        if (squared > longest_step * longest_step) {
            continue;
        }
        for (std::size_t axis = 0; axis < 3; ++axis) {
            piece.position[axis] +=
                (next->position[axis] - piece.position[axis]) * part;
        }
    }
}

} // namespace forgeexten::client
