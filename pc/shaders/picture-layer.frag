#version 440
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 matrix;
    mat4 toRgb;
    vec2 chromaShift;
    float opacity;
    float planar;
    vec4 within; // the part of the textures the picture fills, and the size of one of its dots
};
layout(binding = 1) uniform sampler2DArray luma;
layout(binding = 2) uniform sampler2DArray chroma;
layout(binding = 3) uniform sampler2DArray chromaV;

void main()
{
    // Decoders round the size up. What lies beyond the picture must not bleed into its edge.
    vec2 y = min(at * within.xy, within.xy - within.zw * 0.5);
    vec2 c = min(at * within.xy + chromaShift, within.xy - within.zw);
    vec2 uv = planar > 0.5 ? vec2(texture(chroma, vec3(c, 0.0)).r, texture(chromaV, vec3(c, 0.0)).r) : texture(chroma, vec3(c, 0.0)).rg;
    vec3 rgb = clamp((toRgb * vec4(texture(luma, vec3(y, 0.0)).r, uv, 1.0)).rgb, 0.0, 1.0);
    color = vec4(rgb, 1.0) * opacity;
}
