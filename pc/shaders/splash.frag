#version 440
// The opening. The two lights of ambient.frag, where that has them when a page comes up, on a bank of
// slow cloud. The mark gathers out of the cloud, stays while it passes, and goes the way it came as
// the cloud parts over the page. One pass over the window, all of it told by two numbers that run on
// the render thread.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float clock;      // seconds since the first frame
    float leave;      // 0 to 1, over the page
    vec2 size;        // in stage points
    vec3 mark;        // the middle of the word, and how many points one of its units is, or 0 without it
    vec3 goal;        // where it goes on leaving; without a scale it goes up in the cloud
    vec4 canvas;
    float over;       // there is a page to close over
};
layout(binding = 1) uniform sampler2D cloud; // three kinds of noise, that tile
layout(binding = 2) uniform sampler2D field; // how far from the edge of the word: close to it, and further out

float spot(vec2 off, vec2 wide) { off /= wide; return exp(-0.5 * dot(off, off)); }
// The picture has one more pixel all round, so that it tiles without a seam.
vec4 sky(vec2 at) { return texture(cloud, (fract(at) * 256.0 + 1.0) / 258.0); }
float ease(float t) { t = clamp(t, 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }

void main()
{
    vec2 at = qt_TexCoord0 * size;
    vec2 p = (at - 0.5 * size) / 1080.0;
    float going = mix(leave, ease(leave), 0.6);

    // It sets off fast, runs out into a slow drift, and comes closer as it parts.
    float run = clock * 0.011 + 0.17 * (1.0 - exp(-3.4 * clock)) + 0.05 * going;
    vec2 q = p * vec2(0.24, 0.42) / (1.0 + 0.55 * going);
    vec2 slow = sky(q * 0.7 + vec2(0.31 - 0.35 * run, 0.12 + 0.0031 * clock)).rg - 0.5;
    vec2 body = q + slow * vec2(0.07, 0.10) + vec2(-run, 0.02);
    float thick = sky(body).b;
    float lit = thick - sky(body + vec2(0.006, -0.035)).b;
    float wisp = sky(q * 2.3 - slow * 0.21 + vec2(-1.7 * run, 0.4 - 0.004 * clock)).g;
    float dens = 0.62 * thick + 0.38 * wisp;

    vec2 uv = qt_TexCoord0;
    float a = 0.93 * spot(uv - vec2(0.47, 0.30), vec2(0.155, 0.34));
    float b = 0.5 * spot(uv - vec2(0.79, 0.54), vec2(0.15, 0.22));
    float shine = 1.0 - (1.0 - a) * (1.0 - b);
    vec3 light = vec3(0.216, 0.192, 0.196) * shine + 0.004;
    float rise = 1.0 - exp(-clock * clock * 22.0);
    // Lit from above, so that a bank has a bright shoulder and is dark under it.
    float bank = smoothstep(0.22, 0.72, dens);
    vec3 c = light * 0.34 + (light + 0.012) * bank * (0.95 + 2.6 * lit);
    c = mix(canvas.rgb, c, rise);

    // Where the cloud is thin it opens first.
    float cover = 1.0 - ease((going * 1.5 - dens) / 0.7);
    cover *= mix(1.0, ease((clock / 0.55 * 1.7 - 1.0 + dens) / 0.7), over);

    vec3 place = goal.z > 0.0 ? mix(mark, goal, ease(leave * 1.6)) : vec3(mark.xy, mark.z * (1.0 + 0.10 * going));
    vec2 m = (at - place.xy) / place.z;
    float fine = 0.55 * fwidth(m.x);
    float word = 0.0;
    vec3 ink = vec3(0.0);
    if (mark.z > 0.0 && abs(m.x) < 467.0 && abs(m.y) < 112.0) {
        // It gathers where the cloud is thick first, and goes from there first.
        float x = m.x / 934.0 + 0.5, turn = 0.10 * x + 0.24 * (1.0 - smoothstep(0.2, 0.75, wisp));
        float there = clamp((clock - 0.05 - turn) / 0.46, 0.0, 1.0);
        if (goal.z <= 0.0) there *= 1.0 - clamp((leave * 1.9 - 2.0 * turn) / 0.8, 0.0, 1.0);
        float loose = pow(1.0 - there, 1.7);
        vec2 f = texture(field, (m + slow * vec2(130.0, 80.0) * loose) / vec2(934.0, 224.0) + 0.5).rg;
        float d = f.r > 0.02 && f.r < 0.98 ? (0.5 - f.r) * 12.0 : (0.5 - f.g) * 80.0;
        float near = smoothstep(39.0, 24.0, d); // the picture knows no more than 40 around it
        d += loose * (46.0 * (0.5 - wisp));
        float soft = fine + 33.0 * loose;
        word = smoothstep(soft, -soft, d) * near * ease(there * 1.35);
        ink = mix(vec3(1.0, 0.953, 0.969), vec3(0.949, 0.482, 0.651), step(0.746, x));
        ink = mix(ink, light + vec3(0.30, 0.26, 0.275), min(1.0, 1.3 * loose));
        // Cloud goes by in front of it.
        ink = mix(ink, light * 1.6 + 0.10, 0.42 * smoothstep(0.42, 0.95, thick) * there);
    }

    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    c += (grain - 0.5) / 255.0;
    fragColor = vec4(mix(c * cover, ink, word), mix(cover, 1.0, word)) * qt_Opacity;
}
