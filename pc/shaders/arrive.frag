#version 440
#extension GL_GOOGLE_include_directive : require
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float density; // pixels to a point
    vec2 size;     // in points, like everything below
    vec4 slot;     // the whole bar
    float end;     // where the bar ends
    float shown;   // how much of the bar is to be seen
    float go;      // how far the game has come in
};
#include "parting.glsl"

float inside(float d) { return clamp(0.5 - d * density, 0.0, 1.0); }
float bar(vec2 p, float end)
{
    float r = slot.w * 0.5, x = clamp(p.x, slot.x + r, max(slot.x + r, end - r));
    return length(p - vec2(x, slot.y + r)) - r;
}

// The page with its bar on it. Once it is full its light goes out into the picture, from the bar to the far
// corner, and lights it up. Where the light has been the picture gives way to the game behind it.
void main()
{
    vec2 p = qt_TexCoord0 * size;
    float edge = bar(p, end), far = clamp(max(0.0, edge) / (1.02 * size.x), 0.0, 1.0);
    vec4 c = parting(qt_TexCoord0, size, density, go, smoothstep(0.0, 1.0, far));
    float rest = shown * (1.0 - smoothstep(0.12, 0.36, go));
    if (go > 0.0) {
        float here = shown * smoothstep(0.05 + 0.3 * far, 0.32 + 0.34 * far, go) * (1.0 - smoothstep(0.5, 0.95, go));
        // More of its own colours than of white, which would lie on it like fog.
        c.rgb *= 1.0 + 1.9 * here;
        c.rgb += c.a * vec3(0.11, 0.115, 0.125) * shown * smoothstep(0.04, 0.24, go) * (1.0 - smoothstep(0.2, 0.7, go)) * exp(-max(0.0, edge) / (40.0 + 1500.0 * go * go));
    }
    c = mix(c, vec4(1.0), 0.22 * rest * inside(bar(p, slot.x + slot.z)));
    c = mix(c, vec4(1.0), rest * inside(edge));
    if (go > 0.0) c.rgb = max(vec3(0.0), c.rgb + grain(gl_FragCoord.xy) * c.a);
    fragColor = c * qt_Opacity;
}
