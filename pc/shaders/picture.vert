#version 440
layout(location = 0) in vec4 position;
layout(location = 1) in vec2 coord;
layout(location = 0) out vec2 at;
layout(std140, binding = 0) uniform buf {
    mat4 matrix;
    mat4 toRgb;
    vec2 chromaShift;
    float opacity;
    float planar;
};

void main()
{
    at = coord;
    gl_Position = matrix * position;
}
