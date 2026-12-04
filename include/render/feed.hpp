#pragma once

// The last lines a window was told, each for a while. No graphics here.

#include <spdlog/fmt/fmt.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace forgeexten::render {

class Feed {
  public:
    static constexpr std::size_t lines = 6;
    static constexpr std::uint32_t frames = 8 * 60; // how long one stays

    // A new last line; past `lines` of them the oldest goes.
    void add(std::string_view text) {
        if (size_ == lines) {
            first_ = (first_ + 1) % lines;
            --size_;
        }
        Line &line = held_[(first_ + size_) % lines];
        line.text.clear();
        line.text.append(text.data(), text.data() + text.size());
        line.left = frames;
        ++size_;
    }

    // One frame goes by.
    void step() {
        for (std::size_t i = 0; i < size_; ++i) {
            --held_[(first_ + i) % lines].left;
        }
        // the oldest ends first
        while (size_ > 0 && held_[first_].left == 0) {
            first_ = (first_ + 1) % lines;
            --size_;
        }
    }

    std::size_t size() const { return size_; }
    // From the oldest, 0, to the newest.
    std::string_view line(std::size_t i) const {
        const auto &text = held_[(first_ + i) % lines].text;
        return {text.data(), text.size()};
    }

  private:
    struct Line {
        fmt::memory_buffer text;
        std::uint32_t left = 0;
    };
    std::array<Line, lines> held_;
    std::size_t first_ = 0;
    std::size_t size_ = 0;
};

} // namespace forgeexten::render
