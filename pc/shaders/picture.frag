#version 440
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 matrix;
    mat4 toRgb;
    vec2 chromaShift;
    float opacity;
    float planar;
};
layout(binding = 1) uniform sampler2D luma;
layout(binding = 2) uniform sampler2D chroma;
layout(binding = 3) uniform sampler2D chromaV;

void main()
{
    vec2 c = at + chromaShift;
    vec2 uv = planar > 0.5 ? vec2(texture(chroma, c).r, texture(chromaV, c).r) : texture(chroma, c).rg;
    vec3 rgb = clamp((toRgb * vec4(texture(luma, at).r, uv, 1.0)).rgb, 0.0, 1.0);
    color = vec4(rgb, 1.0) * opacity;
}
