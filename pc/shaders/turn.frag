#version 440
// One page on its way in or out: its top and its bottom each have a place of their own, and what
// lies between them follows. The further off, the smaller, softer and fainter it is.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float density; // pixels to a point
    float deep;    // how much smaller it is when away
    float soft;    // how blurred, in points
    vec2 size;     // in points
    vec3 first;    // the top: how far off across and down, in points, and how far gone
    vec3 last;     // the bottom
};
layout(binding = 1) uniform sampler2D source;

void main()
{
    vec3 at = mix(first, last, qt_TexCoord0.y);
    float away = clamp(at.z, 0.0, 1.0), seen = 1.0 - smoothstep(0.08, 0.7, away);
    if (seen <= 0.0) { fragColor = vec4(0.0); return; }
    vec2 p = (qt_TexCoord0 - 0.5) / (1.0 - deep * away) + 0.5 - at.xy / size;

    // Four looks at a smaller copy, spread as wide as its pixels are.
    float r = soft * away * density;
    float level = log2(1.0 + 0.6 * r);
    vec2 by = 0.45 * r / (size * density);
    vec4 c = 0.25 * (textureLod(source, p + by, level) + textureLod(source, p - by, level)
                   + textureLod(source, p + vec2(by.x, -by.y), level) + textureLod(source, p + vec2(-by.x, by.y), level));

    // Where the page ends inside the window it thins out, rather than showing a straight edge.
    vec2 edge = max(vec2(0.001), abs(at.xy) + 0.5 * deep * away * size) / size;
    vec2 inside = smoothstep(vec2(0.0), min(5.0 * edge, vec2(0.3)), min(p, 1.0 - p));
    inside = mix(vec2(1.0), inside, clamp(12.0 * max(away, max(abs(at.x) / size.x, abs(at.y) / size.y)), 0.0, 1.0));
    if (abs(at.x) + abs(at.y) + away < 0.002) inside = vec2(1.0);
    fragColor = c * inside.x * inside.y * seen * qt_Opacity;
}
