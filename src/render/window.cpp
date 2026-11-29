#include "render/window.hpp"

#include <SDL3/SDL.h>
#include <spdlog/spdlog.h>

#include <stdexcept>
#include <string>

namespace forgeexten::render {

namespace {

constexpr int max_events_per_poll = 256;

} // namespace

Window::Window(const char *title, Size size) {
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
    SDL_Event event;
    for (int i = 0; i < max_events_per_poll && SDL_PollEvent(&event); ++i) {
        if (event.type == SDL_EVENT_QUIT) {
            return false;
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
