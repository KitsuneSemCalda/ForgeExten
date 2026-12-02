#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace forgeexten::content {

// The keys a game can listen to. Scripts name them; windows and servers turn
// what they receive into one of these.
enum class Key : std::uint8_t {
    a,
    b,
    c,
    d,
    e,
    f,
    g,
    h,
    i,
    j,
    k,
    l,
    m,
    n,
    o,
    p,
    q,
    r,
    s,
    t,
    u,
    v,
    w,
    x,
    y,
    z,
    d0,
    d1,
    d2,
    d3,
    d4,
    d5,
    d6,
    d7,
    d8,
    d9,
    space,
    left,
    right,
    up,
    down,
    shift,
    ctrl,
    enter,
    escape,
};

constexpr std::size_t key_count = static_cast<std::size_t>(Key::escape) + 1;

// The names scripts write, in the order of Key.
constexpr std::array<std::string_view, key_count> key_names = {
    "a",     "b",    "c",     "d",  "e",    "f",     "g",    "h",     "i",
    "j",     "k",    "l",     "m",  "n",    "o",     "p",    "q",     "r",
    "s",     "t",    "u",     "v",  "w",    "x",     "y",    "z",     "0",
    "1",     "2",    "3",     "4",  "5",    "6",     "7",    "8",     "9",
    "space", "left", "right", "up", "down", "shift", "ctrl", "enter", "escape",
};

constexpr std::optional<Key> key_from_name(std::string_view name) {
    for (std::size_t i = 0; i < key_count; ++i) {
        if (key_names[i] == name) {
            return static_cast<Key>(i);
        }
    }
    return std::nullopt;
}

} // namespace forgeexten::content
