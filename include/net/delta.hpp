#pragma once

// Telling a player only what changed (ADR 0035). The two ends are plain
// classes: bytes in, bytes out, so that loss can be tried without a network.

#include "net/protocol.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace forgeexten::net {

// The server's side for one player. It remembers the last snapshots it sent,
// and tells what changed since the newest one that the player said it has.
class DeltaSender {
  public:
    // How many sent snapshots are kept to be a baseline.
    static constexpr std::size_t kept = 6;
    // A baseline older than this many ticks is dropped for a whole snapshot, so
    // that a player that lost the thread starts again.
    static constexpr std::uint64_t max_age = 24;

    // Replaces `out` with the message for `snapshot`: a delta against the
    // newest acknowledged snapshot if there is one and it is not too old, and
    // otherwise the snapshot itself. Returns whether it is a delta. The ticks
    // must grow from one call to the next. Pieces past max_pieces are left out.
    bool make(const Snapshot &snapshot, std::vector<std::uint8_t> &out);

    // The player has the snapshot of `tick`. One that was not sent, or is older
    // than the baseline, is ignored.
    void acknowledge(std::uint64_t tick);

    void reset();

  private:
    struct Sent {
        std::uint64_t tick = 0;
        std::vector<Piece> pieces; // by id
    };
    std::array<Sent, kept> sent_;
    std::size_t used_ = 0;                // how many of sent_ are set
    std::size_t next_ = 0;                // where the next one goes
    std::optional<std::size_t> baseline_; // an index into sent_
    Delta delta_;
    std::vector<Piece> sorted_;
};

// The client's side: the state of the world as the server told it, kept
// whole, whether it came whole or as a delta.
class DeltaReceiver {
  public:
    static constexpr std::size_t kept = 16;

    DeltaReceiver();

    // Takes a snapshot or a delta. Returns the tick to acknowledge if it was
    // used, and nothing for another message, an old one, or a delta whose
    // baseline this does not have (the server will send the whole after a
    // while).
    std::optional<std::uint64_t> receive(std::span<const std::uint8_t> bytes);

    // The newest state, with its pieces by id.
    const Snapshot &state() const { return states_[newest_]; }

    // Of the states held, the newest at or before `tick` and the oldest after
    // it. When all are after it, the oldest and nothing; when none is held,
    // nothing and nothing.
    std::pair<const Snapshot *, const Snapshot *> around(double tick) const;

  private:
    void keep(std::uint64_t tick, std::vector<Piece> &&pieces);

    std::array<Snapshot, kept> states_;
    std::size_t used_ = 0;
    std::size_t newest_ = 0;
    std::size_t next_ = 0;
    Snapshot snapshot_;
    Delta delta_;
    std::vector<Piece> merged_;
};

} // namespace forgeexten::net
