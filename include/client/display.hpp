#pragma once

// The window of `run --window` and of `join --window`.

#ifdef FORGEEXTEN_NET
#include "client/client.hpp"
#include "client/playback.hpp"
#include "render/feed.hpp"
#endif
#include "render/font.hpp"
#include "render/renderer.hpp"
#include "runtime/game.hpp"

#include <spdlog/fmt/fmt.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace forgeexten::client {

// A window showing the world. Built at boot, so it may throw.
class Display {
  public:
    Display(const content::Content &content, std::uint32_t capacity,
            std::span<const render::Model> models, bool validate);

    // False when the window was closed or can no longer be drawn.
    bool show(runtime::Game &game);

#ifdef FORGEEXTEN_NET
    // The same for a player of a server: what the server last said, and the
    // keys go to the server.
    bool show_remote(Client &client, const content::Content &content);

    // A line of what the server said, shown for a while.
    void hear(std::string_view text) { feed_.add(text); }
#endif

    bool failed() const { return failed_; }

  private:
    // Draws views_ and the scenery, with the camera at `target` if there is
    // one.
    bool present(const content::Content &content,
                 const std::optional<std::array<float, 3>> &target,
                 std::span<const runtime::Scenery> scenery);
    // The lines of the hud, with the values of now, in the top left corner and
    // over a shadow so that they can be read over any picture.
    void write_hud(runtime::Game &game);
#ifdef FORGEEXTEN_NET
    // The same with the values that the server told.
    void write_hud(const Client &client, const content::Content &content);
#endif
#ifdef FORGEEXTEN_NET
    // The last lines said, from the bottom left corner up.
    void write_feed();
#endif
    // Adds line_ to text_ at `y`, over a shadow, and moves `y` to the next.
    void draw_line(float &y);
    void reserve(std::uint32_t capacity);

    render::Window window_;
    render::Renderer renderer_;
    std::vector<runtime::EntityView> views_;
#ifdef FORGEEXTEN_NET
    Playback playback_;
    render::Feed feed_;
    std::vector<net::Piece> drawn_;
#endif
    std::vector<render::Instance> instances_;
    std::vector<float> radius_; // per model
    render::Frame frame_;
    std::optional<render::Font> font_;     // only with a hud
    std::vector<render::TextVertex> text_; // the hud, as drawn
    fmt::memory_buffer line_;
    std::uint32_t cells_ = 1;
    bool failed_ = false;
};

} // namespace forgeexten::client
