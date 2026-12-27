#version 440
// A picture that fills its frame, cropped and never stretched, with rounded corners drawn in here
// so they are smooth at any size. A second picture can cover the first (a poster opening into its
// wide art), and there can be darkness under words and a dissolve along the bottom.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 empty;       // where there is no picture
    vec2 size;
    float radius;
    float underAspect; // 0 when there is none
    float overAspect;
    float underAmount;
    float overAmount;
    float shade;      // a card's: up from the bottom and in from the left
    float scrim;      // a banner's: in from the left
    float dissolve;   // 1 fades the lower half away
    float dim;
    float glow;       // light on it, for the one that is pointed at
    vec2 focal;       // which part to keep, 0.5 0.5 for the middle
    float calm;       // 1 for a picture behind everything, which must not be bright
    float part;       // how much of it this draws, from the top
};
layout(binding = 1) uniform sampler2D under;
layout(binding = 2) uniform sampler2D over;

vec2 fill(vec2 uv, float aspect)
{
    float frame = size.x / max(size.y, 1.0);
    vec2 keep = aspect > frame ? vec2(frame / aspect, 1.0) : vec2(1.0, aspect / frame);
    return uv * keep + (1.0 - keep) * focal;
}

float ramp(float a, float b, float x) { return clamp((x - a) / (b - a), 0.0, 1.0); }

// Holds a bright picture down to the dark the app is in, and leaves a dark one alone. How bright it
// is comes from its own small copies: around here, so that detail keeps its contrast, and overall.
vec3 calmed(vec3 c, vec3 around, vec3 all)
{
    const vec3 grey = vec3(0.2126, 0.7152, 0.0722);
    // A flat field of one strong colour is as loud as a white one, whatever its grey says.
    float a = max(dot(around, grey), 0.55 * max(around.r, max(around.g, around.b)));
    float b = max(dot(all, grey), 0.55 * max(all.r, max(all.g, all.b)));
    float y = mix(a, b, 0.45);
    float over = max(0.0, y - 0.24);
    c *= 0.24 / (0.24 + 0.7 * over) * (1.0 - 0.2 * over);
    float g = dot(c, grey);
    return mix(vec3(g), c, 1.0 - 0.22 * clamp(over * 2.5, 0.0, 1.0));
}

vec4 look(sampler2D t, vec2 at)
{
    vec4 c = texture(t, at);
    if (calm > 0.0) c.rgb = mix(c.rgb, calmed(c.rgb, textureLod(t, at, 6.0).rgb, textureLod(t, vec2(0.5), 12.0).rgb), calm);
    return c;
}

void main()
{
    vec2 uv = vec2(qt_TexCoord0.x, qt_TexCoord0.y * part);
    vec4 c = empty;
    if (underAspect > 0.0) {
        vec4 t = look(under, fill(uv, underAspect)) * underAmount;
        c = t + c * (1.0 - t.a);
    }
    if (overAspect > 0.0) {
        vec4 t = look(over, fill(uv, overAspect)) * overAmount;
        c = t + c * (1.0 - t.a);
    }
    float up = 1.0 - uv.y;
    float low = up < 0.42 ? mix(0.88, 0.5, up / 0.42) : mix(0.5, 0.0, ramp(0.42, 0.78, up));
    float side = 0.45 * (1.0 - ramp(0.0, 0.6, uv.x));
    c.rgb *= (1.0 - low * shade) * (1.0 - side * shade);
    float near = uv.x < 0.35 ? mix(0.78, 0.624, uv.x / 0.35) : mix(0.624, 0.10, ramp(0.35, 1.0, uv.x));
    c.rgb *= 1.0 - near * scrim;
    c.rgb *= 1.0 - dim;
    c.rgb += (c.a - c.rgb) * glow;
    float whole = 1.0 - dissolve * ramp(0.5, 1.0, uv.y);
    if (radius > 0.0) {
        vec2 p = abs(uv - 0.5) * size - size * 0.5 + radius;
        float d = length(max(p, 0.0)) + min(max(p.x, p.y), 0.0) - radius;
        whole *= clamp(0.5 - d / max(fwidth(d), 1e-4), 0.0, 1.0);
    }
    fragColor = c * whole * qt_Opacity;
}
