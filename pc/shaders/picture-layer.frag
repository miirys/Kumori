#version 440
#extension GL_GOOGLE_include_directive : require
#define LAYERS
#include "picture.glsl"

void main()
{
    vec2 p = at * WHOLE;
    vec3 rgb = clamp((toRgb * vec4(detailed(p), hues(p + chromaShift, bright(p)), 1.0)).rgb + grain(), 0.0, 1.0);
    if (among.x > 0.5) rgb = fromPq(rgb);
    color = vec4(rgb, 1.0) * opacity;
}
