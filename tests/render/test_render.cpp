#include <doctest/doctest.h>

#include "render/renderer.hpp"
#include "render/view.hpp"
#include "runtime/game.hpp"
#include "script/script.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <vector>

using namespace forgeexten;

namespace {

content::Content two_types() {
    return script::load_script(R"(
        register.machine("t:m", { initial = "a",
            states = { a = { on = { ["t:go"] = "b" } }, b = {} } })
        register.entity("t:x", { components = {}, machine = "t:m" })
        register.entity("t:y", { components = {} })
    )");
}

// Where a point lands: normalized device coordinates.
std::array<float, 3> project(const render::Matrix &m, float x, float y,
                             float z) {
    std::array<float, 4> clip{};
    for (std::size_t row = 0; row < 4; ++row) {
        clip[row] = m[row] * x + m[4 + row] * y + m[8 + row] * z + m[12 + row];
    }
    REQUIRE(clip[3] > 0.0f);
    return {clip[0] / clip[3], clip[1] / clip[3], clip[2] / clip[3]};
}

} // namespace

TEST_CASE("the snapshot lists every entity with its type and state") {
    runtime::Game game(two_types(), 4);
    const ecs::Entity x = game.spawn(0);
    const ecs::Entity y = game.spawn(1);
    game.send(0, x);

    std::vector<runtime::EntityView> views;
    game.snapshot(views);
    REQUIRE(views.size() == 2);
    CHECK(views[0].entity == x);
    CHECK(views[0].type == 0);
    CHECK(views[0].state == 1);
    CHECK(views[1].entity == y);
    CHECK(views[1].type == 1);
    CHECK(views[1].state == 0);

    game.world().destroy(x).value();
    game.snapshot(views);
    CHECK(views.size() == 1);
}

TEST_CASE("an entity keeps its cell, its type gives the color and its state "
          "the shade") {
    CHECK(render::grid_columns(1) == 1);
    CHECK(render::grid_columns(16) == 4);
    CHECK(render::grid_columns(17) == 5);

    runtime::Game game(two_types(), 4);
    const ecs::Entity first = game.spawn(0);
    game.spawn(0);
    game.spawn(1);
    std::vector<runtime::EntityView> views;
    std::vector<render::Cube> cubes;
    game.snapshot(views);
    render::layout(game.content(), views, 2, cubes);
    REQUIRE(cubes.size() == 3);
    const render::Cube second = cubes[1];
    CHECK(cubes[0].color == second.color);
    CHECK(cubes[2].color != second.color);
    CHECK(cubes[0].position != second.position);

    game.send(0, first);
    game.snapshot(views);
    render::layout(game.content(), views, 2, cubes);
    CHECK(cubes[0].color != second.color);

    game.world().destroy(first).value();
    game.snapshot(views);
    render::layout(game.content(), views, 2, cubes);
    CHECK(cubes[0].position == second.position);
}

TEST_CASE("the camera sees the whole grid, whatever the shape of the picture") {
    for (const std::uint32_t columns : {1u, 4u, 20u}) {
        for (const float aspect : {0.5f, 1.0f, 2.0f}) {
            const render::Matrix camera =
                render::view_projection(columns, aspect);
            const float edge = static_cast<float>(columns) * 0.75f;
            for (const float x : {-edge, edge}) {
                for (const float z : {-edge, edge}) {
                    const auto at = project(camera, x, 0.0f, z);
                    CAPTURE(columns);
                    CAPTURE(aspect);
                    CHECK(std::abs(at[0]) <= 1.0f);
                    CHECK(std::abs(at[1]) <= 1.0f);
                    CHECK(at[2] >= 0.0f);
                    CHECK(at[2] <= 1.0f);
                }
            }
            // up is up, and nearer is less deep
            CHECK(project(camera, 0, 1, 0)[1] < project(camera, 0, 0, 0)[1]);
            CHECK(project(camera, 0, 0, 0.5f)[2] <
                  project(camera, 0, 0, -0.5f)[2]);
        }
    }
}

// The two tests below need a Vulkan 1.3 driver; a software one is enough.

TEST_CASE("a cube is drawn offscreen with no validation message") {
    render::Renderer renderer(render::Size{64, 64}, 1, true);
    CHECK(renderer.validating());
    const std::vector<render::Cube> cubes = {
        {{0.0f, 0.0f, 0.0f}, 1.0f, {1.0f, 0.0f, 0.0f, 1.0f}},
        {{50.0f, 0.0f, 0.0f}, 1.0f, {0.0f, 1.0f, 0.0f, 1.0f}}, // grows, unseen
    };
    REQUIRE(renderer.draw(cubes, render::view_projection(1, 1.0f)));
    REQUIRE(renderer.draw(cubes, render::view_projection(1, 1.0f)));
    const std::vector<std::uint8_t> pixels = renderer.pixels();
    REQUIRE(pixels.size() == 64 * 64 * 4);
    const std::size_t middle = (32 * 64 + 32) * 4;
    CHECK(pixels[middle] > 100); // red
    CHECK(pixels[middle + 1] == 0);
    CHECK(pixels[0] < 30); // background
    CHECK(pixels[2] < 30);
    CHECK(renderer.validation_messages() == 0);
}

TEST_CASE("a window is drawn on and survives a resize") {
    // SDL's driver without a screen
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    {
        render::Window window("test", {64, 64});
        render::Renderer renderer(window, 4, true);
        const std::vector<render::Cube> cubes = {
            {{0.0f, 0.0f, 0.0f}, 1.0f, {1.0f, 1.0f, 1.0f, 1.0f}}};
        const auto camera = render::view_projection(1, 1.0f);
        for (int i = 0; i < 8; ++i) {
            CHECK(window.poll());
            REQUIRE(renderer.draw(cubes, camera));
        }
        REQUIRE(SDL_SetWindowSize(window.handle(), 96, 80));
        REQUIRE(SDL_SyncWindow(window.handle()));
        for (int i = 0; i < 8; ++i) {
            window.poll();
            REQUIRE(renderer.draw(cubes, camera));
        }
        CHECK(renderer.size().width == 96);
        CHECK(renderer.size().height == 80);
        CHECK(renderer.resizes() >= 1);
        CHECK(renderer.validation_messages() == 0);

        SDL_Event quit{};
        quit.type = SDL_EVENT_QUIT;
        REQUIRE(SDL_PushEvent(&quit));
        CHECK_FALSE(window.poll());
    }
    SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
}
