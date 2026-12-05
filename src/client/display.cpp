#include "client/display.hpp"

#include "render/view.hpp"
#include "runtime/sentence.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>

namespace forgeexten::client {

Display::Display(const content::Content &content, std::uint32_t capacity,
                 std::span<const render::Model> models, bool validate)
    : window_("ForgeExten", {1280, 720}),
      renderer_(window_, render::instance_capacity(content, capacity), validate,
                models) {
    radius_.push_back(render::cube_model().radius);
    for (const render::Model &model : models) {
        radius_.push_back(model.radius);
    }
    reserve(capacity);
#ifdef FORGEEXTEN_NET
    drawn_.reserve(net::max_pieces);
#endif
    instances_.reserve(render::instance_capacity(content, capacity));
    if (content.hud || !content.messages.empty()) {
        font_.emplace();
        renderer_.use_font(*font_);
        text_.reserve(render::Renderer::max_text_vertices);
    }
}

bool Display::show(runtime::Game &game) {
    if (!window_.poll()) {
        return false;
    }
    // keys act on the entity of the player at the next tick
    for (const render::KeyEvent &key : window_.keys()) {
        game.press(key.key, key.down);
    }
    const std::uint32_t capacity = game.world().capacity();
    reserve(capacity); // does nothing unless the world has grown
    game.snapshot(views_);
    write_hud(game);
    return present(game.content(), game.camera_target(), game.scenery());
}

#ifdef FORGEEXTEN_NET
bool Display::show_remote(Client &client, const content::Content &content) {
    if (!window_.poll()) {
        return false;
    }
    for (const render::KeyEvent &key : window_.keys()) {
        client.press(key.key, key.down);
    }
    views_.clear();
    std::optional<std::array<float, 3>> target;
    // a little in the past, between what the server said (ADR 0045)
    playback_.frame(client.received(), drawn_);
    for (const net::Piece &piece : drawn_) {
        views_.push_back({ecs::Entity{piece.id, 1}, piece.type, piece.state,
                          piece.position});
        if (piece.id == client.self() && content.camera) {
            target = piece.position;
        }
    }
    write_hud(client, content);
    write_feed();
    return present(content, target, client.scenery());
}
#endif

bool Display::present(const content::Content &content,
                      const std::optional<std::array<float, 3>> &target,
                      std::span<const runtime::Scenery> scenery) {
    // the grid only widens, when entities reach an index never used
    for (const runtime::EntityView &view : views_) {
        cells_ = std::max(cells_, view.entity.index + 1);
    }
    const std::uint32_t columns = render::grid_columns(cells_);
    render::layout(content, views_, columns, instances_);
    // a wide window shows more than the range to the sides
    render::append_scenery(content, scenery, target,
                           target ? 2.0f * content.camera->range : 0.0f,
                           instances_);
    if (target) {
        // the camera of the content goes where its entity goes
        frame_ = render::around(*target, content.camera->range);
    } else {
        // the frame only grows, so that the camera does not shake
        for (const render::Instance &instance : instances_) {
            frame_.include(instance.position,
                           radius_[instance.model] * instance.size);
        }
    }
    const render::Size size = renderer_.size();
    const float aspect = size.height == 0 ? 1.0f
                                          : static_cast<float>(size.width) /
                                                static_cast<float>(size.height);
    if (!renderer_.draw(instances_, render::view_projection(frame_, aspect),
                        text_)) {
        spdlog::error("rendering failed");
        failed_ = true;
        return false;
    }
    return true;
}

void Display::write_hud(runtime::Game &game) {
    text_.clear();
    if (!font_) {
        return;
    }
    const auto entity = game.hud_entity();
    if (!entity) {
        return;
    }
    const content::Hud &hud = *game.content().hud;
    float y = 16.0f;
    for (const content::Sentence &line : hud.lines) {
        line_.clear();
        game.describe(line, *entity, static_cast<std::uint32_t>(hud.entity),
                      line_);
        draw_line(y);
    }
}

#ifdef FORGEEXTEN_NET
void Display::write_hud(const Client &client, const content::Content &content) {
    text_.clear();
    const auto values = client.hud();
    if (!font_ || !values) {
        return;
    }
    const content::Hud &hud = *content.hud;
    const auto type = static_cast<std::uint32_t>(hud.entity);
    std::size_t at = 0;
    float y = 16.0f;
    for (const content::Sentence &line : hud.lines) {
        line_.clear();
        runtime::write_sentence(
            content, line, type,
            [&](std::size_t i, content::FieldRef) { return (*values)[at + i]; },
            line_);
        at += line.refs[type].size();
        draw_line(y);
    }
}
#endif

#ifdef FORGEEXTEN_NET
void Display::write_feed() {
    feed_.step();
    if (!font_) {
        return;
    }
    constexpr float step = 30.0f;
    float y = std::max(static_cast<float>(renderer_.size().height) - 16.0f -
                           step * static_cast<float>(feed_.size()),
                       16.0f);
    for (std::size_t i = 0; i < feed_.size(); ++i) {
        line_.clear();
        const std::string_view text = feed_.line(i);
        line_.append(text.data(), text.data() + text.size());
        draw_line(y);
    }
}
#endif

void Display::draw_line(float &y) {
    const render::Size size = renderer_.size();
    constexpr float height = 24.0f;
    const std::string_view text(line_.data(), line_.size());
    font_->layout(text, 18.0f, y + 2.0f, height, size, {0.0f, 0.0f, 0.0f, 0.8f},
                  text_, render::Renderer::max_text_vertices);
    font_->layout(text, 16.0f, y, height, size, {1.0f, 1.0f, 1.0f, 1.0f}, text_,
                  render::Renderer::max_text_vertices);
    y += height + 6.0f;
}

void Display::reserve(std::uint32_t capacity) {
    views_.reserve(capacity);
    instances_.reserve(capacity);
}

} // namespace forgeexten::client
