#pragma once

// Who is near whom, for the snapshots of a server (ADR 0034). No sockets here.

#include "net/protocol.hpp"
#include "runtime/game.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace forgeexten::server {

// A hash grid over the entities of one moment, from which each player is told
// what is near it.
class Interest {
  public:
    // Room for `capacity` entities; the grid grows if it is given more.
    explicit Interest(std::uint32_t capacity);

    // Puts the entities of `views` that have a position in the grid, with
    // cells of the size of `radius`. Positions that are not finite are left
    // out.
    void build(std::span<const runtime::EntityView> views, float radius);

    // Replaces `out` with the pieces for the entity at `viewer` in the views
    // given to build(): those within `radius` of it, the nearest max_pieces if
    // there are more, the viewer itself always among them. Empty if the viewer
    // has no position.
    void near(std::uint32_t viewer, std::vector<net::Piece> &out);

  private:
    std::uint32_t bucket(float x, float z, int dx, int dz) const;

    std::span<const runtime::EntityView> views_;
    float radius_ = 1.0f;
    // Where an entity with a position is, copied so that a cell is read in one
    // sweep.
    struct Item {
        float x, z;
        std::uint32_t view; // into views_
    };
    // views_ with a position, in cells: where each cell starts in items_
    std::vector<std::uint32_t> start_;
    std::vector<Item> items_;
    std::uint32_t mask_ = 0;
    // for near(): distance and view of each one found, in one number
    std::vector<std::uint64_t> keys_;
};

} // namespace forgeexten::server
