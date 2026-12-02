#include "render/renderer.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <spdlog/spdlog.h>
#include <vulkan/vulkan_raii.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>

namespace forgeexten::render {

namespace {

// generated from shaders/ by the build
constexpr unsigned char vertex_code[] = {
#include "model.vert.spv.h"
};
constexpr unsigned char fragment_code[] = {
#include "model.frag.spv.h"
};
constexpr unsigned char text_vertex_code[] = {
#include "text.vert.spv.h"
};
constexpr unsigned char text_fragment_code[] = {
#include "text.frag.spv.h"
};

constexpr std::uint64_t forever = std::numeric_limits<std::uint64_t>::max();
constexpr vk::Format depth_format = vk::Format::eD32Sfloat;
constexpr vk::Format offscreen_format = vk::Format::eR8G8B8A8Unorm;
constexpr const char *validation_layer = "VK_LAYER_KHRONOS_validation";

VKAPI_ATTR vk::Bool32 VKAPI_CALL on_message(
    vk::DebugUtilsMessageSeverityFlagBitsEXT, vk::DebugUtilsMessageTypeFlagsEXT,
    const vk::DebugUtilsMessengerCallbackDataEXT *data, void *user) {
    ++*static_cast<int *>(user);
    spdlog::warn("vulkan: {}", data->pMessage);
    return vk::False;
}

struct Buffer {
    vk::raii::DeviceMemory memory{nullptr};
    vk::raii::Buffer buffer{nullptr};
    void *mapped = nullptr;
};

struct Image {
    vk::raii::DeviceMemory memory{nullptr};
    vk::raii::Image image{nullptr};
    vk::raii::ImageView view{nullptr};
};

// A part of a model, on the GPU.
struct Mesh {
    Buffer vertices, indices;
    std::uint32_t count = 0;
    std::array<float, 4> color{};
    Image texture;
    vk::raii::DescriptorSet binding{nullptr};
};

struct Push {
    Matrix camera;
    std::array<float, 4> color;
};

vk::ImageSubresourceRange whole(vk::ImageAspectFlags aspect) {
    return {aspect, 0, 1, 0, 1};
}

} // namespace

struct Renderer::Impl {
    Window *window = nullptr; // none offscreen
    Size extent{};
    int messages = 0;
    int resized = 0;
    std::uint32_t capacity = 0;
    std::uint32_t family = 0;
    bool stale = false; // the swapchain no longer fits the window

    // declared in creation order, so that destruction runs backwards
    vk::raii::Context context;
    vk::raii::Instance instance{nullptr};
    vk::raii::DebugUtilsMessengerEXT messenger{nullptr};
    vk::raii::SurfaceKHR surface{nullptr};
    vk::raii::PhysicalDevice physical{nullptr};
    vk::raii::Device device{nullptr};
    vk::raii::Queue queue{nullptr};
    vk::raii::CommandPool pool{nullptr};
    vk::raii::CommandBuffer commands{nullptr};
    vk::raii::Fence fence{nullptr};
    vk::raii::Semaphore acquired{nullptr};
    vk::raii::PipelineLayout pipeline_layout{nullptr};
    vk::raii::Pipeline pipeline{nullptr};
    vk::Format color_format = offscreen_format;
    vk::raii::SwapchainKHR swapchain{nullptr};
    std::vector<vk::Image> swapchain_images;
    std::vector<vk::raii::ImageView> swapchain_views;
    std::vector<vk::raii::Semaphore> rendered; // one per swapchain image
    Image target;                              // offscreen only
    Image depth;
    Buffer instances;
    Buffer readback; // offscreen only
    vk::raii::Sampler sampler{nullptr};
    vk::raii::DescriptorSetLayout textures{nullptr};
    vk::raii::DescriptorPool descriptors{nullptr};
    std::vector<std::vector<Mesh>> meshes; // per model
    // the text over the picture, once use_font() has been called
    vk::raii::Pipeline text_pipeline{nullptr};
    Image letters;
    vk::raii::DescriptorSet letters_binding{nullptr};
    Buffer text_buffer;

    void create_instance(bool validate);
    void create_device();
    void create_commands();
    void create_pipeline();
    void create_swapchain();
    void create_targets();
    std::uint32_t memory_type(std::uint32_t allowed,
                              vk::MemoryPropertyFlags wanted) const;
    Buffer make_buffer(vk::DeviceSize size, vk::BufferUsageFlags usage) const;
    Image make_image(Size size, vk::Format format, vk::ImageUsageFlags usage,
                     vk::ImageAspectFlags aspect) const;
    void create_textures_layout(std::span<const Model> models);
    void upload(const Model &model);
    Image upload(const Texture &texture);
    void create(std::uint32_t instance_capacity, bool validate,
                std::span<const Model> models);
    void use_font(const Font &font);
    void record(vk::Image image, vk::ImageView view,
                std::span<const Instance> drawn, const Matrix &camera,
                std::uint32_t text_count);
    bool draw(std::span<const Instance> drawn, const Matrix &camera,
              std::span<const TextVertex> text);
};

void Renderer::Impl::create_instance(bool validate) {
    std::vector<const char *> extensions;
    std::vector<const char *> layers;
    if (window != nullptr) {
        std::uint32_t count = 0;
        const char *const *needed = SDL_Vulkan_GetInstanceExtensions(&count);
        if (needed == nullptr) {
            throw std::runtime_error(std::string("no Vulkan surface: ") +
                                     SDL_GetError());
        }
        extensions.assign(needed, needed + count);
    }
    if (validate) {
        for (const vk::LayerProperties &layer :
             context.enumerateInstanceLayerProperties()) {
            if (std::strcmp(layer.layerName, validation_layer) == 0) {
                layers.push_back(validation_layer);
                extensions.push_back(vk::EXTDebugUtilsExtensionName);
            }
        }
        if (layers.empty()) {
            spdlog::warn("{} is not installed", validation_layer);
        }
    }
    const vk::ApplicationInfo application("ForgeExten", 1, "ForgeExten", 1,
                                          vk::ApiVersion13);
    instance = vk::raii::Instance(
        context, vk::InstanceCreateInfo({}, &application, layers, extensions));
    if (!layers.empty()) {
        vk::DebugUtilsMessengerCreateInfoEXT info;
        info.messageSeverity =
            vk::DebugUtilsMessageSeverityFlagBitsEXT::eError |
            vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning;
        info.messageType = vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
                           vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance;
        info.pfnUserCallback = on_message;
        info.pUserData = &messages;
        messenger = vk::raii::DebugUtilsMessengerEXT(instance, info);
    }
}

// The first Vulkan 1.3 device that can draw, preferring a GPU over the CPU.
void Renderer::Impl::create_device() {
    bool on_cpu = true;
    for (const vk::raii::PhysicalDevice &candidate :
         instance.enumeratePhysicalDevices()) {
        const vk::PhysicalDeviceProperties properties =
            candidate.getProperties();
        if (properties.apiVersion < vk::ApiVersion13) {
            continue;
        }
        const bool cpu = properties.deviceType == vk::PhysicalDeviceType::eCpu;
        if (*physical && (cpu || !on_cpu)) {
            continue;
        }
        const auto families = candidate.getQueueFamilyProperties();
        for (std::uint32_t i = 0; i < families.size(); ++i) {
            if (!(families[i].queueFlags & vk::QueueFlagBits::eGraphics) ||
                (*surface && !candidate.getSurfaceSupportKHR(i, *surface))) {
                continue;
            }
            physical = candidate;
            family = i;
            on_cpu = cpu;
            break;
        }
    }
    if (!*physical) {
        throw std::runtime_error("no device supports Vulkan 1.3 drawing");
    }
    spdlog::info("rendering on {}",
                 std::string_view(physical.getProperties().deviceName.data()));
    const float priority = 1.0f;
    const vk::DeviceQueueCreateInfo queues({}, family, 1, &priority);
    std::vector<const char *> extensions;
    if (window != nullptr) {
        extensions.push_back(vk::KHRSwapchainExtensionName);
    }
    vk::PhysicalDeviceVulkan13Features features;
    features.dynamicRendering = true;
    features.synchronization2 = true;
    vk::DeviceCreateInfo info({}, queues, {}, extensions);
    info.pNext = &features;
    device = vk::raii::Device(physical, info);
    queue = device.getQueue(family, 0);
}

void Renderer::Impl::create_commands() {
    pool = vk::raii::CommandPool(
        device,
        vk::CommandPoolCreateInfo(
            vk::CommandPoolCreateFlagBits::eResetCommandBuffer, family));
    commands =
        std::move(vk::raii::CommandBuffers(
                      device, {*pool, vk::CommandBufferLevel::ePrimary, 1})
                      .front());
    fence = vk::raii::Fence(device, {vk::FenceCreateFlagBits::eSignaled});
    acquired = vk::raii::Semaphore(device, vk::SemaphoreCreateInfo());
}

void Renderer::Impl::create_pipeline() {
    const auto shader = [this](std::span<const unsigned char> bytes) {
        std::vector<std::uint32_t> code(bytes.size() / 4);
        std::memcpy(code.data(), bytes.data(), code.size() * 4);
        return vk::raii::ShaderModule(device,
                                      vk::ShaderModuleCreateInfo({}, code));
    };
    const vk::raii::ShaderModule vertex = shader(vertex_code);
    const vk::raii::ShaderModule fragment = shader(fragment_code);
    const vk::PipelineShaderStageCreateInfo stages[] = {
        {{}, vk::ShaderStageFlagBits::eVertex, *vertex, "main"},
        {{}, vk::ShaderStageFlagBits::eFragment, *fragment, "main"}};

    const vk::VertexInputBindingDescription bindings[] = {
        {0, sizeof(Vertex), vk::VertexInputRate::eVertex},
        {1, sizeof(Instance), vk::VertexInputRate::eInstance}};
    const vk::VertexInputAttributeDescription attributes[] = {
        {0, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, position)},
        {1, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, normal)},
        {2, 0, vk::Format::eR32G32Sfloat, offsetof(Vertex, uv)},
        {3, 1, vk::Format::eR32G32B32A32Sfloat, 0},
        {4, 1, vk::Format::eR32G32B32A32Sfloat, offsetof(Instance, color)}};
    const vk::PipelineVertexInputStateCreateInfo input({}, bindings,
                                                       attributes);
    const vk::PipelineInputAssemblyStateCreateInfo assembly(
        {}, vk::PrimitiveTopology::eTriangleList);
    const vk::PipelineViewportStateCreateInfo viewport({}, 1, nullptr, 1,
                                                       nullptr);
    vk::PipelineRasterizationStateCreateInfo raster;
    raster.cullMode = vk::CullModeFlagBits::eNone;
    raster.lineWidth = 1.0f;
    const vk::PipelineMultisampleStateCreateInfo samples;
    vk::PipelineDepthStencilStateCreateInfo depth_test;
    depth_test.depthTestEnable = true;
    depth_test.depthWriteEnable = true;
    depth_test.depthCompareOp = vk::CompareOp::eLess;
    vk::PipelineColorBlendAttachmentState attachment;
    attachment.colorWriteMask =
        vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
        vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA;
    const vk::PipelineColorBlendStateCreateInfo blend({}, false, {},
                                                      attachment);
    const vk::DynamicState changing[] = {vk::DynamicState::eViewport,
                                         vk::DynamicState::eScissor};
    const vk::PipelineDynamicStateCreateInfo dynamic({}, changing);

    const vk::PushConstantRange push(vk::ShaderStageFlagBits::eVertex, 0,
                                     sizeof(Push));
    const vk::DescriptorSetLayout sets = *textures;
    pipeline_layout = vk::raii::PipelineLayout(
        device, vk::PipelineLayoutCreateInfo({}, sets, push));

    const vk::PipelineRenderingCreateInfo formats(0, color_format,
                                                  depth_format);
    vk::GraphicsPipelineCreateInfo info;
    info.pNext = &formats;
    info.setStages(stages);
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pDepthStencilState = &depth_test;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = *pipeline_layout;
    pipeline = vk::raii::Pipeline(device, nullptr, info);
}

std::uint32_t
Renderer::Impl::memory_type(std::uint32_t allowed,
                            vk::MemoryPropertyFlags wanted) const {
    const vk::PhysicalDeviceMemoryProperties memory =
        physical.getMemoryProperties();
    for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
        if ((allowed & (1u << i)) != 0 &&
            (memory.memoryTypes[i].propertyFlags & wanted) == wanted) {
            return i;
        }
    }
    throw std::runtime_error("no suitable GPU memory");
}

// Host visible and coherent, and mapped for as long as it lives.
Buffer Renderer::Impl::make_buffer(vk::DeviceSize size,
                                   vk::BufferUsageFlags usage) const {
    Buffer result;
    result.buffer =
        vk::raii::Buffer(device, vk::BufferCreateInfo({}, size, usage));
    const vk::MemoryRequirements needs = result.buffer.getMemoryRequirements();
    result.memory = vk::raii::DeviceMemory(
        device,
        vk::MemoryAllocateInfo(
            needs.size,
            memory_type(needs.memoryTypeBits,
                        vk::MemoryPropertyFlagBits::eHostVisible |
                            vk::MemoryPropertyFlagBits::eHostCoherent)));
    result.buffer.bindMemory(*result.memory, 0);
    result.mapped = result.memory.mapMemory(0, size);
    return result;
}

Image Renderer::Impl::make_image(Size size, vk::Format format,
                                 vk::ImageUsageFlags usage,
                                 vk::ImageAspectFlags aspect) const {
    Image result;
    vk::ImageCreateInfo info;
    info.imageType = vk::ImageType::e2D;
    info.format = format;
    info.extent = vk::Extent3D(size.width, size.height, 1);
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.usage = usage;
    result.image = vk::raii::Image(device, info);
    const vk::MemoryRequirements needs = result.image.getMemoryRequirements();
    result.memory = vk::raii::DeviceMemory(
        device,
        vk::MemoryAllocateInfo(
            needs.size, memory_type(needs.memoryTypeBits,
                                    vk::MemoryPropertyFlagBits::eDeviceLocal)));
    result.image.bindMemory(*result.memory, 0);
    result.view = vk::raii::ImageView(
        device,
        vk::ImageViewCreateInfo({}, *result.image, vk::ImageViewType::e2D,
                                format, {}, whole(aspect)));
    return result;
}

// Leaves the swapchain empty while the window has no area (minimized).
void Renderer::Impl::create_swapchain() {
    const vk::SurfaceCapabilitiesKHR caps =
        physical.getSurfaceCapabilitiesKHR(*surface);
    Size wanted = window->pixels();
    if (caps.currentExtent.width != std::numeric_limits<std::uint32_t>::max()) {
        wanted = {caps.currentExtent.width, caps.currentExtent.height};
    }
    if (wanted.width == 0 || wanted.height == 0) {
        return;
    }
    extent = {std::clamp(wanted.width, caps.minImageExtent.width,
                         caps.maxImageExtent.width),
              std::clamp(wanted.height, caps.minImageExtent.height,
                         caps.maxImageExtent.height)};

    vk::SwapchainCreateInfoKHR info;
    info.surface = *surface;
    info.minImageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0) {
        info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
    }
    const auto formats = physical.getSurfaceFormatsKHR(*surface);
    info.imageFormat = color_format;
    info.imageColorSpace = formats.front().colorSpace;
    info.imageExtent = vk::Extent2D(extent.width, extent.height);
    info.imageArrayLayers = 1;
    info.imageUsage = vk::ImageUsageFlagBits::eColorAttachment;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;
    if (!(caps.supportedCompositeAlpha & info.compositeAlpha)) {
        info.compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eInherit;
    }
    info.presentMode = vk::PresentModeKHR::eFifo; // vsync, always there
    info.clipped = true;
    swapchain = vk::raii::SwapchainKHR(device, info);
    swapchain_images = swapchain.getImages();
    for (const vk::Image image : swapchain_images) {
        swapchain_views.emplace_back(
            device, vk::ImageViewCreateInfo(
                        {}, image, vk::ImageViewType::e2D, color_format, {},
                        whole(vk::ImageAspectFlagBits::eColor)));
        rendered.emplace_back(device, vk::SemaphoreCreateInfo());
    }
}

// Everything whose size follows the picture.
void Renderer::Impl::create_targets() {
    if (window != nullptr) {
        swapchain_views.clear();
        rendered.clear();
        swapchain = nullptr;
        create_swapchain();
        if (!*swapchain) {
            return;
        }
    } else {
        target = make_image(extent, offscreen_format,
                            vk::ImageUsageFlagBits::eColorAttachment |
                                vk::ImageUsageFlagBits::eTransferSrc,
                            vk::ImageAspectFlagBits::eColor);
        readback = make_buffer(vk::DeviceSize{extent.width} * extent.height * 4,
                               vk::BufferUsageFlagBits::eTransferDst);
    }
    depth = make_image(extent, depth_format,
                       vk::ImageUsageFlagBits::eDepthStencilAttachment,
                       vk::ImageAspectFlagBits::eDepth);
}

void Renderer::Impl::create_textures_layout(std::span<const Model> models) {
    std::uint32_t parts = static_cast<std::uint32_t>(cube_model().parts.size());
    for (const Model &model : models) {
        parts += static_cast<std::uint32_t>(model.parts.size());
    }
    vk::SamplerCreateInfo filtering;
    filtering.magFilter = vk::Filter::eNearest;
    filtering.minFilter = vk::Filter::eLinear;
    sampler = vk::raii::Sampler(device, filtering); // repeats, as glTF does
    const vk::DescriptorSetLayoutBinding texture(
        0, vk::DescriptorType::eCombinedImageSampler, 1,
        vk::ShaderStageFlagBits::eFragment);
    textures = vk::raii::DescriptorSetLayout(
        device, vk::DescriptorSetLayoutCreateInfo({}, texture));
    // one more for the bitmap of the letters
    const vk::DescriptorPoolSize room(vk::DescriptorType::eCombinedImageSampler,
                                      parts + 1);
    descriptors = vk::raii::DescriptorPool(
        device, vk::DescriptorPoolCreateInfo(
                    vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                    parts + 1, room));
}

// Copies the texture through a staging buffer, and waits for it.
Image Renderer::Impl::upload(const Texture &texture) {
    const Size size{texture.width, texture.height};
    Image result = make_image(size, vk::Format::eR8G8B8A8Unorm,
                              vk::ImageUsageFlagBits::eSampled |
                                  vk::ImageUsageFlagBits::eTransferDst,
                              vk::ImageAspectFlagBits::eColor);
    const Buffer staging =
        make_buffer(texture.rgba.size(), vk::BufferUsageFlagBits::eTransferSrc);
    std::memcpy(staging.mapped, texture.rgba.data(), texture.rgba.size());

    commands.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
    const auto move_to =
        [&](vk::ImageLayout from, vk::ImageLayout to,
            vk::PipelineStageFlags2 before, vk::AccessFlags2 written,
            vk::PipelineStageFlags2 after, vk::AccessFlags2 used) {
            const vk::ImageMemoryBarrier2 change(
                before, written, after, used, from, to, vk::QueueFamilyIgnored,
                vk::QueueFamilyIgnored, *result.image,
                whole(vk::ImageAspectFlagBits::eColor));
            vk::DependencyInfo dependency;
            dependency.imageMemoryBarrierCount = 1;
            dependency.pImageMemoryBarriers = &change;
            commands.pipelineBarrier2(dependency);
        };
    move_to(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal,
            vk::PipelineStageFlagBits2::eTopOfPipe, {},
            vk::PipelineStageFlagBits2::eTransfer,
            vk::AccessFlagBits2::eTransferWrite);
    vk::BufferImageCopy copy;
    copy.imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1};
    copy.imageExtent = vk::Extent3D(size.width, size.height, 1);
    commands.copyBufferToImage(*staging.buffer, *result.image,
                               vk::ImageLayout::eTransferDstOptimal, copy);
    move_to(vk::ImageLayout::eTransferDstOptimal,
            vk::ImageLayout::eShaderReadOnlyOptimal,
            vk::PipelineStageFlagBits2::eTransfer,
            vk::AccessFlagBits2::eTransferWrite,
            vk::PipelineStageFlagBits2::eFragmentShader,
            vk::AccessFlagBits2::eShaderSampledRead);
    commands.end();
    const vk::CommandBuffer cmd = *commands;
    queue.submit(vk::SubmitInfo({}, {}, cmd));
    queue.waitIdle();
    return result;
}

void Renderer::Impl::upload(const Model &model) {
    std::vector<Mesh> &parts = meshes.emplace_back();
    for (const Part &part : model.parts) {
        Mesh &mesh = parts.emplace_back();
        const auto bytes = [this](const auto &values,
                                  vk::BufferUsageFlags usage) {
            const std::size_t size = values.size() * sizeof(values[0]);
            Buffer buffer = make_buffer(size, usage);
            std::memcpy(buffer.mapped, values.data(), size);
            return buffer;
        };
        mesh.vertices =
            bytes(part.vertices, vk::BufferUsageFlagBits::eVertexBuffer);
        mesh.indices =
            bytes(part.indices, vk::BufferUsageFlagBits::eIndexBuffer);
        mesh.count = static_cast<std::uint32_t>(part.indices.size());
        mesh.color = part.color;
        mesh.texture = upload(part.texture);
        const vk::DescriptorSetLayout layout = *textures;
        mesh.binding = std::move(
            vk::raii::DescriptorSets(device, {*descriptors, layout}).front());
        const vk::DescriptorImageInfo image(
            *sampler, *mesh.texture.view,
            vk::ImageLayout::eShaderReadOnlyOptimal);
        vk::WriteDescriptorSet write;
        write.dstSet = *mesh.binding;
        write.descriptorCount = 1;
        write.descriptorType = vk::DescriptorType::eCombinedImageSampler;
        write.pImageInfo = &image;
        device.updateDescriptorSets(write, {});
    }
}

void Renderer::Impl::use_font(const Font &font) {
    Texture bitmap;
    bitmap.width = Font::atlas_side;
    bitmap.height = Font::atlas_side;
    bitmap.rgba.resize(font.atlas().size() * 4);
    for (std::size_t i = 0; i < font.atlas().size(); ++i) {
        // white letters, whose shape is the alpha
        bitmap.rgba[4 * i] = bitmap.rgba[4 * i + 1] = bitmap.rgba[4 * i + 2] =
            255;
        bitmap.rgba[4 * i + 3] = font.atlas()[i];
    }
    letters = upload(bitmap);
    const vk::DescriptorSetLayout layout = *textures;
    letters_binding = std::move(
        vk::raii::DescriptorSets(device, {*descriptors, layout}).front());
    const vk::DescriptorImageInfo image(
        *sampler, *letters.view, vk::ImageLayout::eShaderReadOnlyOptimal);
    vk::WriteDescriptorSet write;
    write.dstSet = *letters_binding;
    write.descriptorCount = 1;
    write.descriptorType = vk::DescriptorType::eCombinedImageSampler;
    write.pImageInfo = &image;
    device.updateDescriptorSets(write, {});

    const auto shader = [this](std::span<const unsigned char> bytes) {
        std::vector<std::uint32_t> code(bytes.size() / 4);
        std::memcpy(code.data(), bytes.data(), code.size() * 4);
        return vk::raii::ShaderModule(device,
                                      vk::ShaderModuleCreateInfo({}, code));
    };
    const vk::raii::ShaderModule vertex = shader(text_vertex_code);
    const vk::raii::ShaderModule fragment = shader(text_fragment_code);
    const vk::PipelineShaderStageCreateInfo stages[] = {
        {{}, vk::ShaderStageFlagBits::eVertex, *vertex, "main"},
        {{}, vk::ShaderStageFlagBits::eFragment, *fragment, "main"}};
    const vk::VertexInputBindingDescription binding(
        0, sizeof(TextVertex), vk::VertexInputRate::eVertex);
    const vk::VertexInputAttributeDescription attributes[] = {
        {0, 0, vk::Format::eR32G32Sfloat, offsetof(TextVertex, position)},
        {1, 0, vk::Format::eR32G32Sfloat, offsetof(TextVertex, uv)},
        {2, 0, vk::Format::eR32G32B32A32Sfloat, offsetof(TextVertex, color)}};
    const vk::PipelineVertexInputStateCreateInfo input({}, binding, attributes);
    const vk::PipelineInputAssemblyStateCreateInfo assembly(
        {}, vk::PrimitiveTopology::eTriangleList);
    const vk::PipelineViewportStateCreateInfo viewport({}, 1, nullptr, 1,
                                                       nullptr);
    vk::PipelineRasterizationStateCreateInfo raster;
    raster.cullMode = vk::CullModeFlagBits::eNone;
    raster.lineWidth = 1.0f;
    const vk::PipelineMultisampleStateCreateInfo samples;
    const vk::PipelineDepthStencilStateCreateInfo no_depth; // never tests
    vk::PipelineColorBlendAttachmentState attachment;
    attachment.blendEnable = true;
    attachment.srcColorBlendFactor = vk::BlendFactor::eSrcAlpha;
    attachment.dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
    attachment.colorBlendOp = vk::BlendOp::eAdd;
    attachment.srcAlphaBlendFactor = vk::BlendFactor::eOne;
    attachment.dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
    attachment.alphaBlendOp = vk::BlendOp::eAdd;
    attachment.colorWriteMask =
        vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
        vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA;
    const vk::PipelineColorBlendStateCreateInfo blend({}, false, {},
                                                      attachment);
    const vk::DynamicState changing[] = {vk::DynamicState::eViewport,
                                         vk::DynamicState::eScissor};
    const vk::PipelineDynamicStateCreateInfo dynamic({}, changing);
    const vk::PipelineRenderingCreateInfo formats(0, color_format,
                                                  depth_format);
    vk::GraphicsPipelineCreateInfo info;
    info.pNext = &formats;
    info.setStages(stages);
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pDepthStencilState = &no_depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = *pipeline_layout;
    text_pipeline = vk::raii::Pipeline(device, nullptr, info);
    text_buffer = make_buffer(sizeof(TextVertex) * max_text_vertices,
                              vk::BufferUsageFlagBits::eVertexBuffer);
}

void Renderer::Impl::create(std::uint32_t instance_capacity, bool validate,
                            std::span<const Model> models) {
    create_instance(validate);
    if (window != nullptr) {
        VkSurfaceKHR raw = VK_NULL_HANDLE;
        if (!SDL_Vulkan_CreateSurface(window->handle(), *instance, nullptr,
                                      &raw)) {
            throw std::runtime_error(std::string("no Vulkan surface: ") +
                                     SDL_GetError());
        }
        surface = vk::raii::SurfaceKHR(instance, raw);
    }
    create_device();
    if (window != nullptr) {
        const auto formats = physical.getSurfaceFormatsKHR(*surface);
        color_format = formats.front().format;
        for (const vk::SurfaceFormatKHR &format : formats) {
            if (format.format == vk::Format::eB8G8R8A8Unorm) {
                color_format = format.format;
            }
        }
    }
    create_commands();
    create_textures_layout(models);
    create_pipeline();
    create_targets();
    upload(cube_model());
    for (const Model &model : models) {
        upload(model);
    }
    capacity = std::max(instance_capacity, 1u);
    instances = make_buffer(vk::DeviceSize{capacity} * sizeof(Instance),
                            vk::BufferUsageFlagBits::eVertexBuffer);
}

void Renderer::Impl::record(vk::Image image, vk::ImageView view,
                            std::span<const Instance> drawn,
                            const Matrix &camera, std::uint32_t text_count) {
    // the recording calls of vk::raii do not throw
    const vk::raii::CommandBuffer &cmd = commands;
    const auto barrier =
        [&](vk::Image of, vk::ImageAspectFlags aspect, vk::ImageLayout from,
            vk::ImageLayout to, vk::PipelineStageFlags2 before,
            vk::AccessFlags2 written, vk::PipelineStageFlags2 after,
            vk::AccessFlags2 used) {
            const vk::ImageMemoryBarrier2 change(
                before, written, after, used, from, to, vk::QueueFamilyIgnored,
                vk::QueueFamilyIgnored, of, whole(aspect));
            vk::DependencyInfo dependency;
            dependency.imageMemoryBarrierCount = 1;
            dependency.pImageMemoryBarriers = &change;
            cmd.pipelineBarrier2(dependency);
        };
    const auto output = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
    const auto tests = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                       vk::PipelineStageFlagBits2::eLateFragmentTests;
    barrier(image, vk::ImageAspectFlagBits::eColor, vk::ImageLayout::eUndefined,
            vk::ImageLayout::eColorAttachmentOptimal, output, {}, output,
            vk::AccessFlagBits2::eColorAttachmentWrite);
    barrier(*depth.image, vk::ImageAspectFlagBits::eDepth,
            vk::ImageLayout::eUndefined,
            vk::ImageLayout::eDepthAttachmentOptimal, tests,
            vk::AccessFlagBits2::eDepthStencilAttachmentWrite, tests,
            vk::AccessFlagBits2::eDepthStencilAttachmentRead |
                vk::AccessFlagBits2::eDepthStencilAttachmentWrite);

    vk::RenderingAttachmentInfo color;
    color.imageView = view;
    color.imageLayout = vk::ImageLayout::eColorAttachmentOptimal;
    color.loadOp = vk::AttachmentLoadOp::eClear;
    color.storeOp = vk::AttachmentStoreOp::eStore;
    color.clearValue = vk::ClearColorValue(0.05f, 0.05f, 0.08f, 1.0f);
    vk::RenderingAttachmentInfo distance;
    distance.imageView = *depth.view;
    distance.imageLayout = vk::ImageLayout::eDepthAttachmentOptimal;
    distance.loadOp = vk::AttachmentLoadOp::eClear;
    distance.storeOp = vk::AttachmentStoreOp::eDontCare;
    distance.clearValue = vk::ClearDepthStencilValue(1.0f, 0);
    const vk::Rect2D area({0, 0}, {extent.width, extent.height});
    vk::RenderingInfo rendering;
    rendering.renderArea = area;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    rendering.pDepthAttachment = &distance;
    cmd.beginRendering(rendering);
    cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, *pipeline);
    const vk::Viewport viewport(0.0f, 0.0f, static_cast<float>(extent.width),
                                static_cast<float>(extent.height), 0.0f, 1.0f);
    cmd.setViewport(0, viewport);
    cmd.setScissor(0, area);
    const vk::DeviceSize offset = 0;
    cmd.bindVertexBuffers(1, *instances.buffer, offset);
    // one instanced draw per run of the same model, per part
    const auto count = static_cast<std::uint32_t>(drawn.size());
    for (std::uint32_t first = 0, end = 0; first < count; first = end) {
        const std::uint32_t model = drawn[first].model;
        for (end = first + 1; end < count && drawn[end].model == model; ++end) {
        }
        if (model >= meshes.size()) {
            continue;
        }
        for (const Mesh &mesh : meshes[model]) {
            cmd.bindVertexBuffers(0, *mesh.vertices.buffer, offset);
            cmd.bindIndexBuffer(*mesh.indices.buffer, 0,
                                vk::IndexType::eUint32);
            cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,
                                   *pipeline_layout, 0, *mesh.binding, {});
            cmd.pushConstants<Push>(*pipeline_layout,
                                    vk::ShaderStageFlagBits::eVertex, 0,
                                    Push{camera, mesh.color});
            cmd.drawIndexed(mesh.count, end - first, 0, 0, first);
        }
    }
    if (text_count > 0) {
        cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, *text_pipeline);
        cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,
                               *pipeline_layout, 0, *letters_binding, {});
        cmd.bindVertexBuffers(0, *text_buffer.buffer, offset);
        cmd.draw(text_count, 1, 0, 0);
    }
    cmd.endRendering();

    if (window != nullptr) {
        barrier(image, vk::ImageAspectFlagBits::eColor,
                vk::ImageLayout::eColorAttachmentOptimal,
                vk::ImageLayout::ePresentSrcKHR, output,
                vk::AccessFlagBits2::eColorAttachmentWrite,
                vk::PipelineStageFlagBits2::eBottomOfPipe, {});
        return;
    }
    barrier(image, vk::ImageAspectFlagBits::eColor,
            vk::ImageLayout::eColorAttachmentOptimal,
            vk::ImageLayout::eTransferSrcOptimal, output,
            vk::AccessFlagBits2::eColorAttachmentWrite,
            vk::PipelineStageFlagBits2::eTransfer,
            vk::AccessFlagBits2::eTransferRead);
    vk::BufferImageCopy copy;
    copy.imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1};
    copy.imageExtent = vk::Extent3D(extent.width, extent.height, 1);
    cmd.copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal,
                          *readback.buffer, copy);
    const vk::MemoryBarrier2 to_host(vk::PipelineStageFlagBits2::eTransfer,
                                     vk::AccessFlagBits2::eTransferWrite,
                                     vk::PipelineStageFlagBits2::eHost,
                                     vk::AccessFlagBits2::eHostRead);
    vk::DependencyInfo dependency;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &to_host;
    cmd.pipelineBarrier2(dependency);
}

// One frame in flight. A frame goes through the C functions of the vk::raii
// dispatchers, which return a result instead of throwing.
bool Renderer::Impl::draw(std::span<const Instance> drawn, const Matrix &camera,
                          std::span<const TextVertex> text) {
    const auto &vkd = *device.getDispatcher();
    const auto &vkq = *queue.getDispatcher();
    const VkDevice raw = static_cast<VkDevice>(*device);
    const VkFence done = static_cast<VkFence>(*fence);
    if (vkd.vkWaitForFences(raw, 1, &done, VK_TRUE, forever) != VK_SUCCESS) {
        return false;
    }

    if (window != nullptr) {
        const Size now = window->pixels();
        if (stale || !*swapchain || now.width != extent.width ||
            now.height != extent.height) {
            // a resize: idle the device and build the pictures again
            if (vkd.vkDeviceWaitIdle(raw) != VK_SUCCESS) {
                return false;
            }
            const Size before = extent;
            try {
                create_targets();
            } catch (const std::exception &error) {
                spdlog::error("cannot resize: {}", error.what());
                return false;
            }
            resized +=
                before.width != extent.width || before.height != extent.height;
            stale = false;
        }
        if (!*swapchain) {
            return true; // minimized: nothing to draw on
        }
    }

    const auto count = static_cast<std::uint32_t>(drawn.size());
    if (count > capacity) {
        spdlog::warn("instance capacity {} exceeded, growing to {}", capacity,
                     count * 2);
        capacity = count * 2;
        try {
            instances = make_buffer(vk::DeviceSize{capacity} * sizeof(Instance),
                                    vk::BufferUsageFlagBits::eVertexBuffer);
        } catch (const std::exception &error) {
            spdlog::error("cannot grow: {}", error.what());
            return false;
        }
    }
    if (count > 0) {
        std::memcpy(instances.mapped, drawn.data(), drawn.size_bytes());
    }
    // text is drawn only after use_font(); what does not fit is left out
    std::uint32_t text_count = 0;
    if (*text_pipeline) {
        text_count = static_cast<std::uint32_t>(
            std::min<std::size_t>(text.size(), max_text_vertices));
        text_count -= text_count % 3; // whole triangles
        if (text_count > 0) {
            std::memcpy(text_buffer.mapped, text.data(),
                        std::size_t{text_count} * sizeof(TextVertex));
        }
    }

    std::uint32_t index = 0;
    vk::Image image = *target.image;
    vk::ImageView view = *target.view;
    if (window != nullptr) {
        const vk::AcquireNextImageInfoKHR info(*swapchain, forever, *acquired,
                                               {}, 1);
        const VkResult result = vkd.vkAcquireNextImage2KHR(
            raw, reinterpret_cast<const VkAcquireNextImageInfoKHR *>(&info),
            &index);
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            stale = true;
            return true;
        }
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
            return false;
        }
        image = swapchain_images[index];
        view = *swapchain_views[index];
    }

    const VkCommandBuffer cmd = static_cast<VkCommandBuffer>(*commands);
    const vk::CommandBufferBeginInfo begin(
        vk::CommandBufferUsageFlagBits::eOneTimeSubmit);
    if (vkd.vkResetFences(raw, 1, &done) != VK_SUCCESS ||
        vkd.vkBeginCommandBuffer(
            cmd, reinterpret_cast<const VkCommandBufferBeginInfo *>(&begin)) !=
            VK_SUCCESS) {
        return false;
    }
    record(image, view, drawn, camera, text_count);
    if (vkd.vkEndCommandBuffer(cmd) != VK_SUCCESS) {
        return false;
    }

    const vk::SemaphoreSubmitInfo wait(
        *acquired, 0, vk::PipelineStageFlagBits2::eColorAttachmentOutput);
    vk::SemaphoreSubmitInfo signal;
    const vk::CommandBufferSubmitInfo submitted(*commands);
    vk::SubmitInfo2 submit;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &submitted;
    if (window != nullptr) {
        signal = vk::SemaphoreSubmitInfo(
            *rendered[index], 0, vk::PipelineStageFlagBits2::eAllCommands);
        submit.waitSemaphoreInfoCount = 1;
        submit.pWaitSemaphoreInfos = &wait;
        submit.signalSemaphoreInfoCount = 1;
        submit.pSignalSemaphoreInfos = &signal;
    }
    if (vkq.vkQueueSubmit2(static_cast<VkQueue>(*queue), 1,
                           reinterpret_cast<const VkSubmitInfo2 *>(&submit),
                           done) != VK_SUCCESS) {
        return false;
    }
    if (window == nullptr) {
        return vkd.vkWaitForFences(raw, 1, &done, VK_TRUE, forever) ==
               VK_SUCCESS;
    }

    const vk::Semaphore finished = *rendered[index];
    const vk::SwapchainKHR chain = *swapchain;
    const vk::PresentInfoKHR present(1, &finished, 1, &chain, &index);
    const VkResult result = vkq.vkQueuePresentKHR(
        static_cast<VkQueue>(*queue),
        reinterpret_cast<const VkPresentInfoKHR *>(&present));
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        stale = true;
        return true;
    }
    return result == VK_SUCCESS;
}

Renderer::Renderer(Window &window, std::uint32_t capacity, bool validate,
                   std::span<const Model> models)
    : impl_(std::make_unique<Impl>()) {
    impl_->window = &window;
    impl_->create(capacity, validate, models);
}

Renderer::Renderer(Size offscreen, std::uint32_t capacity, bool validate,
                   std::span<const Model> models)
    : impl_(std::make_unique<Impl>()) {
    impl_->extent = offscreen;
    impl_->create(capacity, validate, models);
}

Renderer::~Renderer() {
    if (*impl_->device) {
        // the C call: a destructor must not throw
        (void)impl_->device.getDispatcher()->vkDeviceWaitIdle(
            static_cast<VkDevice>(*impl_->device));
    }
}

void Renderer::use_font(const Font &font) { impl_->use_font(font); }

bool Renderer::draw(std::span<const Instance> instances, const Matrix &camera,
                    std::span<const TextVertex> text) {
    return impl_->draw(instances, camera, text);
}

Size Renderer::size() const { return impl_->extent; }

std::vector<std::uint8_t> Renderer::pixels() const {
    const auto *bytes =
        static_cast<const std::uint8_t *>(impl_->readback.mapped);
    if (bytes == nullptr) {
        return {};
    }
    return {bytes, bytes + std::size_t{impl_->extent.width} *
                               impl_->extent.height * 4};
}

int Renderer::validation_messages() const { return impl_->messages; }

bool Renderer::validating() const { return *impl_->messenger != nullptr; }

int Renderer::resizes() const { return impl_->resized; }

} // namespace forgeexten::render
