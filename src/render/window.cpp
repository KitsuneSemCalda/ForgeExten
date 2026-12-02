#include "render/window.hpp"

#include <SDL3/SDL.h>
#include <spdlog/spdlog.h>

#include <stdexcept>
#include <string>

namespace forgeexten::render {

namespace {

constexpr int max_events_per_poll = 256;

} // namespace

std::optional<content::Key> key_from_scancode(int scancode) {
    using content::Key;
    if (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z) {
        return static_cast<Key>(static_cast<int>(Key::a) +
                                (scancode - SDL_SCANCODE_A));
    }
    if (scancode >= SDL_SCANCODE_1 && scancode <= SDL_SCANCODE_9) {
        return static_cast<Key>(static_cast<int>(Key::d1) +
                                (scancode - SDL_SCANCODE_1));
    }
    switch (scancode) {
    case SDL_SCANCODE_0:
        return Key::d0;
    case SDL_SCANCODE_SPACE:
        return Key::space;
    case SDL_SCANCODE_LEFT:
        return Key::left;
    case SDL_SCANCODE_RIGHT:
        return Key::right;
    case SDL_SCANCODE_UP:
        return Key::up;
    case SDL_SCANCODE_DOWN:
        return Key::down;
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT:
        return Key::shift;
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL:
        return Key::ctrl;
    case SDL_SCANCODE_RETURN:
        return Key::enter;
    case SDL_SCANCODE_ESCAPE:
        return Key::escape;
    default:
        return std::nullopt;
    }
}

Window::Window(const char *title, Size size) {
    keys_.reserve(max_events_per_poll);
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        throw std::runtime_error(std::string("no video: ") + SDL_GetError());
    }
    window_ = SDL_CreateWindow(title, static_cast<int>(size.width),
                               static_cast<int>(size.height),
                               SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE |
                                   SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (window_ == nullptr) {
        const std::string error = SDL_GetError();
        SDL_Quit();
        throw std::runtime_error("no window: " + error);
    }
    spdlog::info("window on {}", SDL_GetCurrentVideoDriver());
}

Window::~Window() {
    SDL_DestroyWindow(window_);
    SDL_Quit();
}

bool Window::poll() {
    keys_.clear();
    SDL_Event event;
    for (int i = 0; i < max_events_per_poll && SDL_PollEvent(&event); ++i) {
        if (event.type == SDL_EVENT_QUIT) {
            return false;
        }
        if ((event.type == SDL_EVENT_KEY_DOWN ||
             event.type == SDL_EVENT_KEY_UP) &&
            !event.key.repeat) {
            if (const auto key = key_from_scancode(event.key.scancode)) {
                keys_.push_back({*key, event.key.down});
            }
        }
    }
    return true;
}

Size Window::pixels() const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window_, &width, &height);
    return {static_cast<std::uint32_t>(width),
            static_cast<std::uint32_t>(height)};
}

} // namespace forgeexten::render
