#version 450

// per vertex
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
// per instance
layout(location = 3) in vec4 place; // position, size
layout(location = 4) in vec4 tint;

layout(push_constant) uniform Constants {
    mat4 view_projection;
    vec4 base_color;
};

layout(location = 0) out vec4 shaded;
layout(location = 1) out vec2 texture_at;

const vec3 sun = normalize(vec3(0.35, 1.0, 0.65));

void main() {
    gl_Position = view_projection * vec4(place.xyz + position * place.w, 1.0);
    float light = 1.0;
    if (dot(normal, normal) > 0.0) {
        light = 0.4 + 0.6 * max(dot(normalize(normal), sun), 0.0);
    }
    shaded = vec4(base_color.rgb * tint.rgb * light, 1.0);
    texture_at = uv;
}
