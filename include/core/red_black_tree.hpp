#pragma once

#include "core/verify.hpp"

#include <cstdint>
#include <expected>
#include <functional>
#include <utility>
#include <vector>

namespace forgeexten::core {

enum class TreeError { duplicate_key };

// A sorted map kept balanced as a red-black tree, after AK's RedBlackTree.
// Nodes live in one vector and link by position, and nothing recurses.
// There is no erase until something needs it.
template <class K, class V, class Compare = std::less<>> class RedBlackTree {
  public:
    std::uint32_t size() const {
        return static_cast<std::uint32_t>(nodes_.size());
    }

    // insert() does not allocate while the size stays within the capacity.
    void reserve(std::uint32_t capacity) { nodes_.reserve(capacity); }

    // Returns nullptr when the key is absent. The pointer is valid until the
    // next insert.
    template <class Q> V *find(const Q &key) {
        std::uint32_t node = root_;
        while (node != nil_) {
            if (compare_(key, nodes_[node].key)) {
                node = nodes_[node].child[0];
            } else if (compare_(nodes_[node].key, key)) {
                node = nodes_[node].child[1];
            } else {
                return &nodes_[node].value;
            }
        }
        return nullptr;
    }

    std::expected<void, TreeError> insert(K key, V value) {
        std::uint32_t parent = nil_;
        std::uint32_t node = root_;
        int side = 0;
        while (node != nil_) {
            parent = node;
            if (compare_(key, nodes_[node].key)) {
                side = 0;
            } else if (compare_(nodes_[node].key, key)) {
                side = 1;
            } else {
                return std::unexpected(TreeError::duplicate_key);
            }
            node = nodes_[node].child[side];
        }
        VERIFY(size() < nil_);
        const std::uint32_t added = size();
        nodes_.push_back(
            {std::move(key), std::move(value), parent, {nil_, nil_}, true});
        if (parent == nil_) {
            root_ = added;
        } else {
            nodes_[parent].child[side] = added;
        }
        rebalance(added);
        return {};
    }

    // Calls fn(key, value) in ascending key order.
    template <class Fn> void for_each(Fn &&fn) const {
        std::uint32_t node = leftmost(root_);
        while (node != nil_) {
            fn(nodes_[node].key, nodes_[node].value);
            node = successor(node);
        }
    }

    // True when the red-black rules and the links hold. Meant for tests.
    bool valid() const {
        if (is_red(root_)) {
            return false;
        }
        int expected_blacks = -1;
        for (std::uint32_t i = 0; i < size(); ++i) {
            const Node &node = nodes_[i];
            for (const std::uint32_t child : node.child) {
                if (child != nil_ && (nodes_[child].parent != i ||
                                      (node.red && is_red(child)))) {
                    return false;
                }
            }
            if (node.child[0] != nil_ && node.child[1] != nil_) {
                continue;
            }
            // every path to a missing child has the same number of black nodes
            int blacks = 0;
            for (std::uint32_t up = i; up != nil_; up = nodes_[up].parent) {
                blacks += nodes_[up].red ? 0 : 1;
            }
            if (expected_blacks >= 0 && blacks != expected_blacks) {
                return false;
            }
            expected_blacks = blacks;
        }
        return true;
    }

  private:
    static constexpr std::uint32_t nil_ = 0xffffffffu;

    struct Node {
        K key;
        V value;
        std::uint32_t parent;
        std::uint32_t child[2]; // left, right
        bool red;
    };

    bool is_red(std::uint32_t node) const {
        return node != nil_ && nodes_[node].red;
    }

    std::uint32_t leftmost(std::uint32_t node) const {
        while (node != nil_ && nodes_[node].child[0] != nil_) {
            node = nodes_[node].child[0];
        }
        return node;
    }

    std::uint32_t successor(std::uint32_t node) const {
        if (nodes_[node].child[1] != nil_) {
            return leftmost(nodes_[node].child[1]);
        }
        std::uint32_t parent = nodes_[node].parent;
        while (parent != nil_ && nodes_[parent].child[1] == node) {
            node = parent;
            parent = nodes_[parent].parent;
        }
        return parent;
    }

    // Moves `node` down toward `side`; its other child takes its place.
    void rotate(std::uint32_t node, int side) {
        const std::uint32_t up = nodes_[node].child[1 - side];
        const std::uint32_t middle = nodes_[up].child[side];
        nodes_[node].child[1 - side] = middle;
        if (middle != nil_) {
            nodes_[middle].parent = node;
        }
        const std::uint32_t parent = nodes_[node].parent;
        nodes_[up].parent = parent;
        if (parent == nil_) {
            root_ = up;
        } else {
            nodes_[parent].child[nodes_[parent].child[1] == node] = up;
        }
        nodes_[up].child[side] = node;
        nodes_[node].parent = up;
    }

    // Removes the red child of a red parent that an insert may have created.
    void rebalance(std::uint32_t node) {
        while (is_red(nodes_[node].parent)) {
            std::uint32_t parent = nodes_[node].parent;
            const std::uint32_t grand = nodes_[parent].parent; // black root
            const int side = nodes_[grand].child[1] == parent;
            const std::uint32_t uncle = nodes_[grand].child[1 - side];
            if (is_red(uncle)) {
                nodes_[parent].red = false;
                nodes_[uncle].red = false;
                nodes_[grand].red = true;
                node = grand;
                continue;
            }
            if (nodes_[parent].child[1 - side] == node) {
                node = parent;
                rotate(node, side);
                parent = nodes_[node].parent;
            }
            nodes_[parent].red = false;
            nodes_[grand].red = true;
            rotate(grand, 1 - side);
        }
        nodes_[root_].red = false;
    }

    std::vector<Node> nodes_;
    std::uint32_t root_ = nil_;
    [[no_unique_address]] Compare compare_;
};

} // namespace forgeexten::core
