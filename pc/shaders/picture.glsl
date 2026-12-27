// What every way of drawing the picture shares. Direct3D decoders keep their pictures in one texture
// of many layers (LAYERS), and only a picture with filters needs their numbers (FILTERS).
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 matrix;
    mat4 toRgb;
    vec2 chromaShift;
    float opacity;
    float planar;
#ifdef LAYERS
    vec4 within; // the part of the textures the picture fills, and the size of one of its dots
#endif
    vec4 detail; // the size of one of the picture's dots, how crisp to make it, and whether it is drawn at another size
    vec4 finish; // how much noise, how closely colour keeps to brightness, the picture's own steps, and whether it is shown dot for dot
    vec4 among;  // whether it is in HDR and has to be brought down to the colours of everything else
#ifdef FILTERS
    vec4 level;   // from the picture's brightness to 0..1 and back: times, plus, one over times
    vec4 edges;   // Sharpen, one over what it takes for grain, Sharpen+ on edges and on texture
    vec4 wide;    // clarity, toning, bloom
    vec4 tilt;    // how much blur, where the sharp part is, half its height, how fast it ends
    vec4 tone;    // exposure, contrast, highlights, shadows
    vec4 colour;  // gamma, vibrance, whether there is a mix, whether there is a tone
    vec4 mixR, mixG, mixB;
    vec4 shade;   // vignette, where it begins, grain, height of the bars
    vec4 shape;   // the item's size in points, how round its corners are, and what moves the grain
#endif
};
#ifdef LAYERS
#define WHOLE within.xy
layout(binding = 1) uniform sampler2DArray luma;
layout(binding = 2) uniform sampler2DArray chroma;
layout(binding = 3) uniform sampler2DArray chromaV;

// Decoders round the size up. What lies beyond the picture must not bleed into its edge.
float bright(vec2 p) { return texture(luma, vec3(min(p, within.xy - within.zw * 0.5), 0.0)).r; }
vec2 hue(vec2 p)
{
    vec3 c = vec3(min(p, within.xy - within.zw), 0.0);
    return planar > 0.5 ? vec2(texture(chroma, c).r, texture(chromaV, c).r) : texture(chroma, c).rg;
}
#else
#define WHOLE vec2(1.0)
layout(binding = 1) uniform sampler2D luma;
layout(binding = 2) uniform sampler2D chroma;
layout(binding = 3) uniform sampler2D chromaV;

float bright(vec2 p) { return texture(luma, p).r; }
vec2 hue(vec2 p) { return planar > 0.5 ? vec2(texture(chroma, p).r, texture(chromaV, p).r) : texture(chroma, p).rg; }
#endif

// Brightness, where the eye finds detail. At the picture's own size it is read as it is or made
// crisper by what its four neighbours leave room for. At any other size it goes through a cubic
// curve, steeper the crisper it is meant to be, and kept within its nearest dots so that edges get
// no halos.
float detailed(vec2 p)
{
    vec2 unit = detail.xy;
    if (detail.w < 0.5) {
        float mid = bright(p);
        if (detail.z <= 0.0) return mid;
        float n = bright(p - vec2(0.0, unit.y)), s = bright(p + vec2(0.0, unit.y)), w = bright(p - vec2(unit.x, 0.0)), e = bright(p + vec2(unit.x, 0.0));
        float low = min(mid, min(min(n, s), min(w, e))), high = max(mid, max(max(n, s), max(w, e)));
        float room = sqrt(clamp(min(low, 1.0 - high) / max(high, 0.004), 0.0, 1.0)) * detail.z * -0.16;
        return clamp((mid + (n + s + w + e) * room) / (1.0 + 4.0 * room), low, high);
    }
    float a = -0.5 - 0.4 * detail.z;
    vec2 at = p / unit, base = floor(at - 0.5) + 0.5, f = at - base;
    vec2 w0 = a * f * (1.0 + f * (f - 2.0));
    vec2 w1 = 1.0 + f * f * ((a + 2.0) * f - (a + 3.0));
    vec2 w3 = a * f * f * (1.0 - f);
    vec2 w2 = 1.0 - w0 - w1 - w3, w12 = w1 + w2;
    vec2 p0 = (base - 1.0) * unit, p12 = (base + w2 / w12) * unit, p3 = (base + 2.0) * unit;
    float sum = (bright(vec2(p0.x, p0.y)) * w0.x + bright(vec2(p12.x, p0.y)) * w12.x + bright(vec2(p3.x, p0.y)) * w3.x) * w0.y
        + (bright(vec2(p0.x, p12.y)) * w0.x + bright(vec2(p12.x, p12.y)) * w12.x + bright(vec2(p3.x, p12.y)) * w3.x) * w12.y
        + (bright(vec2(p0.x, p3.y)) * w0.x + bright(vec2(p12.x, p3.y)) * w12.x + bright(vec2(p3.x, p3.y)) * w3.x) * w3.y;
    float c00 = bright(base * unit), c10 = bright((base + vec2(1.0, 0.0)) * unit), c01 = bright((base + vec2(0.0, 1.0)) * unit), c11 = bright((base + 1.0) * unit);
    return clamp(sum, min(min(c00, c10), min(c01, c11)), max(max(c00, c10), max(c01, c11)));
}

// Colour comes at half the picture's size. Smoothed over that, it runs past the edges of coloured
// text and signs. So of the four samples around a dot, the ones that lie on dots as bright as this
// one count for the most.
vec2 hues(vec2 p, float mid)
{
    if (finish.y <= 0.0) return hue(p);
    vec2 unit = detail.xy * 2.0, at = p / unit - 0.5, base = floor(at) + 0.5, f = fract(at);
    vec2 a = base * unit, b = a + vec2(unit.x, 0.0), c = a + vec2(0.0, unit.y), d = a + unit;
    vec4 far = (mid - vec4(bright(a - chromaShift), bright(b - chromaShift), bright(c - chromaShift), bright(d - chromaShift))) * finish.y;
    vec4 share = (vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y) + 0.02) / (1.0 + far * far);
    return (hue(a) * share.x + hue(b) * share.y + hue(c) * share.z + hue(d) * share.w) / (share.x + share.y + share.z + share.w);
}

#include "hdr.glsl"

// A picture of ten bits has steps finer than a window of eight can show. A little noise, always the
// same for a dot, keeps dark skies from falling into bands.
float grain() { return (fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5) * finish.x; }
