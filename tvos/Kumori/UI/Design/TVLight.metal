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
    amount *= clamp(0.5 - d, 0.0, 1.0);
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

// MARK: The opening

static float kumori_ease(float t) {
    t = clamp(t, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

static float4 kumori_sky(texture2d<half> cloud, float2 at) {
    constexpr sampler soft(coord::normalized, address::clamp_to_edge, filter::linear);
    return float4(cloud.sample(soft, (fract(at) * 256.0 + 1.0) / 258.0));
}

/// The two lights of `kumoriAmbient`, where that has them when a page comes up, on a bank of slow
/// cloud, which parts as `leave` goes from 0 to 1. `cloud` holds three kinds of noise that tile,
/// with one more pixel all round so that they do without a seam.
[[ stitchable ]] half4 kumoriCloud(float2 position, half4 color, float2 size, float clock, float leave, texture2d<half> cloud) {
    float2 uv = position / size;
    float2 p = (position - 0.5 * size) / 1080.0;
    float going = mix(leave, kumori_ease(leave), 0.6);

    // It sets off fast, runs out into a slow drift, and comes closer as it parts.
    float run = clock * 0.011 + 0.17 * (1.0 - exp(-3.4 * clock)) + 0.05 * going;
    float2 q = p * float2(0.24, 0.42) / (1.0 + 0.55 * going);
    float2 slow = kumori_sky(cloud, q * 0.7 + float2(0.31 - 0.35 * run, 0.12 + 0.0031 * clock)).rg - 0.5;
    float2 body = q + slow * float2(0.07, 0.10) + float2(-run, 0.02);
    float thick = kumori_sky(cloud, body).b;
    float lit = thick - kumori_sky(cloud, body + float2(0.006, -0.035)).b;
    float wisp = kumori_sky(cloud, q * 2.3 - slow * 0.21 + float2(-1.7 * run, 0.4 - 0.004 * clock)).g;
    float dens = 0.62 * thick + 0.38 * wisp;

    float a = 0.93 * kumori_spot(uv - float2(0.47, 0.30), float2(0.155, 0.34));
    float b = 0.5 * kumori_spot(uv - float2(0.79, 0.54), float2(0.15, 0.22));
    float3 light = float3(0.216, 0.192, 0.196) * (1.0 - (1.0 - a) * (1.0 - b)) + 0.004;
    float rise = 1.0 - exp(-clock * clock * 22.0);
    // Lit from above, so that a bank has a bright shoulder and is dark under it.
    float bank = smoothstep(0.22, 0.72, dens);
    float3 c = light * 0.34 + (light + 0.012) * bank * (0.95 + 2.6 * lit);
    c = mix(float3(8.0 / 255.0), c, rise);

    // Where the cloud is thin it opens first.
    float cover = 1.0 - kumori_ease((going * 1.5 - dens) / 0.7);
    float grain = fract(52.9829189 * fract(dot(position * 2.0, float2(0.06711056, 0.00583715))));
    c = max(c + (grain - 0.5) / 255.0, 0.0);
    return half4(half3(c * cover), half(cover));
}

static float kumori_hash(float2 n) {
    return fract(sin(dot(n, float2(127.1, 311.7))) * 43758.5453);
}

static float kumori_noise(float2 p) {
    float2 i = floor(p), f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(kumori_hash(i), kumori_hash(i + float2(1, 0)), f.x),
               mix(kumori_hash(i + float2(0, 1)), kumori_hash(i + float2(1, 1)), f.x), f.y);
}

/// The mark gathering out of the cloud as `come` goes to 1, and going the way it came with `go`.
[[ stitchable ]] half4 kumoriGather(float2 position, half4 color, float come, float go, float clock) {
    if (color.a <= 0.0h) return color;
    float2 at = position / 90.0 + float2(-0.25 * clock, 0.0);
    float wisp = 0.65 * kumori_noise(at) + 0.35 * kumori_noise(at * 2.7 + 7.0);
    float there = kumori_ease((come * 1.7 - wisp) / 0.7) * (1.0 - kumori_ease((go * 1.7 - wisp) / 0.7));
    return color * half(there);
}
