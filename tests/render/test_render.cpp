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
    std::vector<render::Instance> cubes;
    game.snapshot(views);
    render::layout(game.content(), views, 2, cubes);
    REQUIRE(cubes.size() == 3);
    const render::Instance second = cubes[1];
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

TEST_CASE("the camera sees the whole frame, whatever its shape") {
    for (const float aspect : {0.5f, 1.0f, 2.0f}) {
        for (const std::array<float, 3> &size :
             {std::array{1.0f, 1.0f, 1.0f}, std::array{30.0f, 1.0f, 2.0f},
              std::array{2.0f, 9.0f, 30.0f}}) {
            render::Frame frame;
            frame.include({7.0f, 1.0f, -3.0f}, 0.5f);
            frame.include({7.0f + size[0], 1.0f + size[1], -3.0f + size[2]},
                          0.5f);
            const render::Matrix camera =
                render::view_projection(frame, aspect);
            for (int corner = 0; corner < 8; ++corner) {
                const auto at =
                    project(camera, (corner & 1) ? frame.high[0] : frame.low[0],
                            (corner & 2) ? frame.high[1] : frame.low[1],
                            (corner & 4) ? frame.high[2] : frame.low[2]);
                CAPTURE(aspect);
                CAPTURE(corner);
                CHECK(std::abs(at[0]) <= 1.0f);
                CHECK(std::abs(at[1]) <= 1.0f);
                CHECK(at[2] >= 0.0f);
                CHECK(at[2] <= 1.0f);
            }
        }
    }
    // up is up, and nearer is less deep
    const render::Matrix camera =
        render::view_projection(render::Frame{}, 1.0f);
    CHECK(project(camera, 0, 0.4f, 0)[1] < project(camera, 0, 0, 0)[1]);
    CHECK(project(camera, 0, 0, 0.4f)[2] < project(camera, 0, 0, -0.4f)[2]);
}

namespace {

// A square of side 1 facing the camera's side, with a green 1x1 texture, moved
// up by its node.
const char *square_json =
    R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":%B}],)"
    R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":48},)"
    R"({"buffer":0,"byteOffset":48,"byteLength":12},)"
    R"({"buffer":0,"byteOffset":60,"byteLength":%I}],)"
    R"("accessors":[{"bufferView":0,"componentType":5126,"count":4,)"
    R"("type":"VEC3","min":[-0.5,-0.5,0],"max":[0.5,0.5,0]},)"
    R"({"bufferView":1,"componentType":5123,"count":6,"type":"SCALAR"}],)"
    R"("images":[{"bufferView":2,"mimeType":"image/png"}],)"
    R"("textures":[{"source":0}],"materials":[{"pbrMetallicRoughness":)"
    R"({"baseColorTexture":{"index":0}}}],"meshes":[{"primitives":)"
    R"([{"attributes":{"POSITION":0},"indices":1,"material":0}]}],)"
    R"("nodes":[{"mesh":0,"translation":[0,0.25,0]}]})";

// 1x1, opaque green
const unsigned char green_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
    0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00, 0x00, 0x00,
    0x0d, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x60, 0xf8, 0xcf, 0xf0,
    0x1f, 0x00, 0x04, 0x00, 0x01, 0xff, 0x56, 0xc7, 0x2f, 0x0d, 0x00, 0x00,
    0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};

void append(std::vector<std::byte> &out, const void *data, std::size_t size) {
    const auto *bytes = static_cast<const std::byte *>(data);
    out.insert(out.end(), bytes, bytes + size);
}

std::vector<std::byte> square_glb(std::uint16_t last_index = 3,
                                  const std::string &replace = "",
                                  const std::string &with = "") {
    const float positions[] = {-0.5f, -0.5f, 0, 0.5f,  -0.5f, 0,
                               0.5f,  0.5f,  0, -0.5f, 0.5f,  0};
    const std::uint16_t indices[] = {0, 1, 2, 0, 2, last_index};
    std::vector<std::byte> binary;
    append(binary, positions, sizeof positions);
    append(binary, indices, sizeof indices);
    append(binary, green_png, sizeof green_png);
    binary.resize((binary.size() + 3) / 4 * 4);

    std::string json = square_json;
    const auto set = [&json](const std::string &from, const std::string &to) {
        const std::size_t at = json.find(from);
        REQUIRE(at != std::string::npos);
        json.replace(at, from.size(), to);
    };
    set("%B", std::to_string(binary.size()));
    set("%I", std::to_string(sizeof green_png));
    if (!replace.empty()) {
        set(replace, with);
    }
    json.resize((json.size() + 3) / 4 * 4, ' ');

    std::vector<std::byte> glb;
    const auto word = [&glb](std::size_t value) {
        const auto word = static_cast<std::uint32_t>(value);
        append(glb, &word, 4);
    };
    append(glb, "glTF", 4);
    word(2);
    word(12 + 8 + json.size() + 8 + binary.size());
    word(json.size());
    append(glb, "JSON", 4);
    append(glb, json.data(), json.size());
    word(binary.size());
    append(glb, "BIN\0", 4);
    append(glb, binary.data(), binary.size());
    return glb;
}

std::string model_error(const std::vector<std::byte> &glb) {
    try {
        render::parse_model(glb, "m");
    } catch (const std::exception &error) {
        return error.what();
    }
    return "";
}

} // namespace

TEST_CASE("a model is read with its node transform and texture") {
    const render::Model model = render::parse_model(square_glb(), "square");
    REQUIRE(model.parts.size() == 1);
    const render::Part &part = model.parts.front();
    REQUIRE(part.vertices.size() == 4);
    CHECK(part.indices == std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3});
    CHECK(part.vertices[0].position[1] == -0.25f);
    CHECK(part.texture.rgba == std::vector<std::uint8_t>{0, 255, 0, 255});
    CHECK(model.radius == 0.75f);
}

TEST_CASE("a broken or unsupported model is refused, never read past") {
    const struct {
        const char *from, *to, *expected;
    } cases[] = {
        {R"("count":4)", R"("count":400)", "not valid"},
        {R"("count":6)", R"("count":5)", "incomplete triangle"},
        {R"({"attributes":{"POSITION":0},"indices":1,"material":0})", "",
         "no mesh"},
        {R"("POSITION":0)", R"("NORMAL":0)", "no positions"},
        {R"({"byteLength":)", R"({"uri":"x.bin","byteLength":)",
         "another file"},
        {R"("asset")", R"("extensionsRequired":["x"],"asset")", "extension"},
        {R"("mesh":0,)", R"("mesh":0,"children":[0],)", "model m"},
    };
    for (const auto &test : cases) {
        CAPTURE(test.to);
        const std::string error =
            model_error(square_glb(3, test.from, test.to));
        CAPTURE(error);
        CHECK(error.find(test.expected) != std::string::npos);
    }
    CHECK_FALSE(model_error(square_glb(9)).empty()); // index out of range

    // truncations and random damage: refused or read, but never out of bounds
    const std::vector<std::byte> good = square_glb();
    for (std::size_t size = 0; size < good.size(); ++size) {
        const std::vector<std::byte> cut(
            good.begin(), good.begin() + static_cast<std::ptrdiff_t>(size));
        CHECK_FALSE(model_error(cut).empty());
    }
    std::uint32_t state = 1;
    for (int i = 0; i < 5000; ++i) {
        std::vector<std::byte> damaged = good;
        for (int k = 0; k < 4; ++k) {
            state = state * 1103515245u + 12345u;
            damaged[(state >> 8) % damaged.size()] ^=
                static_cast<std::byte>(state >> 24);
        }
        model_error(damaged);
    }
}

TEST_CASE("the models of the realm load, and entities stand where they say") {
    const content::Content content =
        script::load_packages("tests/fixtures/realm/packages");
    CHECK(content.models.size() == 14);
    for (const content::Model &model : content.models) {
        CAPTURE(model.name);
        CHECK_NOTHROW(render::load_model(model.path));
    }
    runtime::Game game(content, 64);
    game.load(0);
    std::vector<runtime::EntityView> views;
    std::vector<render::Instance> instances;
    game.snapshot(views);
    render::layout(game.content(), views, 4, instances);
    REQUIRE(instances.size() == views.size());
    for (std::size_t i = 0; i < views.size(); ++i) {
        REQUIRE(views[i].position.has_value());
        CHECK(instances[i].position == *views[i].position);
        const auto look = content.entities[views[i].type].look;
        CHECK(instances[i].model == (look ? *look + 1 : 0));
    }
}

// The tests below need a Vulkan 1.3 driver; a software one is enough.

TEST_CASE("a cube is drawn offscreen with no validation message") {
    render::Renderer renderer(render::Size{64, 64}, 1, true);
    CHECK(renderer.validating());
    const std::vector<render::Instance> cubes = {
        {{0.0f, 0.0f, 0.0f}, 1.0f, {1.0f, 0.0f, 0.0f, 1.0f}, 0},
        {{50.0f, 0.0f, 0.0f},
         1.0f,
         {0.0f, 1.0f, 0.0f, 1.0f},
         0}, // grows, unseen
    };
    REQUIRE(
        renderer.draw(cubes, render::view_projection(render::Frame{}, 1.0f)));
    REQUIRE(
        renderer.draw(cubes, render::view_projection(render::Frame{}, 1.0f)));
    const std::vector<std::uint8_t> pixels = renderer.pixels();
    REQUIRE(pixels.size() == 64 * 64 * 4);
    const std::size_t middle = (32 * 64 + 32) * 4;
    CHECK(pixels[middle] > 100); // red
    CHECK(pixels[middle + 1] == 0);
    CHECK(pixels[0] < 30); // background
    CHECK(pixels[2] < 30);
    CHECK(renderer.validation_messages() == 0);
}

TEST_CASE("a model is drawn offscreen with its texture") {
    const std::vector<render::Model> models = {
        render::parse_model(square_glb(), "square")};
    render::Renderer renderer(render::Size{64, 64}, 4, true, models);
    const std::vector<render::Instance> instances = {
        {{0.0f, -0.25f, 0.0f}, 1.0f, {1.0f, 1.0f, 1.0f, 1.0f}, 1}};
    REQUIRE(renderer.draw(instances,
                          render::view_projection(render::Frame{}, 1.0f)));
    const std::vector<std::uint8_t> pixels = renderer.pixels();
    const std::size_t middle = (32 * 64 + 32) * 4;
    CHECK(pixels[middle] == 0); // green, from the texture
    CHECK(pixels[middle + 1] > 100);
    CHECK(pixels[middle + 2] == 0);
    CHECK(renderer.validation_messages() == 0);
}

TEST_CASE("a window is drawn on and survives a resize") {
    // SDL's driver without a screen
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    {
        render::Window window("test", {64, 64});
        render::Renderer renderer(window, 4, true);
        const std::vector<render::Instance> cubes = {
            {{0.0f, 0.0f, 0.0f}, 1.0f, {1.0f, 1.0f, 1.0f, 1.0f}, 0}};
        const auto camera = render::view_projection(render::Frame{}, 1.0f);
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

TEST_CASE("text is drawn over the picture, and only after the font is given") {
    const render::Size size{160, 64};
    const render::Matrix camera =
        render::view_projection(render::Frame{}, 160.0f / 64.0f);
    const render::Font font;
    std::vector<render::TextVertex> text;
    text.reserve(render::Renderer::max_text_vertices);
    font.layout("HUD 100", 4.0f, 4.0f, 32.0f, size, {1.0f, 1.0f, 0.0f, 1.0f},
                text, render::Renderer::max_text_vertices);
    REQUIRE(text.size() >= 6 * 6);

    const auto lit = [&](const std::vector<std::uint8_t> &pixels) {
        // pixels that are neither the clear color nor close to it
        std::size_t count = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            const int red = pixels[i];
            const int green = pixels[i + 1];
            count += red > 128 && green > 128; // yellow: the text
        }
        return count;
    };

    render::Renderer renderer(size, 1, true);
    CHECK(renderer.validating());
    // before use_font, text is left out
    REQUIRE(renderer.draw({}, camera, text));
    CHECK(lit(renderer.pixels()) == 0);

    renderer.use_font(font);
    REQUIRE(renderer.draw({}, camera, text));
    const auto yellow = lit(renderer.pixels());
    CHECK(yellow > 150); // letters 32 pixels tall cover far more than this
    // the middle of the picture, away from the text, is the clear color
    const std::vector<std::uint8_t> pixels = renderer.pixels();
    const std::size_t corner =
        ((size.height - 2) * size.width + size.width - 2) * 4;
    CHECK(pixels[corner] < 40);
    CHECK(pixels[corner + 1] < 40);
    // the same text twice is the same picture
    REQUIRE(renderer.draw({}, camera, text));
    CHECK(lit(renderer.pixels()) == yellow);
    // no text, no letters again
    REQUIRE(renderer.draw({}, camera));
    CHECK(lit(renderer.pixels()) == 0);
    CHECK(renderer.validation_messages() == 0);
}

TEST_CASE("text past the limit is cut and does not break the frame") {
    render::Renderer renderer(render::Size{64, 64}, 1, true);
    const render::Font font;
    renderer.use_font(font);
    std::vector<render::TextVertex> text(
        render::Renderer::max_text_vertices * 2,
        render::TextVertex{{0, 0}, {0, 0}, {1, 1, 1, 1}});
    REQUIRE(renderer.draw({}, render::view_projection(render::Frame{}, 1.0f),
                          text));
    CHECK(renderer.validation_messages() == 0);
}

TEST_CASE("scenery is drawn near the camera, where its pieces are") {
    const std::string source = R"(
        register.scenery("t:stone", { radius = 0.25, cell = 2 })
        register.scene("t:s", { scenery = {
            { type = "t:stone", x = 0, y = 3, z = 0, width = 40, depth = 40,
              density = 1 },
        } })
    )";
    runtime::Game game(script::load_script(source), 4);
    game.load(0);
    std::vector<render::Instance> out;
    const auto draw = [&](std::optional<std::array<float, 3>> center,
                          float reach) {
        out.clear();
        render::append_scenery(game.content(), game.scenery(), center, reach,
                               out);
        return out.size();
    };
    const runtime::Scenery &layer = game.scenery()[0];
    CHECK(draw(std::nullopt, 0.0f) == 400);
    CHECK(out[0].position[0] == layer.position(0)[0]);
    CHECK(out[0].position[1] == 3.0f);
    CHECK(out[0].position[2] == layer.position(0)[1]);
    CHECK(out[0].size == 0.5f);
    CHECK(out[0].model == 0);
    // cells 4 to 6 along each side
    CHECK(draw(std::array{11.0f, 0.0f, 11.0f}, 2.0f) == 9);
    for (const render::Instance &instance : out) {
        CHECK(instance.position[0] > 8.0f);
        CHECK(instance.position[0] < 14.0f);
    }
    CHECK(draw(std::array{0.0f, 0.0f, 0.0f}, 3.0f) == 4); // a corner
    CHECK(draw(std::array{-100.0f, 0.0f, 5.0f}, 3.0f) == 0);
    CHECK(draw(std::array{500.0f, 0.0f, 500.0f}, 3.0f) == 0);
}

TEST_CASE("scenery past what is drawn at once is left out") {
    const std::string source = R"(
        register.scenery("t:stone", { cell = 1 })
        register.scene("t:s", { scenery = {
            { type = "t:stone", width = 300, depth = 300, density = 1 },
        } })
    )";
    runtime::Game game(script::load_script(source), 4);
    game.load(0);
    std::vector<render::Instance> out;
    render::append_scenery(game.content(), game.scenery(), std::nullopt, 0.0f,
                           out);
    CHECK(out.size() == render::max_scenery_pieces);
}

TEST_CASE("room for what is drawn is known at boot, scenery included") {
    CHECK(render::instance_capacity(two_types(), 64) == 64);
    const content::Content content = script::load_script(R"(
        register.scenery("t:stone", { cell = 1 })
        register.scene("t:s", { scenery = {
            { type = "t:stone", width = 300, depth = 300, density = 1 },
        } })
    )");
    const std::uint32_t room = render::instance_capacity(content, 64);
    CHECK(room == 64 + render::max_scenery_pieces);
    // as much scenery as is ever appended fits, with the entities
    runtime::Game game(content, 4);
    game.load(0);
    std::vector<render::Instance> out(64);
    out.reserve(room);
    const auto *data = out.data();
    render::append_scenery(game.content(), game.scenery(), std::nullopt, 0.0f,
                           out);
    CHECK(out.size() == room);
    CHECK(out.data() == data);
}
