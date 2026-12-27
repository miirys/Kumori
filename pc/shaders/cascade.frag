#version 440
// A page of Settings on its way in or out. The surfaces its rows lie on are taken out of its layer and
// drawn on their own, where Folds has them: they stay while one page's words make way for the next one's.
// The words come row by row, each a little behind the one before it.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float density; // pixels to a point
    float deep;    // how much smaller the page is when away
    float soft;    // how blurred, in points
    float time;    // since it began to come, in seconds
    float pace;    // how fast a row settles
    float lag;     // from one row to the next
    float lead;    // the row that comes first
    float at;      // how far the page is scrolled
    float room;    // from the layer's sides to the page's
    float melt;    // 1 as the surfaces set off, 0 once they lie still
    float bare;    // 1 for a page that leaves its surfaces to the next
    vec2 size;     // in points, like the rest
    vec2 from;     // where a row comes from
    vec2 drift;    // how far the surfaces are pushed along
    vec3 first;    // the whole page: how far off its top is across and down, and how far gone
    vec3 last;     // and its bottom
    mat4 endsA;    // where one row ends and the next begins, far down where there are no more
    mat4 endsB;
    mat4 own;      // the tops of its surfaces in the first two rows, their bottoms in the others
    mat4 faces;    // and where they are drawn, in the window
};
layout(binding = 1) uniform sampler2D source;

const float ground = 19.0 / 255.0; // as in Group

// What is still left of the way after so long: it sets off fast and lands softly.
float left(float t, float w) { t = max(0.0, t) * w; return (1.0 + t) * exp(-t); }

// How far it is to the nearest surface, less than 0 on one.
float reach(vec2 p, mat4 m)
{
    float d = 1e4;
    for (int i = 0; i < 8; ++i) {
        float top = m[i % 4][i / 4], bottom = m[i % 4][2 + i / 4], h = 0.5 * (bottom - top);
        if (h < 0.5) continue;
        float r = min(24.0, h);
        vec2 q = abs(p - vec2(0.5 * size.x, top + h)) - vec2(0.5 * size.x - room, h) + r;
        d = min(d, length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r);
    }
    return d;
}
float cover(float d, float wide) { return clamp(0.5 - 0.5 * d / wide, 0.0, 1.0); }

void main()
{
    vec3 off = mix(first, last, qt_TexCoord0.y);
    float gone = clamp(off.z, 0.0, 1.0), sharp = 0.5 / density;
    vec2 here = qt_TexCoord0 * size, p = (here - 0.5 * size) / (1.0 - deep * gone) + 0.5 * size - off.xy;
    float now = reach(here - drift, faces);
    vec4 sum = vec4(0.0);
    float top = -1e4, y = p.y + at, low = min(0.0, from.y), high = max(0.0, from.y);
    for (int i = 0; i < 32; ++i) {
        float bottom = i < 16 ? endsA[i % 4][i / 4] : endsB[i % 4][i / 4 - 4];
        if (y >= top + low && y < bottom + high) {
            // The name comes first, and with it the row it begins at. Each one after is in a little less of a hurry.
            float n = i == 0 ? 0.0 : abs(float(i) - lead);
            float a = left(time - lag * n - 0.02 * min(n, 1.0), pace * (1.0 - 0.012 * min(n, 14.0)));
            vec2 s = p - from * a;
            if (s.y + at >= top && s.y + at < bottom) {
                float away = max(a, gone);
                // Four looks at a smaller copy, spread as wide as its pixels are.
                float r = soft * away * density, level = log2(1.0 + 0.6 * r);
                vec2 by = 0.45 * r / (size * density), uv = s / size;
                vec4 c = 0.25 * (textureLod(source, uv + by, level) + textureLod(source, uv - by, level)
                               + textureLod(source, uv + vec2(by.x, -by.y), level) + textureLod(source, uv + vec2(-by.x, by.y), level));
                float on = cover(reach(vec2(s.x, s.y + at), own), max(sharp, soft * away)), g = ground * on;
                c.a = (c.a - g) / (1.0 - g);
                c.rgb -= g * (1.0 - c.a);
                // New words are only seen where their surface has got to, and all thin out where the window ends.
                vec2 inside = clamp(min(s, size - s) / max(1.0, 60.0 * away) + 0.5, 0.0, 1.0);
                c *= mix(1.0, cover(now + 12.0, 14.0), on * smoothstep(0.0, 0.4, melt) * (1.0 - bare)) * inside.x * inside.y
                   * (1.0 - smoothstep(0.1, 0.88, a)) * (1.0 - smoothstep(0.08, 0.7, gone));
                sum = c + sum * (1.0 - c.a);
            }
        }
        if (bottom > at + size.y + 200.0) break;
        top = bottom;
    }
    float under = ground * cover(now, sharp) * (1.0 - bare);
    fragColor = (sum + under * (1.0 - sum.a)) * qt_Opacity;
}
