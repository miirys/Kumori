#version 440
#extension GL_GOOGLE_include_directive : require
#include "hdr.glsl"

// What lies over a picture in HDR, or all of the window, in the colours that picture has.
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 matrix;
    float opacity;
    float hdr;
};
layout(binding = 1) uniform sampler2D source;

void main()
{
    color = texture(source, at);
    if (hdr > 0.5 && color.a > 0.0) color.rgb = toPq(color.rgb / color.a) * color.a;
    color *= opacity;
}
