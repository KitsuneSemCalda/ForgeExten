#version 450

layout(location = 0) in vec4 shaded;
layout(location = 1) in vec2 texture_at;

layout(set = 0, binding = 0) uniform sampler2D base_texture;

layout(location = 0) out vec4 result;

void main() {
    result = vec4(shaded.rgb * texture(base_texture, texture_at).rgb, 1.0);
}
