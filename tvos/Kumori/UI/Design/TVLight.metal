#include <metal_stdlib>
using namespace metal;

// Kumori's light: the two lights in the edge of whatever has focus, and the two soft ones that
// wander behind everything. Kumori for PC draws the same.

/// The edge of a piece of glass, drawn over what it lies on. Two lights in it, always across from
/// each other: on the way they are brighter and drag a soft tail, and at rest they are two quiet
/// patches in opposite corners. `head` is where the upper one is, in rounds clockwise from the
/// middle of the top, and `run` how fast it goes, less than 0 the other way round.
[[ stitchable ]] half4 kumoriGleam(float2 position, half4 color, float2 size, float radius, float amount, float head, float run) {
    float2 at = position - size * 0.5;
    float2 straight = size * 0.5 - radius;
    float2 q = abs(at) - straight;
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
    float bend = clamp(1.0 + d / 13.0, 0.0, 1.0);
    if (bend <= 0.0 || amount <= 0.0) return half4(0.0h);

    // How far round the edge this is.
    float quarter = straight.x + straight.y + radius * 1.5708;
    float l = q.x > 0.0 && q.y > 0.0 ? straight.x + radius * atan2(q.x, q.y)
            : q.x > q.y ? quarter - min(abs(at.y), straight.y) : min(abs(at.x), straight.x);
    if (at.x >= 0.0) l = at.y < 0.0 ? l : 2.0 * quarter - l;
    else l = at.y < 0.0 ? 4.0 * quarter - l : 2.0 * quarter + l;

    float fast = abs(run);
    float off = (fract(2.0 * (l / (4.0 * quarter) - head) + 0.5) - 0.5) * 0.5;
    // Red a little ahead and blue a little behind, as long as it goes: glass splits it a little.
    float3 ahead = (run < 0.0 ? -off : off) + float3(-0.008, 0.0, 0.008) * fast;
    float3 wide = mix(float3(0.06), mix(float3(0.085), float3(0.036), step(0.0, ahead)), fast);
    float3 light = mix(0.6, 0.9, fast) * exp(-0.5 * ahead * ahead / (wide * wide));

    // A line that swells with the light, and a softer one in the depth of the glass. The rest of
    // the rim is a little darker than the picture, so it reads as an edge on bright art.
    float line = (d + 1.2 + 1.6 * light.g) / (0.9 + 2.2 * light.g);
    float3 shine = min(float3(1.0), exp(-line * line) * (0.13 + 0.87 * light) + 0.42 * light * bend * bend) * amount;
    float dark = 0.22 * amount * bend * bend;
    float cover = 1.0 - (1.0 - dark) * (1.0 - max(shine.r, max(shine.g, shine.b)));
    return half4(half3(shine), half(cover));
}

static float kumori_spot(float2 off, float2 wide) {
    off /= wide;
    return exp(-0.5 * dot(off, off));
}

/// The background: two soft lights of a warm grey that wander over black. `spots` are their
/// places over the screen and `swell` how large they are. The grain is finer than one step of
/// eight bits, and hides the steps of slopes this gentle.
[[ stitchable ]] half4 kumoriAmbient(float2 position, half4 color, float2 size, float4 spots, float2 swell) {
    float2 uv = position / size;
    float a = 0.93 * kumori_spot(uv - spots.xy, float2(0.155, 0.34) * swell.x);
    float b = 0.5 * kumori_spot(uv - spots.zw, float2(0.15, 0.22) * swell.y);
    // Over one another they are no brighter than one.
    float3 c = float3(0.216, 0.192, 0.196) * (1.0 - (1.0 - a) * (1.0 - b)) + 0.004;
    float grain = fract(52.9829189 * fract(dot(position * 2.0, float2(0.06711056, 0.00583715))));
    return half4(half3(c + (grain - 0.5) / 255.0), 1.0h);
}
