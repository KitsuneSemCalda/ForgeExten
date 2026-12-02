#pragma once

#include "content/keys.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

struct SDL_Window;

namespace forgeexten::render {

struct Size {
    std::uint32_t width, height;
};

// A key that went down or up.
struct KeyEvent {
    content::Key key;
    bool down;
};

// The key that an SDL scancode stands for, if the game can listen to it.
std::optional<content::Key> key_from_scancode(int scancode);

// A window on the screen. It reads the keyboard and whether it was asked to
// close, and no other device.
class Window {
  public:
    // Throws when there is no video system.
    Window(const char *title, Size size);
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    // False once the window is closed or the process interrupted. Collects the
    // keys that went down or up since the last call, without repeats.
    bool poll();

    // What the last poll() found, in the order it happened.
    std::span<const KeyEvent> keys() const { return keys_; }

    Size pixels() const;
    SDL_Window *handle() const { return window_; }

  private:
    SDL_Window *window_ = nullptr;
    std::vector<KeyEvent> keys_;
};

} // namespace forgeexten::render
