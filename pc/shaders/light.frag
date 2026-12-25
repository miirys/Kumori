#version 440
// Behind Settings: threads and veils of white silk flowing slowly on black, lit by four soft
// lights that wander the screen on paths taken from noise, so nothing loops. The paths are worked
// out once a frame outside, not for every pixel. Drawn small and scaled up.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float time;
    float aspect;
    vec4 lightsA;
    vec4 lightsB;
};

float hash(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise(vec2 p)
{
    vec2 i = floor(p), f = p - i, u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), u.x),
               mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), u.x), u.y);
}

float fbm(vec2 p)
{
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 4; ++i) {
        s += a * noise(p);
        p = vec2(1.6 * p.x - 1.2 * p.y + 3.1, 1.2 * p.x + 1.6 * p.y + 1.7);
        a *= 0.5;
    }
    return s;
}

float lit(vec2 uv, vec2 centre, float reach, float gain)
{
    vec2 d = vec2((uv.x - centre.x) * aspect, uv.y - centre.y);
    return exp(-dot(d, d) / (reach * reach)) * gain;
}

void main()
{
    vec2 uv = qt_TexCoord0;
    vec2 p = vec2(uv.x * aspect, uv.y) * 0.9;
    // Noise bent through itself: bright threads where it crosses its middle, veils where it is high.
    vec2 q = vec2(fbm(p + vec2(0.020 * time, -0.013 * time)), fbm(p + vec2(5.2 - 0.017 * time, 1.3 + 0.011 * time)));
    float f = fbm(p + 1.8 * q + vec2(0.03 * time, 0.0));
    float silk = pow(1.0 - abs(2.0 * f - 1.0), 6.0);
    float veil = smoothstep(0.35, 0.8, f);
    float light = lit(uv, lightsA.xy, 0.55, 1.0) + lit(uv, lightsA.zw, 0.42, 0.85) + lit(uv, lightsB.xy, 0.33, 0.7) + lit(uv, lightsB.zw, 0.62, 0.6);
    float v = clamp((0.55 * silk + 0.35 * veil) * (0.12 + light) + 0.05 * light * light, 0.0, 1.0);
    v += hash(floor(gl_FragCoord.xy) + 0.5) * 0.012;
    fragColor = vec4(vec3(v), 1.0) * qt_Opacity;
}
