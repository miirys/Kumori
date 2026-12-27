// The picture with filters, all in one go. A filter that is not in use costs one comparison. On a
// small graphics chip it is the arithmetic that takes the time, so there is little of it: a line that
// stops at both ends in place of a curve wherever nobody can tell.
layout(binding = 4) uniform sampler2D soft; // what the surroundings of a dot are like, see picture-spread.frag
layout(binding = 5) uniform sampler2D glow; // the light around bright things
layout(binding = 6) uniform sampler2D near; // the picture at a quarter of its size
layout(binding = 7) uniform sampler2D far;  // and at an eighth, blurred

float most(vec3 c) { return max(c.r, max(c.g, c.b)); }
float least(vec3 c) { return min(c.r, min(c.g, c.b)); }

// The four dots around a corner, from the lower left one on against the clock.
vec4 four(vec2 p)
{
#if defined(QSHADER_HLSL) || defined(QSHADER_MSL) || (defined(QSHADER_GLSL) && (QSHADER_GLSL_VERSION >= 400 || (defined(QSHADER_GLSL_ES) && QSHADER_GLSL_VERSION >= 310)))
#ifdef LAYERS
    return textureGather(luma, vec3(min(p, within.xy - within.zw), 0.0));
#else
    return textureGather(luma, p);
#endif
#else
    vec2 o = detail.xy * 0.5;
    return vec4(bright(p + vec2(-o.x, o.y)), bright(p + o), bright(p + vec2(o.x, -o.y)), bright(p - o));
#endif
}

// The same as hues(), with one question about the planes in place of one at every read. A graphics
// card that has to wait at each of them takes noticeably longer.
vec2 huesAtOnce(vec2 p, float mid)
{
    vec2 unit = detail.xy * 2.0, at = p / unit - 0.5, base = floor(at) + 0.5, f = fract(at);
    vec2 a = base * unit, b = a + vec2(unit.x, 0.0), c = a + vec2(0.0, unit.y), d = a + unit;
    vec4 around = vec4(bright(a - chromaShift), bright(b - chromaShift), bright(c - chromaShift), bright(d - chromaShift));
    vec2 ha, hb, hc, hd;
    if (planar > 0.5) {
        ha = hue(a);
        hb = hue(b);
        hc = hue(c);
        hd = hue(d);
    } else {
#ifdef LAYERS
        vec2 end = within.xy - within.zw;
        ha = texture(chroma, vec3(min(a, end), 0.0)).rg;
        hb = texture(chroma, vec3(min(b, end), 0.0)).rg;
        hc = texture(chroma, vec3(min(c, end), 0.0)).rg;
        hd = texture(chroma, vec3(min(d, end), 0.0)).rg;
#else
        ha = texture(chroma, a).rg;
        hb = texture(chroma, b).rg;
        hc = texture(chroma, c).rg;
        hd = texture(chroma, d).rg;
#endif
    }
    vec4 far = (mid - around) * finish.y;
    vec4 share = (vec4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y) + 0.02) / (1.0 + far * far);
    return (ha * share.x + hb * share.y + hc * share.z + hd * share.w) / (share.x + share.y + share.z + share.w);
}

// Sharpen looks at the four nearest dots, Sharpen+ also at those around them. Whatever differs by
// less than a compressed picture's own faults is left alone, so blocks and noise do not come out.
// What may be added past the brightest and darkest neighbour is little, and least at strong edges,
// where it would be seen as a halo.
float sharper(float mid, vec4 cross, float ring)
{
    float n = cross.x, s = cross.y, w = cross.z, e = cross.w;
    float low = min(mid, min(min(n, s), min(w, e))), high = max(mid, max(max(n, s), max(w, e))), range = high - low;
    float room = clamp(min(low * 5.0, (1.0 - high) * 3.0), 0.0, 1.0);
    float around = (n + s + w + e) * 0.25, much = edges.x * room;
    float add = (mid - around) * much * (0.8 + 2.4 * much * much) * clamp(range * edges.y - 0.5, 0.0, 1.0);
    if (edges.z + edges.w > 0.0) {
        float all = max(range, abs(mid - ring) * 2.0), edge = clamp(all * 8.0 - 0.3, 0.0, 1.0);
        add += (mid - mix(around, ring, 0.6)) * mix(edges.w * clamp(all * 80.0 - 0.5, 0.0, 1.0), edges.z, edge) * room * 1.6;
    }
    float over = min(range * 0.4, 0.045) * max(edges.x, max(edges.z, edges.w));
    return mid + clamp(add, low - mid - over, high - mid + over);
}

void main()
{
    vec2 p = at * WHOLE;
    float cover = 1.0, blur = 0.0;
    vec2 spread = vec2(0.0);
    if (shape.z > 0.0) {
        // Smaller than it was made, several of its dots share one of the screen's and all of them count.
        vec2 pos = at * shape.xy, one = vec2(length(vec2(dFdx(pos.x), dFdy(pos.x))), length(vec2(dFdx(pos.y), dFdy(pos.y))));
        spread = max(one / shape.xy * WHOLE - detail.xy, 0.0) * 0.5;
        vec2 away = abs(pos - shape.xy * 0.5) - shape.xy * 0.5 + shape.z;
        cover = clamp((shape.z - length(max(away, 0.0)) - min(max(away.x, away.y), 0.0)) / one.x, 0.0, 1.0);
    }
    if (tilt.x > 0.0) blur = tilt.x * smoothstep(0.0, 1.0, (abs(at.y - tilt.y) - tilt.z) * tilt.w);

    // Everything is read before any of it is used. Waiting for one read after the other takes longer
    // than the reads do.
    bool local = wide.x != 0.0 || wide.y != 0.0;
    vec2 line = local ? texture(soft, at).rg : vec2(0.0);
    vec3 lamps = wide.z > 0.0 ? texture(glow, at).rgb : vec3(0.0);
    vec3 dots = vec3(0.0); // brightness from 0 to 1, and colour as it came
    if (blur < 0.4) {
        // Beyond that nothing of the sharp picture is left to be seen.
        vec2 unit = detail.xy;
        bool sharpen = edges.x + edges.z + edges.w > 0.0, plus = edges.z + edges.w > 0.0;
        vec4 cross = vec4(0.0);
        float ring = 0.0;
        if (finish.w > 0.5) {
            // Dot for dot, two reads bring the dot and all four neighbours. That is no slower than the
            // dot alone, so it is done whether they are needed or not.
            vec4 after = four(p + unit * 0.5), before = four(p - unit * 0.5);
            if (plus) ring = bright(p + unit * vec2(1.5, -1.5)) + bright(p + unit * vec2(-1.5, 1.5));
            dots = vec3(after.w, finish.y > 0.0 ? huesAtOnce(p + chromaShift, after.w) : hue(p + chromaShift));
            cross = vec4(before.z, after.x, before.x, after.z);
            ring = (ring + before.w + after.y) * 0.25;
        } else {
            if (sharpen) cross = vec4(bright(p - vec2(0.0, unit.y)), bright(p + vec2(0.0, unit.y)), bright(p - vec2(unit.x, 0.0)), bright(p + vec2(unit.x, 0.0)));
            if (plus) ring = (bright(p + unit * vec2(1.5, 0.5)) + bright(p + unit * vec2(-0.5, 1.5)) + bright(p + unit * vec2(-1.5, -0.5)) + bright(p + unit * vec2(0.5, -1.5))) * 0.25;
            if (spread.x > unit.x * 0.01) {
                dots.x = (bright(p + vec2(spread.x, spread.y * 0.4)) + bright(p + vec2(-spread.x * 0.4, spread.y)) + bright(p - vec2(spread.x, spread.y * 0.4)) + bright(p - vec2(-spread.x * 0.4, spread.y))) * 0.25;
                dots.yz = hue(p + chromaShift);
            } else {
                dots = vec3(detailed(p), hues(p + chromaShift, bright(p)));
            }
        }
        dots.x = dots.x * level.x + level.y;
        if (sharpen) dots.x = sharper(dots.x, cross * level.x + level.y, ring * level.x + level.y);
    }
    if (blur > 0.0) {
        vec2 o = detail.xy * 2.0 / WHOLE;
        dots = mix(dots, (texture(near, at + o).xyz + texture(near, at - o).xyz) * 0.5, min(blur * 2.5, 1.0));
        dots = mix(dots, texture(far, at).xyz, clamp(blur * 1.67 - 0.67, 0.0, 1.0));
    }
    float light = dots.x;
    vec3 rgb = clamp((toRgb * vec4((light - level.y) * level.z, dots.yz, 1.0)).rgb, 0.0, 1.0);
    float stretch = 1.0; // how far the picture's own steps are pulled apart

    if (local) {
        // Where the surroundings have a strong edge they are taken for what the dot itself is, so
        // nothing spills over it. What is left is texture and shading.
        float base = clamp(line.x * light + line.y, 0.0, 1.0), fine = light - base;
        fine *= fine * fine / (fine * fine + 0.00003); // no more than a block's edge
        float want = light + wide.y * 1.7 * base * (1.0 - base) * (0.5 - base) + fine * wide.x;
        float times = mix(1.0, clamp(want / max(light, 0.004), 0.0, 3.0), clamp(light * 33.0, 0.0, 1.0));
        rgb *= times;
        stretch = max(times, 1.0);
    }
    if (wide.z > 0.0) rgb += lamps * wide.z * max(1.0 - rgb, 0.0);
    if (colour.w > 0.5) {
        // The strongest of the three goes through the curve and takes the others along, so no colour
        // turns into another and none is cut off.
        float top = max(most(rgb), 0.0001), x = min(top, 1.0);
        x = tone.x > 1.0 ? x * tone.x / (1.0 + x * (tone.x - 1.0)) : x * tone.x;
        float left = 1.0 - x;
        x += tone.y * x * left * (x - 0.45);
        left = 1.0 - x;
        x += x * left * (tone.z * x + tone.w * left);
        if (colour.x != 1.0) x = pow(x, colour.x);
        x /= top;
        rgb *= x;
        stretch *= max(x, 1.0);
    }
    if (colour.y != 0.0) {
        // Pale colours gain more than strong ones, and none more than the screen can show.
        float grey = dot(rgb, vec3(0.2126, 0.7152, 0.0722)), high = most(rgb);
        float k = 1.0 + colour.y;
        if (colour.y > 0.0) k = min(k - colour.y * 0.7 * (high - least(rgb)) / max(high, 0.004), max(1.0, (1.0 - grey) / max(high - grey, 0.0001)));
        rgb = max(mix(vec3(grey), rgb, k), 0.0);
    }
    if (colour.z > 0.5) {
        // Squares are close enough to light itself, which is what colours are mixed in.
        rgb *= rgb;
        rgb = sqrt(clamp(vec3(dot(mixR.rgb, rgb), dot(mixG.rgb, rgb), dot(mixB.rgb, rgb)), 0.0, 1.0));
    }

    // Steps that were pulled apart are filled with noise as large as they are. Black gets none.
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy + shape.w, vec2(0.06711056, 0.00583715)))) - 0.5, left = 1.0;
    if (shade.x > 0.0) {
        vec2 q = at * 2.0 - 1.0;
        float away = clamp((dot(q, q) * 0.5 - shade.y) / (1.0 - shade.y), 0.0, 1.0);
        left -= shade.x * away * away * (3.0 - 2.0 * away);
    }
    float strong = most(rgb);
    if (shade.z > 0.0) left *= 1.0 + noise * shade.z * (1.0 - 0.6 * strong);
    noise *= (finish.x + finish.z * min(stretch - 1.0, 3.0)) * min(strong * 170.0, 1.0);
    if (shade.w > 0.0) {
        float inside = clamp((min(at.y, 1.0 - at.y) - shade.w) * shape.y + 0.5, 0.0, 1.0);
        left *= inside;
        noise *= inside;
    }
    float shown = opacity * cover;
    color = vec4(rgb * (left * shown) + noise * shown, shown);
    if (among.x > 0.5) color.rgb = fromPq(clamp(rgb * left + noise, 0.0, 1.0)) * shown;
}
