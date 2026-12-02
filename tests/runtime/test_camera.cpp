#include <doctest/doctest.h>

#include "render/view.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"

#include <array>
#include <cmath>
#include <string>

using namespace forgeexten;

// A camera that follows an entity of the content (ADR 0031).

namespace {

const std::string field_script = R"(
register.machine("t:m", { initial = "a", states = { a = {} } })
register.entity("t:hero", { components = { ["engine:position"] = {} }, machine = "t:m" })
register.camera("t:cam", { follow = "t:hero", range = 12 })
register.scene("t:s", { entities = {
    { name = "first", type = "t:hero", values = { ["engine:position"] = { x = 3, y = 1, z = -4 } } },
    { name = "second", type = "t:hero", values = { ["engine:position"] = { x = 50 } } },
} })
)";

std::string error_of(const std::string &source) {
    try {
        script::load_script(source);
    } catch (const std::exception &error) {
        return error.what();
    }
    return "";
}

} // namespace

TEST_CASE("the camera target is the position of the first entity of the type") {
    runtime::Game game(script::load_script(field_script), 8);
    game.load(0);
    const std::vector<ecs::Entity> made = game.spawned();
    const auto target = game.camera_target();
    REQUIRE(target.has_value());
    CHECK((*target)[0] == 3.0f);
    CHECK((*target)[1] == 1.0f);
    CHECK((*target)[2] == -4.0f);
    REQUIRE(game.world().destroy(made[0]).has_value());
    CHECK((*game.camera_target())[0] == 50.0f); // the next one
    REQUIRE(game.world().destroy(made[1]).has_value());
    CHECK(game.camera_target() == std::nullopt);
}

TEST_CASE("without a camera there is no target") {
    runtime::Game game(
        script::load_script("register.entity('t:e', { components = { "
                            "['engine:position'] = {} } })"),
        4);
    CHECK(game.camera_target() == std::nullopt);
}

TEST_CASE("the frame around a point shows that point in the middle") {
    const std::array<float, 3> center{3.0f, 1.0f, -4.0f};
    const render::Frame frame = render::around(center, 12.0f);
    CHECK(frame.low[0] == doctest::Approx(-9.0f));
    CHECK(frame.high[2] == doctest::Approx(8.0f));
    const render::Matrix m = render::view_projection(frame, 16.0f / 9.0f);
    const auto clip = [&](const std::array<float, 3> &p) {
        std::array<float, 4> out{};
        for (std::size_t row = 0; row < 4; ++row) {
            out[row] = m[12 + row];
            for (std::size_t column = 0; column < 3; ++column) {
                out[row] += m[column * 4 + row] * p[column];
            }
        }
        return std::array<float, 2>{out[0] / out[3], out[1] / out[3]};
    };
    const auto middle = clip(center);
    CHECK(middle[0] == doctest::Approx(0.0f).epsilon(1.0e-4));
    CHECK(middle[1] == doctest::Approx(0.0f).epsilon(1.0e-4));
    // the edges of the range are inside the picture
    const auto side = clip({center[0] + 12.0f, center[1], center[2]});
    CHECK(std::abs(side[0]) < 1.0f);
    const auto back = clip({center[0], center[1], center[2] - 12.0f});
    CHECK(std::abs(back[1]) < 1.0f);
}

TEST_CASE("the camera is checked at boot") {
    const std::string base = R"(
register.entity("t:hero", { components = { ["engine:position"] = {} } })
register.entity("t:rock", { components = {} })
)";
    CHECK(error_of(base + "register.camera('t:c', { follow = 't:hero' })")
              .empty());
    CHECK(error_of(base + "register.camera('t:c', { follow = 't:nobody' })")
              .find("unknown entity") != std::string::npos);
    CHECK(error_of(base + "register.camera('t:c', { follow = 't:rock' })")
              .find("needs engine:position") != std::string::npos);
    for (const char *range : {"0", "-3", "100000"}) {
        CAPTURE(range);
        CHECK(error_of(base +
                       "register.camera('t:c', { follow = 't:hero', "
                       "range = " +
                       range + " })")
                  .find("range must be") != std::string::npos);
    }
    CHECK(error_of(base + "register.camera('t:c', { follow = 't:hero' })"
                          "register.camera('t:d', { follow = 't:hero' })")
              .find("only one camera") != std::string::npos);
}
