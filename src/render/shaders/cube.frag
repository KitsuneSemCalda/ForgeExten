#version 450

layout(location = 0) in vec4 shaded;
layout(location = 0) out vec4 result;

void main() {
    result = shaded;
}
