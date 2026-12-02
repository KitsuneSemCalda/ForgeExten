#version 450

layout(location = 0) in vec4 shaded;
layout(location = 1) in vec2 texture_at;

layout(set = 0, binding = 0) uniform sampler2D letters;

layout(location = 0) out vec4 result;

void main() {
    // the letters are in the alpha of the bitmap
    result = vec4(shaded.rgb, shaded.a * texture(letters, texture_at).a);
}
