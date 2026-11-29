#version 450

// per instance
layout(location = 0) in vec4 place; // position, size
layout(location = 1) in vec4 color;

layout(push_constant) uniform Camera {
    mat4 view_projection;
};

layout(location = 0) out vec4 shaded;

// the six faces of a unit cube, two triangles each
const int indices[36] = int[](0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5,
                              0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6,
                              0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3);
// light per face, in the order above: -x, +x, -y, +y, -z, +z
const float light[6] = float[](0.55, 0.7, 0.4, 1.0, 0.6, 0.85);

void main() {
    const int corner = indices[gl_VertexIndex];
    const vec3 local = vec3((corner >> 2) & 1, (corner >> 1) & 1, corner & 1) - 0.5;
    gl_Position = view_projection * vec4(place.xyz + local * place.w, 1.0);
    shaded = vec4(color.rgb * light[gl_VertexIndex / 6], color.a);
}
