#pragma once

#include "render/window.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace forgeexten::render {

// One corner of a letter on the screen. Positions are in the clip space of
// Vulkan, x from -1 to 1 and y from -1 at the top to 1.
struct TextVertex {
    std::array<float, 2> position;
    std::array<float, 2> uv;
    std::array<float, 4> color;
};

// The text of the game, drawn from a bitmap of letters made at boot. Latin-1
// only: anything else is a question mark. No graphics API here.
class Font {
  public:
    static constexpr int first_char = 32;
    static constexpr int char_count = 224; // 32 to 255
    static constexpr std::uint32_t atlas_side = 512;
    static constexpr float baked_height = 32.0f; // pixels

    // Bakes the letters of the font embedded in the executable. Boot only:
    // throws if the font cannot be read.
    Font();

    // The coverage of each pixel of the bitmap of letters, 8 bits.
    std::span<const std::uint8_t> atlas() const { return atlas_; }

    // Appends the vertices (six for each letter) of `text`, in UTF-8, at `x`
    // and `y` pixels from the top left of a screen of `screen`, with letters
    // `height` pixels tall. Stops after `max_vertices` in all. Returns the
    // width of the text in pixels.
    float layout(std::string_view text, float x, float y, float height,
                 Size screen, const std::array<float, 4> &color,
                 std::vector<TextVertex> &out, std::size_t max_vertices) const;

    // The width in pixels of `text` with letters `height` tall.
    float width(std::string_view text, float height) const;

  private:
    struct Glyph {
        float x0, y0, x1, y1; // in the bitmap, in pixels
        float xoff, yoff, xoff2, yoff2;
        float advance;
    };
    std::vector<std::uint8_t> atlas_;
    std::array<Glyph, char_count> glyphs_{};
};

// The license of the embedded font, which the OFL asks to go with it.
std::string_view font_license();

} // namespace forgeexten::render
