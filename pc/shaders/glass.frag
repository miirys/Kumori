#version 440
// Glass over a picture: what lies under it, softened, bent where the edge curves away and calm
// enough for words. The middle is flat; within `bend` of the edge it is a round lens, which pulls
// in what lies further along and splits its colours a little. Light comes from the upper left, so
// the edge is bright only where it faces that way or lets it out again, never all the way round.
//
// Up to three pieces are one body of it: near each other they run together like drops. A `liquid`
// body bends inwards, as a thick clear slab does, so its edge shows what lies under it turned round.
//
// All of it can drain into a point, and the second and third pieces on their own through a slit: only its
// outline is drawn out, by asking of each place where it would have been, so it stays glass on the way.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 part;      // where this lies in the picture: left, top, width, height
    vec4 tint;      // laid over the picture, its alpha how thickly
    vec2 size;
    vec2 pixel;     // one of the picture's, as fine as it looks
    float radius;
    float bend;     // how far in the edge reaches, in points
    float lift;     // white over all of it
    float soft;     // how small a copy of the picture is read
    float art;      // how much of a second picture lies over the first
    float rim;      // how much light the edge catches
    float most;     // as bright as it may be under white words
    float edge;     // how much of the second gives way to the first where it bends
    float liquid;
    vec4 shapeA;    // the pieces, in points: left, top, width, height; none where the width is 0
    vec4 shapeB;
    vec4 shapeC;
    vec2 corners;   // the corners of the second and third
    vec2 melt;      // how far the second runs into the first, and the third into the second
    vec4 sheen;     // the light that runs round the first: how much, where, how fast, and how much of it is one alone
    vec4 sinkAt;    // where all of it drains to, and the way from there to its middle
    vec4 sink;      // how far that has got: how narrow it is, how much is gone, over what length, and the narrowest
    vec4 slitAt;    // the same for the second and third
    vec4 slit;
    vec3 sunk;      // how far the second and third have got to that point: as `sink`, and then how far apart they are from the first
    float aside;    // how far their middle lies to the side of the slit
    vec3 level;     // the copy of each picture that looks like that, and whether they are read softer still
};
layout(binding = 1) uniform sampler2D under;
layout(binding = 2) uniform sampler2D over;

float second;

vec3 one(vec2 uv, float lod)
{
    lod *= level.z;
    if (second >= 0.99 && edge > 0.0) return textureLod(over, uv, lod + level.y).rgb;
    vec3 c = textureLod(under, uv, lod + level.x).rgb;
    if (second > 0.0) { vec4 o = textureLod(over, uv, lod + level.y) * second; c = c * (1.0 - o.a) + o.rgb; }
    return c;
}

// Five reads of a small copy, a little apart, leave no blocks.
vec3 look(vec2 uv, float lod)
{
    vec2 d = 1.3 * exp2(lod) * pixel;
    return 0.28 * one(uv, lod) + 0.18 * (one(uv + d * vec2(0.9, 0.4), lod) + one(uv + d * vec2(-0.4, 0.9), lod)
        + one(uv + d * vec2(-0.9, -0.4), lod) + one(uv + d * vec2(0.4, -0.9), lod));
}

struct Piece { float d; vec2 way; float along; float bend; };

Piece piece(vec2 p, vec4 box, float r)
{
    vec2 at = p - box.xy - box.zw * 0.5;
    r = min(r, 0.5 * min(box.z, box.w));
    vec2 q = abs(at) - box.zw * 0.5 + r;
    Piece s;
    s.d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
    s.way = q.x > 0.0 && q.y > 0.0 ? normalize(max(q, 1e-4)) : q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
    s.way *= vec2(at.x < 0.0 ? -1.0 : 1.0, at.y < 0.0 ? -1.0 : 1.0);
    s.along = dot(at / max(box.zw, 1.0), vec2(-0.8, -0.6)); // from -0.7 at the lower right to 0.7
    s.bend = max(1.0, min(bend, 0.36 * min(box.z, box.w)));
    return s;
}

Piece joined(Piece a, Piece b, float k)
{
    k = max(k, 1e-3);
    float h = clamp(0.5 + 0.5 * (b.d - a.d) / k, 0.0, 1.0);
    Piece s;
    s.d = mix(b.d, a.d, h) - k * h * (1.0 - h);
    s.way = normalize(mix(b.way, a.way, h) + 1e-5);
    s.along = mix(b.along, a.along, h);
    s.bend = mix(b.bend, a.bend, h);
    return s;
}

// Where a place was before it was drawn towards `to.xy`, which lies `off` to the side of what drains.
vec2 undrawn(vec2 p, vec4 to, vec4 by, float off)
{
    vec2 v = p - to.xy, side = vec2(-to.w, to.z);
    float s = dot(v, to.zw), n = dot(v, side);
    float full = mix(1.0, smoothstep(0.0, by.z, s), by.x); // 1 where it has its own width
    float was = by.y + (s < 0.0 ? s * 0.5 : s);            // it runs faster where it is thin
    return to.xy + to.zw * was + side * (off + (n - off * full) / mix(by.w, 1.0, full));
}

// An outline that was drawn out measures wrongly. How fast it changes here says by how much.
Piece measured(Piece s, float fine)
{
    vec2 g = vec2(dFdx(s.d), dFdy(s.d));
    float l = max(length(g), 1e-4);
    s.d *= fine / l;
    s.way = g / l;
    return s;
}

Piece between(Piece a, Piece b, float t)
{
    Piece s;
    s.d = mix(a.d, b.d, t);
    s.way = normalize(mix(a.way, b.way, t) + 1e-5);
    s.along = mix(a.along, b.along, t);
    s.bend = mix(a.bend, b.bend, t);
    return s;
}

vec2 place(vec2 at) { return part.xy + (at / size + 0.5) * part.zw; }

// How much light the edge has here, in three colours: glass splits it a little. There are two of it,
// always across from each other. On the way they are brighter and drag a soft tail, and at rest they
// are two quiet patches in opposite corners. Card and glass have the same, but here the second can be out.
vec3 glint(vec2 at, vec2 q, float r, float head, float run, float lone)
{
    vec2 straight = size * 0.5 - r;
    float quarter = straight.x + straight.y + r * 1.5708;
    float l = q.x > 0.0 && q.y > 0.0 ? straight.x + r * atan(q.x, q.y)
            : q.x > q.y ? quarter - min(abs(at.y), straight.y) : min(abs(at.x), straight.x);
    if (at.x >= 0.0) l = at.y < 0.0 ? l : 2.0 * quarter - l;
    else l = at.y < 0.0 ? 4.0 * quarter - l : 2.0 * quarter + l;
    float from = l / (4.0 * quarter) - head, off = (fract(2.0 * from + 0.5) - 0.5) * 0.5, fast = abs(run);
    float there = 1.0 - lone * smoothstep(0.2, 0.3, abs(fract(from + 0.5) - 0.5));
    // Red a little ahead and blue a little behind, as long as it goes.
    vec3 ahead = (run < 0.0 ? -off : off) + vec3(-0.008, 0.0, 0.008) * fast;
    vec3 wide = mix(vec3(0.055), mix(vec3(0.085), vec3(0.036), step(0.0, ahead)), fast);
    return there * mix(0.46, 0.85, fast) * exp(-0.5 * ahead * ahead / (wide * wide));
}

void main()
{
    vec2 at = (qt_TexCoord0 - 0.5) * size;
    vec2 p = at + size * 0.5;
    float fine = max(length(dFdx(at)), 1e-4); // one of the screen's, in points
    bool sinks = sink.x > 0.0 || sunk.x > 0.0, slips = slit.x > 0.0;
    float loose = 20.0 * max(sink.x, sunk.x); // how far they run together when each goes its own way
    vec2 q = p;
    if (sinks) {
        q = undrawn(p, sinkAt, vec4(sunk.xy, sink.zw), 0.0);
        p = undrawn(p, sinkAt, sink, 0.0);
    }
    Piece s = piece(p, shapeA, radius);
    if (slips) {
        // The first stays as it is, and they pass it by, unless all of it is being drained as well.
        q = undrawn(q, slitAt, slit, aside);
        Piece b = piece(q, shapeB, corners.x);
        if (shapeC.z > 0.0) b = joined(b, piece(q, shapeC, corners.y), melt.y);
        s = sinks ? between(measured(joined(s, b, melt.x), fine), joined(measured(s, fine), measured(b, fine), loose), sunk.z) : joined(s, measured(b, fine), 0.0);
    } else {
        Piece a = s;
        if (shapeB.z > 0.0) s = joined(s, piece(q, shapeB, corners.x), melt.x);
        if (shapeC.z > 0.0) s = joined(s, piece(q, shapeC, corners.y), melt.y);
        if (sinks) s = measured(s, fine);
        if (sunk.z > 0.0 && shapeB.z > 0.0) {
            // Each drawn out by another amount, they can only be joined once both are measured.
            Piece b = piece(q, shapeB, corners.x);
            if (shapeC.z > 0.0) b = joined(b, piece(q, shapeC, corners.y), melt.y);
            s = between(s, joined(measured(a, fine), measured(b, fine), loose), sunk.z);
        }
    }
    float d = s.d;
    float px = sinks || slips ? 1.2 * fine : max(fwidth(d), 1e-4);
    float inside = clamp(0.5 - d / px, 0.0, 1.0);
    if (inside <= 0.0) { fragColor = vec4(0.0); return; }
    vec2 way = s.way;

    float t = clamp(1.0 + d / s.bend, 0.0, 1.0);
    // Liquid leaves the flat middle gently and is steep only at the very edge.
    float slope = liquid > 0.5 ? t * t * t : 1.0 - sqrt(max(0.0, 1.0 - t * t));
    second = art * (1.0 - edge * min(1.0, 1.6 * slope));
    vec3 c;
    if (slope > 0.002) {
        // Clearer where it bends, which is where the bending is seen.
        float lod = soft * (1.0 - 0.6 * slope);
        vec2 reach = way * slope * s.bend * (liquid > 0.5 ? -1.7 : 1.9);
        c = look(place(at + reach), lod);
        vec3 near = one(place(at + reach * 0.86), lod), far = one(place(at + reach * 1.14), lod);
        c += vec3(near.r - far.r, 0.0, far.b - near.b) * 0.5;
    } else if (second >= 0.99 && edge > 0.0) {
        c = textureLod(over, place(at), 0.0).rgb; // out of focus already, so one read will do
    } else {
        c = look(place(at), soft);
    }

    const vec3 grey = vec3(0.2126, 0.7152, 0.0722);
    float y = dot(c, grey);
    // On its own it brings out the colour; tinted it is there to be read from, and calmer.
    c = max(mix(vec3(y), c, mix(1.35, 0.8, min(1.0, 2.0 * tint.a))), 0.0) * (1.0 + 0.35 * slope * (1.0 - liquid));
    // The edge of a liquid piece has no words on it, so it may be clearer and brighter.
    float free = liquid * slope;
    c = mix(c, tint.rgb, tint.a * (1.0 - 0.5 * free)) + lift;
    // Held to what white words can be read on, by the light it gives off. A strong red or blue is
    // bright to the eye whatever its grey says.
    float cap = mix(min(most, 0.43), 0.5, free * free); // 4.5 to 1
    y = max(pow(dot(pow(max(c, 0.0), vec3(2.2)), grey), 1.0 / 2.2), 0.62 * max(c.r, max(c.g, c.b)));
    c *= min(1.0, cap / max(y, 1e-3));

    // Light on the edge: a fine bright line that is part of a softer one further in.
    float facing = dot(way, normalize(vec2(-0.55, -0.84)));
    float along = s.along;
    float light = pow(max(facing, 0.0), 2.0) * smoothstep(-0.25, 0.75, along)
                + 0.3 * pow(max(-facing, 0.0), 2.5) * smoothstep(0.05, 0.7, -along);
    float line = clamp(1.0 + (d + 0.5 * px) / max(1.3, 1.3 * px), 0.0, 1.0);
    float wash = t * t * t;
    c += rim * light * (0.42 * line + 0.2 * wash) * (0.45 + 1.6 * y);

    if (sheen.x > 0.0 && t > 0.0) {
        float r = min(radius, 0.5 * min(size.x, size.y));
        vec3 l = glint(at, abs(at) - size * 0.5 + r, r, sheen.y, sheen.z, sheen.w);
        float thin = (d + 1.0 + 1.2 * l.g) / (0.7 + 1.3 * l.g);
        c += max(1.0 - c, 0.0) * min(vec3(1.0), 0.95 * l * exp(-thin * thin) + 0.22 * l * wash) * sheen.x;
    }

    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    c = clamp(c + (grain - 0.5) / 255.0, 0.0, 1.0);
    fragColor = vec4(c, 1.0) * inside * qt_Opacity;
}
