#version 440
// A game's card: its art, darker under the words, and once it is up a rim of glass with light in it.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 empty;         // where there is no picture yet
    vec2 size;
    float radius;
    float aspect;       // of the art, 0 when there is none
    float amount;       // how much of it is there
    float shade;        // under words that lie on the art
    float glow;
    float deep;         // how far up the words reach
    float lean;         // which part of a picture wider than its frame is kept, 0.5 for the middle
    float soft;         // how far out of focus, up to 1
    vec3 eye;           // the pointer, from -1 to 1 across the card, and how much it counts
    float rim;          // how much of a glass rim it has
    float head;         // where the light in it is, in rounds clockwise from the middle of the top
    float run;          // how fast that goes, up to 1, and less than 0 the other way round
    vec3 fold;          // from the top of the window to the card, from there to its foot, and how much it blurs there
};
layout(binding = 1) uniform sampler2D art;

vec2 fill(vec2 uv)
{
    float frame = size.x / size.y;
    vec2 keep = aspect > frame ? vec2(frame / aspect, 1.0) : vec2(1.0, aspect / frame);
    return uv * keep + (1.0 - keep) * vec2(lean, 0.5);
}

// The art, out of focus while it comes into sight. The smaller copies of it are soft already; four
// looks at one, a little apart, hide its squares.
vec3 picture(vec2 at, float soft)
{
    vec3 c = vec3(0.0);
    if (soft < 0.0625) c = texture(art, fill(at)).rgb;
    if (soft <= 0.0) return c;
    // It is the last thing to go: clearly there still when the fade is nearly over.
    float level = 5.0 * (1.0 - (1.0 - soft) * (1.0 - soft) * (1.0 - soft));
    vec2 far = 0.7 * (exp2(level) - 1.0) / size;
    vec3 s = textureLod(art, fill(at + far * vec2(0.45, 1.0)), level).rgb
           + textureLod(art, fill(at - far * vec2(0.45, 1.0)), level).rgb
           + textureLod(art, fill(at + far * vec2(1.0, -0.45)), level).rgb
           + textureLod(art, fill(at - far * vec2(1.0, -0.45)), level).rgb;
    return mix(c, s * 0.25, min(1.0, soft * 16.0));
}

// How much light the edge has here, in three colours: glass splits it a little. There are two of it,
// always across from each other. On the way they are brighter and drag a soft tail, and at rest they
// are two quiet patches in opposite corners. Card and glass have the same.
vec3 glint(vec2 at, vec2 q, float r, float head, float run)
{
    vec2 straight = size * 0.5 - r;
    float quarter = straight.x + straight.y + r * 1.5708;
    float l = q.x > 0.0 && q.y > 0.0 ? straight.x + r * atan(q.x, q.y)
            : q.x > q.y ? quarter - min(abs(at.y), straight.y) : min(abs(at.x), straight.x);
    if (at.x >= 0.0) l = at.y < 0.0 ? l : 2.0 * quarter - l;
    else l = at.y < 0.0 ? 4.0 * quarter - l : 2.0 * quarter + l;
    float off = (fract(2.0 * (l / (4.0 * quarter) - head) + 0.5) - 0.5) * 0.5, fast = abs(run);
    // Red a little ahead and blue a little behind, as long as it goes.
    vec3 ahead = (run < 0.0 ? -off : off) + vec3(-0.008, 0.0, 0.008) * fast;
    vec3 wide = mix(vec3(0.055), mix(vec3(0.085), vec3(0.036), step(0.0, ahead)), fast);
    return mix(0.46, 0.85, fast) * exp(-0.5 * ahead * ahead / (wide * wide));
}

void main()
{
    vec2 px = qt_TexCoord0 * size;
    // Where the window ends a picture melts away bit by bit, whichever way and however fast it goes.
    float kept = clamp(min((fold.x + px.y) / 120.0, (fold.y - px.y) / 84.0), 0.0, 1.0);
    float haze = max(soft, 0.8 * fold.z * (1.0 - kept) * (1.0 - kept));
    vec2 mid = px - size * 0.5, q = abs(mid) - size * 0.5 + radius;
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
    // The rim is a round edge of glass, which pulls in what lies further inside.
    float bend = rim > 0.0 ? clamp(1.0 + d / 13.0, 0.0, 1.0) : 0.0;
    vec2 seen = px;
    if (bend > 0.0) {
        vec2 way = q.x > 0.0 && q.y > 0.0 ? normalize(q) : q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
        seen -= way * sign(mid) * (1.0 - sqrt(1.0 - bend * bend)) * 22.0 * rim;
    }
    vec4 c = empty;
    if (aspect > 0.0) {
        // A little larger under the pointer, by just as much as it is moved.
        vec2 at = seen / size;
        at = (at - 0.5) / (1.0 + 0.022 * eye.z) + 0.5 + eye.xy * eye.z * 0.0105;
        c = mix(c, vec4(picture(at, haze), 1.0), amount);
    }
    float up = 1.0 - qt_TexCoord0.y;
    c.rgb *= 1.0 - shade * 0.86 * (1.0 - smoothstep(0.0, deep, up));
    c.rgb += (c.a - c.rgb) * glow;
    // Light in the picture itself: what is bright takes more of it.
    vec2 off = px / size.y - (eye.xy * 0.5 + 0.5) * size / size.y;
    float lit = eye.z * exp(-dot(off, off) * 3.2);
    c.rgb += (c.a - c.rgb) * (0.025 + 0.24 * c.rgb) * lit;
    if (bend > 0.0) {
        // A crisp line that swells with the light, and a softer one in the depth of the glass. The
        // rest of the rim is a little darker than the picture, so it reads as an edge on bright art.
        vec3 l = glint(mid, q, radius, head, run);
        float line = (d + 1.0 + 1.4 * l.g) / (0.7 + 1.9 * l.g);
        vec3 shine = min(vec3(1.0), exp(-line * line) * (0.09 + 0.9 * l) + 0.42 * l * bend * bend);
        float most = max(c.r, max(c.g, c.b)); // dark art has no colour to give
        vec3 tint = mix(vec3(1.0), c.rgb / max(most, 0.08), 0.22 * min(1.0, 2.5 * most));
        c.rgb *= 1.0 - 0.22 * rim * bend * bend;
        c.rgb += max(c.a * tint - c.rgb, 0.0) * shine * rim;
    }
    fragColor = c * clamp(0.5 - d / max(fwidth(d), 1e-4), 0.0, 1.0) * (kept * kept * (3.0 - 2.0 * kept)) * qt_Opacity;
}
