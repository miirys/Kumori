#version 440
// A stick of a controller in its round gate, seen from above: a cap that slides over the hollow, with
// its shadow under it and nothing behind it.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;
    vec2 at;      // the middle of the cap, in points from the middle of the gate
    vec2 lean;    // how far it is over each way, up to 1
    vec2 strain;  // how far it is drawn out: along x rather than y, and along the diagonal
    vec2 way;     // where it touches the edge, as a direction
    float drag;   // how far the light there trails behind, in radians
    float edge;   // whether it does
    float press;  // clicked in
    float lit;    // from dark to white
    float wave;   // of a click, from 0 to 1 on its way out to the edge
    float gate;   // radii
    float cap;
};

float px;
float cover(float d) { return clamp(0.5 - d / px, 0.0, 1.0); }
float bell(float x) { return exp(-x * x); }
void lay(inout vec4 c, float v, float a) { c = vec4(vec3(v) * a, a) + c * (1.0 - a); }

void main()
{
    vec2 p = (qt_TexCoord0 - 0.5) * size;
    px = max(fwidth(p.x), 1e-4);
    float r = length(p), in_ = cover(r - gate);
    vec2 out_ = p / max(r, 1e-3);
    vec4 c = vec4(0.0);

    // The gate is hollow, so its lower side catches the light.
    float deep = smoothstep(0.45, 1.0, r / gate);
    lay(c, 0.075 + 0.05 * deep * out_.y, 0.7 * in_);
    c.rgb += 0.10 * bell((r - gate + 1.0) / 1.3) * smoothstep(0.1, 1.0, out_.y) * in_;

    // Light in the edge where the stick rests against it. Going round, it draws a tail.
    // Never from nought to nought, which Direct3D has no angle for.
    float off = atan(way.x * p.y - way.y * p.x, dot(way, p) + (r < 1e-3 ? 1.0 : 0.0));
    float wide = off * drag > 0.0 ? 0.34 + abs(drag) : 0.34;
    float there = edge * bell(off / wide);
    c.rgb += there * in_ * (0.85 * bell((r - gate + 2.4) / 2.0) + 0.10 * exp((r - gate) / 16.0));

    float R = cap * (1.0 - 0.07 * press);
    if (wave > 0.0) {
        float far = length(p - at) - mix(R, 2.0 * gate - R, wave);
        c.rgb += 0.26 * (1.0 - wave) * (1.0 - wave) * bell(far / 9.0) * in_;
    }

    // Drawn out one way it is as much narrower the other way.
    vec2 q = p - at;
    q -= vec2(strain.x * q.x + strain.y * q.y, strain.y * q.x - strain.x * q.y);

    // Its shadow falls away from the light, less far once it is clicked in.
    float high = 1.0 - 0.6 * press;
    float shade = 1.0 - smoothstep(-14.0, 26.0, length(q - vec2(0.0, 11.0) * high) - R);
    float close = 1.0 - smoothstep(-3.0, 7.0, length(q - vec2(0.0, 2.0)) - R);
    lay(c, 0.0, (0.50 * shade + 0.30 * close) * in_);

    float t = length(q) / R, soft = max(px / R, 1e-4), on = clamp(0.5 - (t - 1.0) / soft, 0.0, 1.0);
    vec2 n = q / R;
    float up = -n.y, e = (t - 1.0) * R + 0.5 * px + 0.7, line = exp(-e * e / (0.5 + 0.35 * px * px));
    float grain = (fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5) / 255.0;
    // The light lies on the side that is up, and that side changes a little as it is pushed over.
    float dome = up * (0.35 + 0.65 * t * t) - 0.55 * dot(n, lean) * t;
    // Made of what the knob of a switch is made of, with a shallow place for the thumb. The place moves a
    // little further than the knob, which is all that shows it is higher than the gate.
    float v = mix(0.265, 0.925, lit) + mix(0.10, 0.05, lit) * dome;
    vec2 m = (q - lean * 4.0) / (0.72 * R);
    float w = length(m), dish = 1.0 - smoothstep(0.88, 1.0, w);
    v -= dish * (0.018 + mix(0.085, 0.035, lit) * -m.y * w);
    v += bell((w - 0.97) / 0.05) * mix(0.075, 0.02, lit) * m.y;
    v += line * smoothstep(-0.05, 0.95, up / max(t, 1e-3)) * 0.17 - line * smoothstep(0.2, 1.0, -up / max(t, 1e-3)) * 0.05 * lit;
    lay(c, clamp(v + grain, 0.0, 1.0), on);
    fragColor = c * qt_Opacity;
}
