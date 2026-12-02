#version 450

// per vertex, already in clip space
layout(location = 0) in vec2 position;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 tint;

layout(location = 0) out vec4 shaded;
layout(location = 1) out vec2 texture_at;

void main() {
    gl_Position = vec4(position, 0.0, 1.0);
    shaded = tint;
    texture_at = uv;
}
