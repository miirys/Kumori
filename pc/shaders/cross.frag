#version 440
// A directional pad: one cross, of which each arm lights by itself.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;
    float arm;     // half as wide as an arm
    float corner;
    vec4 held;     // up, down, left, right
};

float bar(vec2 p, vec2 half_)
{
    vec2 q = abs(p) - half_ + corner;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - corner;
}

void main()
{
    vec2 p = (qt_TexCoord0 - 0.5) * size;
    float px = max(fwidth(p.x), 1e-4), l = size.x * 0.5 - 1.0;
    float a = bar(p, vec2(arm, l)), b = bar(p, vec2(l, arm)), h = max(14.0 - abs(a - b), 0.0) / 14.0;
    float d = min(a, b) - h * h * 3.5;
    // An arm lights up to the hub, which stays as it is.
    vec4 there = clamp((vec4(-p.y, p.y, -p.x, p.x) - arm) / px + 0.5, 0.0, 1.0);
    float on = min(1.0, dot(there, held));
    // A dimple in the middle, so it reads as one piece.
    float rest = 0.15 + 0.02 * -p.y / l - 0.035 * (1.0 - smoothstep(arm * 0.45, arm * 0.75, length(p)));
    fragColor = vec4(mix(rest, 1.0, on)) * clamp(0.5 - d / px, 0.0, 1.0) * qt_Opacity;
}
