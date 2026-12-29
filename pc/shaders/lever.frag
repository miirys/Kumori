#version 440
// What fills a trigger's lever. Its surface swells while it rises and dips while it falls, by as much in
// the middle as at the sides, so that its height stays the reading.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;
    float level;
    float swell;   // in points
    float corner;
};

void main()
{
    vec2 p = qt_TexCoord0 * size;
    float px = max(fwidth(p.x), 1e-4), x = 2.0 * p.x / size.x - 1.0;
    vec2 q = abs(p - 0.5 * size) - 0.5 * size + corner;
    float box = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - corner;
    float full = swell * (1.0 - smoothstep(0.9, 1.0, level));
    float top = size.y * (1.0 - level) - full * (0.5 - 1.5 * x * x);
    float steep = 6.0 * full * x / size.x;
    float d = max(box, (top - p.y) / sqrt(1.0 + steep * steep));
    // A little brighter just under the surface.
    float v = 0.93 + 0.07 * exp(-max(p.y - top, 0.0) / 26.0);
    float a = clamp(0.5 - d / px, 0.0, 1.0) * smoothstep(0.0, 0.004, level);
    fragColor = vec4(vec3(v) * a, a) * qt_Opacity;
}
