#include <metal_stdlib>
using namespace metal;

// The filters over the stream's picture, all in one go. The same sums as the PC app's
// (pc/shaders/picture-filters.glsl), so a profile looks the same on both. A filter that is not
// in use costs one comparison.
//
// The decoder's picture comes in as brightness and colour, and goes out the same way in the same
// format, so the screen shows it exactly as it shows the decoder's own.

/// Laid out as `FilterPass.Numbers`.
struct Numbers {
    float4 level;  // brightness as stored to 0..1: times, plus. Colour as stored to around 0: times, plus
    float4 store;  // and back, in steps: how many brightness has and where it begins, then colour
    float4 steps;  // from a step to what is stored, a colour's largest step, the noise's size, the picture's own step
    float4 toRgb;  // red from Cr, green from Cb and Cr, blue from Cb
    float4 grey;   // what red, green and blue give to brightness
    float4 edges;  // Sharpen, what it takes for grain, Sharpen+ on edges and on texture
    float4 wide;   // clarity, toning, bloom
    float4 tilt;   // how much blur, where the sharp part is, half its height, how fast it ends
    float4 tone;   // exposure, contrast, highlights, shadows
    float4 colour; // gamma, vibrance, whether there is a mix, whether there is a tone
    float4 mixR;
    float4 mixG;
    float4 mixB;
    float4 shade;  // vignette, where it begins, grain, height of the bars
    float4 shape;  // the picture's size, and what moves the grain
};

/// Laid out as `FilterPass.Spread`.
struct Spread {
    float2 reach; // how many dots away the inner and the outer reads are
    float2 kind;  // 0 only spreads, 1 also works out the surroundings, 2 takes the bright parts
};

constexpr sampler smooth(filter::linear, address::clamp_to_edge);

static float most(float3 c) { return max(c.r, max(c.g, c.b)); }
static float least(float3 c) { return min(c.r, min(c.g, c.b)); }

static float3 rgbOf(float light, float2 hue, constant Numbers& n)
{
    return clamp(float3(light + n.toRgb.x * hue.y, light + n.toRgb.y * hue.x + n.toRgb.z * hue.y, light + n.toRgb.w * hue.x), 0.0, 1.0);
}

struct Source {
    texture2d<float> luma;
    texture2d<float> chroma;
    constant Numbers& n;

    float light(float2 p) const { return luma.sample(smooth, p).r * n.level.x + n.level.y; }
    float2 hue(float2 p) const { return chroma.sample(smooth, p).rg * n.level.z + n.level.w; }
};

// Sharpen looks at the four nearest dots, Sharpen+ also at those around them. Whatever differs by
// less than a compressed picture's own faults is left alone, so blocks and noise do not come out.
// What may be added past the brightest and darkest neighbour is little, and least at strong edges,
// where it would be seen as a halo.
static float sharper(Source s, float2 p, float mid)
{
    float4 edges = s.n.edges;
    float2 unit = 1.0 / s.n.shape.xy;
    // Two reads bring all four neighbours and two of the corners.
    float4 after = s.luma.gather(smooth, p + unit * 0.5) * s.n.level.x + s.n.level.y;
    float4 before = s.luma.gather(smooth, p - unit * 0.5) * s.n.level.x + s.n.level.y;
    float n = before.z, so = after.x, w = before.x, e = after.z;
    float low = min(mid, min(min(n, so), min(w, e))), high = max(mid, max(max(n, so), max(w, e))), range = high - low;
    float room = sqrt(clamp(min(low, 1.0 - high) / max(high, 0.004), 0.0, 1.0));
    float around = (n + so + w + e) * 0.25;
    float share = 0.8 * edges.x * room;
    float add = (mid - around) * share / (1.0 - share) * smoothstep(edges.y, edges.y * 3.0, range);
    if (edges.z + edges.w > 0.0) {
        float ring = (s.light(p + unit * float2(1.5, -1.5)) + s.light(p + unit * float2(-1.5, 1.5)) + before.w + after.y) * 0.25;
        float all = max(range, abs(mid - ring) * 2.0), edge = smoothstep(0.04, 0.16, all);
        float gain = edges.z * edge + edges.w * (1.0 - edge) * smoothstep(0.006, 0.018, all);
        add += (mid - mix(around, ring, 0.6)) * gain * 1.6 * sqrt(room);
    }
    float over = max(edges.x, max(edges.z, edges.w)) * 0.5 * range / (1.0 + 10.0 * range);
    return clamp(mid + clamp(add, low - mid - over, high - mid + over), 0.0, 1.0);
}

static float speckle(float2 p)
{
    float3 q = fract(float3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

/// One dot of the picture with every filter on it. `dotAt` is its place, `at` the same from 0 to 1.
static float3 treated(Source s, float2 dotAt, float2 at, float light, float2 hue,
                      texture2d<float> soft, texture2d<float> glow, texture2d<float> near, texture2d<float> far)
{
    constant Numbers& n = s.n;
    if (n.edges.x + n.edges.z + n.edges.w > 0.0) light = sharper(s, at, light);
    if (n.tilt.x > 0.0) {
        float blur = n.tilt.x * smoothstep(0.0, 1.0, (abs(at.y - n.tilt.y) - n.tilt.z) * n.tilt.w);
        if (blur > 0.0) {
            float2 o = 2.0 / n.shape.xy;
            float3 half1 = (near.sample(smooth, at + o).xyz + near.sample(smooth, at - o).xyz) * 0.5;
            float3 all = mix(mix(float3(light, hue), half1, min(blur * 2.5, 1.0)), far.sample(smooth, at).xyz, clamp(blur * 1.67 - 0.67, 0.0, 1.0));
            light = all.x;
            hue = all.yz;
        }
    }
    float3 rgb = rgbOf(light, hue, n);
    float stretch = 1.0; // how far the picture's own steps are pulled apart

    if (n.wide.x != 0.0 || n.wide.y != 0.0) {
        // Where the surroundings have a strong edge they are taken for what the dot itself is, so
        // nothing spills over it. What is left is texture and shading.
        float2 line = soft.sample(smooth, at).rg;
        float base = clamp(line.x * light + line.y, 0.0, 1.0), fine = light - base;
        fine *= fine * fine / (fine * fine + 0.00003); // no more than a block's edge
        float want = light + n.wide.y * 1.7 * base * (1.0 - base) * (0.5 - base) + fine * n.wide.x;
        float times = clamp(max(want, 0.0) / max(light, 0.004), 0.0, 3.0);
        times = mix(1.0, times, smoothstep(0.0, 0.03, light));
        rgb *= times;
        rgb /= max(most(rgb), 1.0);
        stretch *= max(times, 1.0);
    }
    if (n.wide.z > 0.0) rgb += glow.sample(smooth, at).rgb * n.wide.z * max(1.0 - rgb, 0.0);

    if (n.colour.w > 0.5) {
        // The strongest of the three goes through the curve and takes the others along, so no colour
        // turns into another and none is cut off.
        float top = most(rgb), x = max(top, 0.0001);
        x = n.tone.x > 1.0 ? x * n.tone.x / (1.0 + x * (n.tone.x - 1.0)) : x * n.tone.x;
        x += n.tone.y * x * (1.0 - x) * (x - 0.45);
        x += n.tone.z * x * x * (1.0 - x);
        x += n.tone.w * x * (1.0 - x) * (1.0 - x);
        x = pow(max(x, 0.0), n.colour.x) / max(top, 0.0001);
        rgb *= x;
        stretch *= max(x, 1.0);
    }
    if (n.colour.y != 0.0) {
        // Pale colours gain more than strong ones, and none more than the screen can show.
        float grey = dot(rgb, float3(0.2126, 0.7152, 0.0722)), high = most(rgb), low = least(rgb);
        float k = n.colour.y > 0.0 ? 1.0 + n.colour.y * (1.0 - 0.7 * (high - low) / max(high, 0.004)) : 1.0 + n.colour.y;
        k = min(k, max(1.0, min((1.0 - grey) / max(high - grey, 0.0001), grey / max(grey - low, 0.0001))));
        rgb = mix(float3(grey), rgb, k);
    }
    if (n.colour.z > 0.5) {
        // Squares are close enough to light itself, which is what colours are mixed in.
        rgb *= rgb;
        rgb = sqrt(clamp(float3(dot(n.mixR.rgb, rgb), dot(n.mixG.rgb, rgb), dot(n.mixB.rgb, rgb)), 0.0, 1.0));
    }
    if (n.shade.x > 0.0) {
        float2 q = at * 2.0 - 1.0;
        rgb *= 1.0 - n.shade.x * smoothstep(n.shade.y, 1.0, dot(q, q) * 0.5);
    }
    if (n.shade.z > 0.0) {
        float grey = most(rgb);
        rgb *= 1.0 + (speckle(floor(dotAt * 0.6) + n.shape.z) - 0.5) * n.shade.z * (1.0 - 0.6 * grey);
    }
    // Steps that were pulled apart are filled with noise as large as they are. Black gets none.
    float noise = fract(52.9829189 * fract(dot(dotAt, float2(0.06711056, 0.00583715)))) - 0.5;
    rgb += noise * (n.steps.z + n.steps.w * min(stretch - 1.0, 3.0)) * min(most(rgb) * 170.0, 1.0);
    if (n.shade.w > 0.0) rgb *= clamp((min(at.y, 1.0 - at.y) - n.shade.w) * n.shape.y + 0.5, 0.0, 1.0);
    return clamp(rgb, 0.0, 1.0);
}

/// One dot of colour and the four of brightness it belongs to. The four are treated with that
/// very colour and theirs is put together again, so what no filter changes comes out as it was.
kernel void pictureFilters(texture2d<float> luma [[texture(0)]],
                           texture2d<float> chroma [[texture(1)]],
                           texture2d<float> soft [[texture(2)]],
                           texture2d<float> glow [[texture(3)]],
                           texture2d<float> near [[texture(4)]],
                           texture2d<float> far [[texture(5)]],
                           texture2d<float, access::write> lumaOut [[texture(6)]],
                           texture2d<float, access::write> chromaOut [[texture(7)]],
                           constant Numbers& n [[buffer(0)]],
                           uint2 id [[thread_position_in_grid]])
{
    Source s = { luma, chroma, n };
    uint2 size = uint2(luma.get_width(), luma.get_height());
    // The last group of dots can reach past the edge.
    if (id.x >= chroma.get_width() || id.y >= chroma.get_height()) return;
    float2 hue = chroma.read(id).rg * n.level.z + n.level.w;
    float2 sum = 0.0;
    float count = 0.0;
    for (uint i = 0; i < 4; ++i) {
        uint2 p = id * 2 + uint2(i & 1, i >> 1);
        if (p.x >= size.x || p.y >= size.y) continue;
        float2 dotAt = float2(p) + 0.5;
        float light = luma.read(p).r * n.level.x + n.level.y;
        float3 rgb = treated(s, dotAt, dotAt / n.shape.xy, light, hue, soft, glow, near, far);
        float y = dot(rgb, n.grey.rgb);
        sum += float2((rgb.b - y) / n.toRgb.w, (rgb.r - y) / n.toRgb.x);
        count += 1.0;
        lumaOut.write(float4(round(y * n.store.x + n.store.y) * n.steps.x), p);
    }
    float2 mean = sum / max(count, 1.0);
    chromaOut.write(float4(clamp(round(mean * n.store.z + n.store.w), 0.0, n.steps.y) * n.steps.x, 0.0, 1.0), id);
}

/// The picture at a quarter of its size: brightness and colour.
kernel void pictureSmall(texture2d<float> luma [[texture(0)]],
                         texture2d<float> chroma [[texture(1)]],
                         texture2d<float, access::write> out [[texture(2)]],
                         constant Numbers& n [[buffer(0)]],
                         uint2 id [[thread_position_in_grid]])
{
    if (id.x >= out.get_width() || id.y >= out.get_height()) return;
    Source s = { luma, chroma, n };
    float2 at = (float2(id) + 0.5) / float2(out.get_width(), out.get_height()), o = 1.0 / n.shape.xy;
    float sum = s.light(at + o) + s.light(at - o) + s.light(at + float2(o.x, -o.y)) + s.light(at + float2(-o.x, o.y));
    out.write(float4(sum * 0.25, s.hue(at), 1.0), id);
}

/// Spreads a small picture out over what lies around each dot, in sixteen reads.
kernel void pictureSpread(texture2d<float> source [[texture(0)]],
                          texture2d<float, access::write> out [[texture(1)]],
                          constant Numbers& n [[buffer(0)]],
                          constant Spread& s [[buffer(1)]],
                          uint2 id [[thread_position_in_grid]])
{
    if (id.x >= out.get_width() || id.y >= out.get_height()) return;
    float2 at = (float2(id) + 0.5) / float2(out.get_width(), out.get_height());
    float2 unit = 1.0 / float2(source.get_width(), source.get_height());
    float4 sum = 0.0;
    float4 along = float4(-s.reach.y, -s.reach.x, s.reach.x, s.reach.y), share = float4(0.17, 0.33, 0.33, 0.17);
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
        float4 c = source.sample(smooth, at + float2(along[x], along[y]) * unit);
        if (s.kind.x > 1.5) {
            float over = clamp((c.x - 0.6) * 2.5, 0.0, 1.0);
            c = float4(rgbOf(c.x, c.yz, n) * over * over, 1.0);
        } else {
            c.w = c.x * c.x;
        }
        sum += c * share[x] * share[y];
    }
    if (s.kind.x > 0.5 && s.kind.x < 1.5) {
        // The straight line that best turns a dot's brightness into its surroundings': level where
        // little goes on, and the dot itself where there is an edge.
        float much = max(sum.w - sum.x * sum.x, 0.0) * 200.0, a = much * much / (much * much + 1.0);
        sum = float4(a, sum.x * (1.0 - a), 0.0, 1.0);
    }
    out.write(sum, id);
}
