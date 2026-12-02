#include "render/font.hpp"

#include <stb_truetype.h>

#include <stdexcept>

namespace forgeexten::render {

namespace {

// The files of assets/fonts, made into arrays by xmake. Each ends in a zero
// byte, which is not part of the file.
constexpr unsigned char font_bytes[] = {
#include "LiberationSans-Regular.ttf.h"
};
constexpr char license_bytes[] = {
#include "LiberationSans-LICENSE.txt.h"
};

// The next code point of a UTF-8 text, or a question mark for what is not well
// formed or is not Latin-1.
std::uint32_t next_code_point(std::string_view text, std::size_t &at) {
    const auto byte = [&](std::size_t i) {
        return static_cast<unsigned char>(text[i]);
    };
    const unsigned char first = byte(at++);
    if (first < 0x80) {
        return first;
    }
    // a two-byte sequence is Latin-1 from 0xC2 and 0xC3
    if ((first == 0xC2 || first == 0xC3) && at < text.size() &&
        (byte(at) & 0xC0) == 0x80) {
        const std::uint32_t code =
            (static_cast<std::uint32_t>(first & 0x1F) << 6) | (byte(at) & 0x3F);
        ++at;
        return code;
    }
    // skip the rest of a longer sequence
    while (at < text.size() && (byte(at) & 0xC0) == 0x80) {
        ++at;
    }
    return '?';
}

} // namespace

std::string_view font_license() {
    return {license_bytes, sizeof(license_bytes) - 1};
}

Font::Font() {
    atlas_.assign(std::size_t{atlas_side} * atlas_side, 0);
    std::array<stbtt_bakedchar, char_count> baked{};
    const int used = stbtt_BakeFontBitmap(
        font_bytes, 0, baked_height, atlas_.data(),
        static_cast<int>(atlas_side), static_cast<int>(atlas_side), first_char,
        char_count, baked.data());
    // a negative result is how many letters fit, and a baked font that did not
    // fit would lose letters
    if (used <= 0) {
        throw std::runtime_error("the embedded font could not be baked");
    }
    for (std::size_t i = 0; i < baked.size(); ++i) {
        glyphs_[i] = {static_cast<float>(baked[i].x0),
                      static_cast<float>(baked[i].y0),
                      static_cast<float>(baked[i].x1),
                      static_cast<float>(baked[i].y1),
                      baked[i].xoff,
                      baked[i].yoff,
                      baked[i].xoff,
                      baked[i].yoff,
                      baked[i].xadvance};
    }
}

float Font::width(std::string_view text, float height) const {
    const float scale = height / baked_height;
    float total = 0.0f;
    for (std::size_t at = 0; at < text.size();) {
        std::uint32_t code = next_code_point(text, at);
        if (code < first_char || code >= first_char + char_count) {
            code = '?';
        }
        total += glyphs_[code - first_char].advance * scale;
    }
    return total;
}

float Font::layout(std::string_view text, float x, float y, float height,
                   Size screen, const std::array<float, 4> &color,
                   std::vector<TextVertex> &out,
                   std::size_t max_vertices) const {
    const float scale = height / baked_height;
    const float to_x = 2.0f / static_cast<float>(screen.width);
    const float to_y = 2.0f / static_cast<float>(screen.height);
    const float atlas = static_cast<float>(atlas_side);
    // baked letters hang from a baseline at their own height of `baked_height`
    const float baseline = y + height * 0.8f;
    float pen = x;
    for (std::size_t at = 0; at < text.size();) {
        std::uint32_t code = next_code_point(text, at);
        if (code < first_char || code >= first_char + char_count) {
            code = '?';
        }
        const Glyph &glyph = glyphs_[code - first_char];
        if (glyph.x1 > glyph.x0 && out.size() + 6 <= max_vertices) {
            const float left = pen + glyph.xoff * scale;
            const float top = baseline + glyph.yoff * scale;
            const float right = left + (glyph.x1 - glyph.x0) * scale;
            const float bottom = top + (glyph.y1 - glyph.y0) * scale;
            const auto corner = [&](float px, float py, float u, float v) {
                return TextVertex{{px * to_x - 1.0f, py * to_y - 1.0f},
                                  {u / atlas, v / atlas},
                                  color};
            };
            const TextVertex a = corner(left, top, glyph.x0, glyph.y0);
            const TextVertex b = corner(right, top, glyph.x1, glyph.y0);
            const TextVertex c = corner(right, bottom, glyph.x1, glyph.y1);
            const TextVertex d = corner(left, bottom, glyph.x0, glyph.y1);
            for (const TextVertex &vertex : {a, b, c, a, c, d}) {
                out.push_back(vertex);
            }
        }
        pen += glyph.advance * scale;
    }
    return pen - x;
}

} // namespace forgeexten::render
