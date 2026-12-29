#version 440
// A game's logo on its way to its written name, or back, as one soft shape. Both stand on the same foot and
// start at the same left edge, each in its own proportions. They go out of focus together, and one gives way
// to the other only while neither can be read. Where the name reaches further, it comes from the left. What
// one loses of its light the other gains, so that there is never a flash or a gap.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;      // of what this draws, in dots
    vec4 ink;       // which part of the name's picture its letters take
    vec2 drawnSize; // of the logo, in dots
    vec2 nameSize;  // of the name
    float spare;    // room around the two for what is out of focus
    float turn;     // 0 the logo, 1 the name
    float soft;     // how far out of focus, in dots
    float tint;     // how much of the logo's own colour has gone over into the name's
};
layout(binding = 1) uniform sampler2D logo;
layout(binding = 2) uniform sampler2D name;

// How much of the name is there at one place along it, by a slope that comes over it from the left.
float there(float x, float slope) { return clamp((turn * (1.0 + slope) - x) / slope, 0.0, 1.0); }
float under(float z, float slope) { return z <= 0.0 ? 0.0 : z < slope ? z * z / (2.0 * slope) : z - 0.5 * slope; }

// Out of focus as light is, not as the numbers for it are: those would leave the letters grey.
const float Gamma = 1.7;
vec4 lit(vec4 c) { return c * pow(max(c.a, 1e-5), Gamma - 1.0); }

vec4 at(vec2 dot, float near, float slope, float rest)
{
    // From the foot up, since that is what they share.
    vec2 p = vec2(dot.x, dot.y + drawnSize.y) / drawnSize;
    // The logo's picture ends where the logo does.
    vec2 q = clamp((0.5 - abs(p - 0.5)) * drawnSize + 0.5, 0.0, 1.0);
    vec4 a = turn < 1.0 ? texture(logo, clamp(p, 0.0, 1.0), near) * q.x * q.y : vec4(0.0);
    a.rgb = mix(a.rgb, vec3(a.a), tint);
    vec2 m = vec2(dot.x, dot.y + nameSize.y) / nameSize, n = ink.xy + m * ink.zw;
    vec2 e = step(abs(n - 0.5), vec2(0.5));
    vec4 b = turn > 0.0 ? texture(name, clamp(n, 0.0, 1.0), near) * e.x * e.y : vec4(0.0);
    return lit(a) * rest + lit(b) * there(m.x, slope);
}

void main()
{
    vec2 dot = qt_TexCoord0 * size - vec2(spare, size.y - spare);
    // Steeper the further the name reaches past the logo. The logo has what the name as a whole has not.
    float slope = mix(5.0, 0.9, clamp(1.4 * (1.0 - drawnSize.x / nameSize.x), 0.0, 1.0)), z = turn * (1.0 + slope);
    float rest = 1.0 - (under(z, slope) - under(z - 1.0, slope));
    vec4 c = at(dot, 0.0, slope, rest);
    if (soft > 0.05) {
        const int Taps = 28;
        float sum = 1.0, near = log2(max(1.0, soft * 0.3));
        c = at(dot, near, slope, rest);
        for (int i = 1; i <= Taps; ++i) {
            float r = sqrt((float(i) - 0.5) / float(Taps)), w = exp(-2.2 * r * r), a = 2.39996 * float(i);
            c += at(dot + vec2(cos(a), sin(a)) * r * soft, near, slope, rest) * w;
            sum += w;
        }
        c /= sum;
    }
    fragColor = c * pow(max(c.a, 1e-6), 1.0 / Gamma - 1.0) * qt_Opacity;
}
