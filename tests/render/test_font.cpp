#include <doctest/doctest.h>

#include "render/font.hpp"

#include <algorithm>
#include <string>
#include <vector>

using namespace forgeexten;

// The letters of the HUD, baked from the embedded font (ADR 0032).

namespace {
const render::Size screen{800, 600};
const std::array<float, 4> white{1.0f, 1.0f, 1.0f, 1.0f};
} // namespace

TEST_CASE("the embedded font bakes letters with some coverage") {
    const render::Font font;
    const auto atlas = font.atlas();
    REQUIRE(atlas.size() ==
            std::size_t{render::Font::atlas_side} * render::Font::atlas_side);
    const auto lit = std::ranges::count_if(
        atlas, [](std::uint8_t pixel) { return pixel > 128; });
    CHECK(lit > 5000); // 224 letters have far more than this
    CHECK(std::ranges::any_of(atlas, [](std::uint8_t p) { return p == 0; }));
}

TEST_CASE("a letter is two triangles, a space is none") {
    const render::Font font;
    std::vector<render::TextVertex> out;
    out.reserve(64);
    font.layout("A", 10.0f, 10.0f, 20.0f, screen, white, out, 64);
    CHECK(out.size() == 6);
    out.clear();
    font.layout(" ", 10.0f, 10.0f, 20.0f, screen, white, out, 64);
    CHECK(out.empty());
    out.clear();
    font.layout("Vida 10", 10.0f, 10.0f, 20.0f, screen, white, out, 64);
    CHECK(out.size() == 6 * 6); // six visible characters
}

TEST_CASE("the screen position becomes clip space, y down") {
    const render::Font font;
    std::vector<render::TextVertex> out;
    out.reserve(8);
    font.layout("I", 0.0f, 0.0f, 32.0f, screen, white, out, 8);
    REQUIRE(out.size() == 6);
    for (const render::TextVertex &vertex : out) {
        CHECK(vertex.position[0] >= -1.0f);
        CHECK(vertex.position[0] < 0.0f); // near the left edge
        CHECK(vertex.position[1] >= -1.0f);
        CHECK(vertex.position[1] < 0.0f); // near the top edge
        CHECK(vertex.uv[0] >= 0.0f);
        CHECK(vertex.uv[0] <= 1.0f);
        CHECK(vertex.uv[1] >= 0.0f);
        CHECK(vertex.uv[1] <= 1.0f);
    }
    out.clear();
    font.layout("I", 700.0f, 500.0f, 32.0f, screen, white, out, 8);
    CHECK(out[0].position[0] > 0.5f);
    CHECK(out[0].position[1] > 0.5f);
}

TEST_CASE("accents of Latin-1 are letters and what is not is a question mark") {
    const render::Font font;
    std::vector<render::TextVertex> out;
    out.reserve(64);
    // é, ã and ç are two bytes in UTF-8
    font.layout("é ã ç", 0.0f, 0.0f, 20.0f, screen, white, out, 64);
    CHECK(out.size() == 3 * 6);
    // the euro sign is three bytes and not Latin-1: one question mark
    std::vector<render::TextVertex> euro, question;
    euro.reserve(16);
    question.reserve(16);
    font.layout("\xE2\x82\xAC", 0.0f, 0.0f, 20.0f, screen, white, euro, 16);
    font.layout("?", 0.0f, 0.0f, 20.0f, screen, white, question, 16);
    REQUIRE(euro.size() == 6);
    CHECK(euro[0].uv == question[0].uv);
    // text that is cut short in the middle of a sequence does not read past it
    std::vector<render::TextVertex> cut;
    cut.reserve(16);
    font.layout("\xC3", 0.0f, 0.0f, 20.0f, screen, white, cut, 16);
    font.layout("\xE2\x82", 0.0f, 0.0f, 20.0f, screen, white, cut, 16);
    CHECK(cut.size() <= 12);
}

TEST_CASE("the width grows with the text and the height, and layout agrees") {
    const render::Font font;
    CHECK(font.width("", 20.0f) == 0.0f);
    CHECK(font.width("ab", 20.0f) > font.width("a", 20.0f));
    CHECK(font.width("ab", 40.0f) ==
          doctest::Approx(2.0f * font.width("ab", 20.0f)));
    std::vector<render::TextVertex> out;
    out.reserve(32);
    CHECK(font.layout("Vida", 5.0f, 5.0f, 20.0f, screen, white, out, 32) ==
          doctest::Approx(font.width("Vida", 20.0f)));
}

TEST_CASE("layout stops at the limit it is given and does not grow past it") {
    const render::Font font;
    std::vector<render::TextVertex> out;
    out.reserve(12);
    font.layout("abcdefghij", 0.0f, 0.0f, 20.0f, screen, white, out, 12);
    CHECK(out.size() == 12);
    CHECK(out.capacity() == 12);
}

TEST_CASE("the license of the font goes with the executable") {
    const std::string_view text = render::font_license();
    CHECK(text.find("SIL OPEN FONT LICENSE Version 1.1") !=
          std::string_view::npos);
    CHECK(text.find("Reserved Font Name Liberation") != std::string_view::npos);
    CHECK(text.find("Red Hat") != std::string_view::npos);
}
