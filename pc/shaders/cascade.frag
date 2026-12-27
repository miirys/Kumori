#version 440
// A page of Settings on its way in: its blocks come one after the other, each in one piece, and each
// sharpens from its top down. On its way out, or drawn aside, it goes as a whole, as in turn.frag.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float density; // pixels to a point
    float deep;    // how much smaller it is when away
    float soft;    // how blurred, in points
    float time;    // since it began to come, in seconds
    float pace;    // how fast a block settles
    float lag;     // from one block to the next
    vec2 size;     // in points, like the rest
    vec2 from;     // where a block comes from
    vec3 first;    // the whole page: how far off its top is across and down, and how far gone
    vec3 last;     // and its bottom
    vec4 cutsA;    // where one block ends and the next begins, far down where there are no more
    vec4 cutsB;
};
layout(binding = 1) uniform sampler2D source;

// What is still left of the way after so long: it sets off fast and lands softly.
float left(float t) { t = max(0.0, t) * pace; return (1.0 + t) * exp(-t); }

void main()
{
    vec3 at = mix(first, last, qt_TexCoord0.y);
    float gone = clamp(at.z, 0.0, 1.0);
    vec2 p = (qt_TexCoord0 - 0.5) * size / (1.0 - deep * gone) + 0.5 * size - at.xy;
    float cuts[8] = float[8](cutsA.x, cutsA.y, cutsA.z, cutsA.w, cutsB.x, cutsB.y, cutsB.z, cutsB.w);
    vec4 sum = vec4(0.0);
    float top = -1e4;
    for (int i = 0; i < 8; ++i) {
        float bottom = cuts[i], t = time - lag * float(i), a = left(t);
        vec2 mid = vec2(0.5 * size.x, 0.5 * (clamp(top, 0.0, size.y) + clamp(bottom, 0.0, size.y)));
        vec2 s = (p - from * a - mid) / (1.0 - deep * a) + mid;
        if (s.y >= top && s.y < bottom) {
            float b = left(t - 0.16 * clamp((s.y - max(top, 0.0)) / 480.0, 0.0, 1.5)), away = max(b, gone);
            // Four looks at a smaller copy, spread as wide as its pixels are.
            float r = soft * away * density, level = log2(1.0 + 0.6 * r);
            vec2 by = 0.45 * r / (size * density), uv = s / size;
            vec4 c = 0.25 * (textureLod(source, uv + by, level) + textureLod(source, uv - by, level)
                           + textureLod(source, uv + vec2(by.x, -by.y), level) + textureLod(source, uv + vec2(-by.x, by.y), level));
            // What the window cuts off thins out there while it moves.
            vec2 inside = clamp(min(s, size - s) / max(1.0, 60.0 * away) + 0.5, 0.0, 1.0);
            c *= inside.x * inside.y * (1.0 - smoothstep(0.1, 0.9, b)) * (1.0 - smoothstep(0.08, 0.7, gone));
            sum = c + sum * (1.0 - c.a);
        }
        if (bottom > size.y + 400.0) break;
        top = bottom;
    }
    fragColor = sum * qt_Opacity;
}
