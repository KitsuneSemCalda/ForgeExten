#pragma once

// Drawing what a server tells without jumps (ADR 0045): a little in the past,
// between two of the states that the client holds. No sockets here.

#include "net/delta.hpp"

#include <cstdint>
#include <vector>

namespace forgeexten::client {

class Playback {
  public:
    // How far behind the newest state it draws, in ticks: two states of the
    // default cadence, so that one lost does not stop what moves.
    static constexpr double delay = 6.0;
    // A thing that went farther than this between two states did not walk
    // there: it is not drawn on the way. In meters.
    static constexpr float longest_step = 5.0f;

    // One frame, of one tick. Replaces `out` with what to draw, by id: the
    // things of the held state before the clock, each placed on the way to
    // where the next held state has it. Past the newest state, all stand still.
    // Allocates only if `out` lacks room for max_pieces.
    void frame(const net::DeltaReceiver &received,
               std::vector<net::Piece> &out);

    // The tick being drawn.
    double clock() const { return clock_; }

  private:
    double clock_ = 0.0;
    std::uint64_t newest_ = 0;
    bool started_ = false;
};

} // namespace forgeexten::client
