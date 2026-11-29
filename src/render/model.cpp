#include "render/model.hpp"

#include <cgltf.h>
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>

namespace forgeexten::render {

namespace {

constexpr std::size_t max_file_bytes = 64u << 20;
constexpr std::size_t max_vertices = 1u << 20; // per model, indices too
constexpr std::size_t max_parts = 64;
constexpr int max_texture_side = 4096;
constexpr int max_node_depth = 64;

// cgltf_validate does not catch everything: what is used is checked here.
class Reader {
  public:
    Reader(const cgltf_data &data, const std::string &what)
        : data_(data), what_(what) {}

    Model read() {
        Model model;
        std::size_t vertices = 0;
        std::size_t indices = 0;
        for (cgltf_size n = 0; n < data_.nodes_count; ++n) {
            const cgltf_node &node = data_.nodes[n];
            if (node.mesh == nullptr) {
                continue;
            }
            const std::array<float, 16> world = world_transform(node);
            for (cgltf_size p = 0; p < node.mesh->primitives_count; ++p) {
                check(model.parts.size() < max_parts, "has too many parts");
                model.parts.push_back(part(node.mesh->primitives[p], world));
                vertices += model.parts.back().vertices.size();
                indices += model.parts.back().indices.size();
                check(vertices <= max_vertices && indices <= max_vertices,
                      "is too large");
            }
        }
        check(!model.parts.empty(), "has no mesh");
        for (const Part &part : model.parts) {
            for (const Vertex &vertex : part.vertices) {
                for (const float axis : vertex.position) {
                    model.radius = std::max(model.radius, std::abs(axis));
                }
            }
        }
        return model;
    }

  private:
    const cgltf_data &data_;
    const std::string &what_;

    void check(bool condition, const char *problem) const {
        if (!condition) {
            throw std::runtime_error("model " + what_ + " " + problem);
        }
    }

    // Walks up a bounded number of parents, so that a cycle cannot hang.
    std::array<float, 16> world_transform(const cgltf_node &node) const {
        std::array<float, 16> result{};
        cgltf_node_transform_local(&node, result.data());
        const cgltf_node *parent = node.parent;
        for (int depth = 0; parent != nullptr; ++depth) {
            check(depth < max_node_depth, "has nodes nested too deeply");
            std::array<float, 16> above{};
            cgltf_node_transform_local(parent, above.data());
            std::array<float, 16> product{};
            for (int column = 0; column < 4; ++column) {
                for (int row = 0; row < 4; ++row) {
                    for (int k = 0; k < 4; ++k) {
                        product[column * 4 + row] +=
                            above[k * 4 + row] * result[column * 4 + k];
                    }
                }
            }
            result = product;
            parent = parent->parent;
        }
        return result;
    }

    // The accessor's elements are all inside a loaded buffer.
    void check_accessor(const cgltf_accessor &accessor) const {
        check(!accessor.is_sparse && accessor.buffer_view != nullptr,
              "uses data the engine does not read");
        const cgltf_buffer_view &view = *accessor.buffer_view;
        check_view(view);
        const std::size_t element =
            cgltf_calc_size(accessor.type, accessor.component_type);
        check(accessor.count > 0 && accessor.count <= max_vertices &&
                  element > 0 && accessor.stride >= element &&
                  accessor.stride <= 4096 && accessor.offset <= view.size &&
                  (accessor.count - 1) * accessor.stride + element <=
                      view.size - accessor.offset,
              "has data out of bounds");
    }

    void check_view(const cgltf_buffer_view &view) const {
        check(view.buffer != nullptr && view.buffer->data != nullptr &&
                  view.offset <= view.buffer->size &&
                  view.size <= view.buffer->size - view.offset &&
                  !view.has_meshopt_compression,
              "has data out of bounds");
    }

    template <std::size_t N>
    std::array<float, N> element(const cgltf_accessor &accessor,
                                 std::size_t index) const {
        std::array<float, N> result{};
        check(cgltf_accessor_read_float(&accessor, index, result.data(), N),
              "has data that cannot be read");
        for (const float value : result) {
            check(std::isfinite(value), "has a number that is not finite");
        }
        return result;
    }

    Part part(const cgltf_primitive &primitive,
              const std::array<float, 16> &m) const {
        check(primitive.type == cgltf_primitive_type_triangles &&
                  !primitive.has_draco_mesh_compression,
              "must be made of plain triangles");
        const cgltf_accessor *position = nullptr;
        const cgltf_accessor *normal = nullptr;
        const cgltf_accessor *uv = nullptr;
        for (cgltf_size i = 0; i < primitive.attributes_count; ++i) {
            const cgltf_attribute &attribute = primitive.attributes[i];
            check(attribute.data != nullptr, "has an empty attribute");
            if (attribute.type == cgltf_attribute_type_position) {
                position = attribute.data;
            } else if (attribute.type == cgltf_attribute_type_normal) {
                normal = attribute.data;
            } else if (attribute.type == cgltf_attribute_type_texcoord &&
                       attribute.index == 0) {
                uv = attribute.data;
            }
        }
        check(position != nullptr && position->type == cgltf_type_vec3,
              "has no positions");
        check_accessor(*position);
        if (normal != nullptr) {
            check_accessor(*normal);
            check(normal->type == cgltf_type_vec3 &&
                      normal->count == position->count,
                  "has normals that do not match");
        }
        if (uv != nullptr) {
            check_accessor(*uv);
            check(uv->type == cgltf_type_vec2 && uv->count == position->count,
                  "has texture coordinates that do not match");
        }

        Part result;
        for (std::size_t i = 0; i < position->count; ++i) {
            const auto p = element<3>(*position, i);
            Vertex vertex{};
            for (int row = 0; row < 3; ++row) {
                vertex.position[row] = m[row] * p[0] + m[4 + row] * p[1] +
                                       m[8 + row] * p[2] + m[12 + row];
                check(std::isfinite(vertex.position[row]),
                      "has a number that is not finite");
            }
            if (normal != nullptr) {
                const auto n = element<3>(*normal, i);
                // good enough while scales are the same on every axis
                for (int row = 0; row < 3; ++row) {
                    vertex.normal[row] =
                        m[row] * n[0] + m[4 + row] * n[1] + m[8 + row] * n[2];
                }
            }
            if (uv != nullptr) {
                vertex.uv = element<2>(*uv, i);
            }
            result.vertices.push_back(vertex);
        }

        if (primitive.indices != nullptr) {
            const cgltf_accessor &indices = *primitive.indices;
            check_accessor(indices);
            check(indices.type == cgltf_type_scalar, "has bad indices");
            for (std::size_t i = 0; i < indices.count; ++i) {
                const cgltf_size index = cgltf_accessor_read_index(&indices, i);
                check(index < result.vertices.size(),
                      "has an index out of range");
                result.indices.push_back(static_cast<std::uint32_t>(index));
            }
        } else {
            for (std::size_t i = 0; i < result.vertices.size(); ++i) {
                result.indices.push_back(static_cast<std::uint32_t>(i));
            }
        }
        check(result.indices.size() % 3 == 0, "has an incomplete triangle");

        if (primitive.material != nullptr &&
            primitive.material->has_pbr_metallic_roughness) {
            const auto &material = primitive.material->pbr_metallic_roughness;
            std::copy_n(material.base_color_factor, 4, result.color.begin());
            const cgltf_texture *texture = material.base_color_texture.texture;
            if (texture != nullptr) {
                check(texture->image != nullptr &&
                          texture->image->buffer_view != nullptr,
                      "must embed its texture");
                result.texture = decode(*texture->image->buffer_view);
            }
        }
        return result;
    }

    Texture decode(const cgltf_buffer_view &view) const {
        check_view(view);
        const auto *bytes =
            static_cast<const stbi_uc *>(view.buffer->data) + view.offset;
        const int size = static_cast<int>(view.size);
        int width = 0;
        int height = 0;
        int channels = 0;
        check(stbi_info_from_memory(bytes, size, &width, &height, &channels) &&
                  width <= max_texture_side && height <= max_texture_side,
              "has a texture that is not a PNG of at most 4096 pixels a side");
        const std::unique_ptr<stbi_uc, void (*)(void *)> pixels(
            stbi_load_from_memory(bytes, size, &width, &height, &channels, 4),
            stbi_image_free);
        check(pixels != nullptr, "has a texture that cannot be decoded");
        Texture texture{static_cast<std::uint32_t>(width),
                        static_cast<std::uint32_t>(height),
                        {}};
        texture.rgba.assign(pixels.get(),
                            pixels.get() + std::size_t{texture.width} *
                                               texture.height * 4);
        return texture;
    }
};

} // namespace

Model parse_model(std::span<const std::byte> glb, const std::string &what) {
    const auto fail = [&what](const char *problem) {
        throw std::runtime_error("model " + what + " " + problem);
    };
    if (glb.size() > max_file_bytes) {
        fail("is too large");
    }
    cgltf_options options{};
    cgltf_data *raw = nullptr;
    if (cgltf_parse(&options, glb.data(), glb.size(), &raw) !=
        cgltf_result_success) {
        fail("is not a glTF file");
    }
    const std::unique_ptr<cgltf_data, void (*)(cgltf_data *)> data(raw,
                                                                   cgltf_free);
    if (data->file_type != cgltf_file_type_glb) {
        fail("must be a binary .glb");
    }
    if (data->extensions_required_count > 0) {
        fail("requires an extension the engine does not have");
    }
    // everything must be inside the file: a model names no other file
    for (cgltf_size i = 0; i < data->buffers_count; ++i) {
        if (data->buffers[i].uri != nullptr) {
            fail("refers to another file");
        }
    }
    for (cgltf_size i = 0; i < data->images_count; ++i) {
        if (data->images[i].uri != nullptr) {
            fail("refers to another file");
        }
    }
    if (cgltf_load_buffers(&options, data.get(), "") != cgltf_result_success ||
        cgltf_validate(data.get()) != cgltf_result_success) {
        fail("is not valid");
    }
    return Reader(*data, what).read();
}

Model load_model(const std::string &path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > max_file_bytes) {
        throw std::runtime_error("model " + path + " cannot be read");
    }
    std::vector<std::byte> bytes(size);
    std::ifstream stream(path, std::ios::binary);
    if (!stream.read(reinterpret_cast<char *>(bytes.data()),
                     static_cast<std::streamsize>(size))) {
        throw std::runtime_error("model " + path + " cannot be read");
    }
    return parse_model(bytes, path);
}

Model cube_model() {
    Part part;
    // per face: the axis it faces, and the two that span it
    for (int face = 0; face < 6; ++face) {
        const int axis = face / 2;
        const float side = face % 2 == 0 ? -0.5f : 0.5f;
        const auto first = static_cast<std::uint32_t>(part.vertices.size());
        for (int corner = 0; corner < 4; ++corner) {
            Vertex vertex{};
            vertex.position[axis] = side;
            vertex.position[(axis + 1) % 3] = (corner & 1) ? 0.5f : -0.5f;
            vertex.position[(axis + 2) % 3] = (corner & 2) ? 0.5f : -0.5f;
            vertex.normal[axis] = side * 2.0f;
            part.vertices.push_back(vertex);
        }
        for (const std::uint32_t i : {0u, 1u, 3u, 0u, 3u, 2u}) {
            part.indices.push_back(first + i);
        }
    }
    return {{std::move(part)}, 0.5f};
}

} // namespace forgeexten::render
