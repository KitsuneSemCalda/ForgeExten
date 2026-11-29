#pragma once

#include "render/model.hpp"
#include "render/view.hpp"
#include "render/window.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace forgeexten::render {

// Draws models with Vulkan, into a window or into an image in memory. Model 0
// is a cube; those given at construction follow it. Construction throws;
// drawing does not.
class Renderer {
  public:
    // `validate` turns the Khronos validation layer on, if it is installed.
    Renderer(Window &window, std::uint32_t capacity, bool validate,
             std::span<const Model> models = {});
    Renderer(Size offscreen, std::uint32_t capacity, bool validate,
             std::span<const Model> models = {});
    ~Renderer();
    Renderer(const Renderer &) = delete;
    Renderer &operator=(const Renderer &) = delete;

    // False on an error that drawing cannot recover from. Recreating the
    // swapchain after a resize, and growing past the capacity, allocate.
    // Consecutive instances of one model are drawn together.
    bool draw(std::span<const Instance> instances, const Matrix &camera);

    Size size() const;

    // Offscreen only: the last frame, four bytes (RGBA) per pixel, by rows.
    std::vector<std::uint8_t> pixels() const;

    // Messages from the validation layer so far.
    int validation_messages() const;
    // Whether the validation layer is on.
    bool validating() const;
    // How many times the swapchain was recreated.
    int resizes() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace forgeexten::render
