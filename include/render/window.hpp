#pragma once

#include <cstdint>

struct SDL_Window;

namespace forgeexten::render {

struct Size {
    std::uint32_t width, height;
};

// A window on the screen. It reads no keyboard or other device: only whether it
// was asked to close.
class Window {
  public:
    // Throws when there is no video system.
    Window(const char *title, Size size);
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    // False once the window is closed or the process interrupted.
    bool poll();

    Size pixels() const;
    SDL_Window *handle() const { return window_; }

  private:
    SDL_Window *window_ = nullptr;
};

} // namespace forgeexten::render
