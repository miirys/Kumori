#version 440
// The background. Either two soft lights of a warm grey that wander over black, or up to three frosted
// pictures over one another, drifting, under a veil dark enough for words, with the edges of the
// screen held back. One pass over the window.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;        // in stage points
    vec4 canvas;
    vec4 weights;     // of each picture, over the ones before it
    vec3 drift;       // offset and scale
    float art;        // how much of it is the pictures, the rest being the lights
    vec4 spots;       // where the two lights are, over the window
    vec2 swell;       // and how large
};
layout(binding = 1) uniform sampler2D first;
layout(binding = 2) uniform sampler2D second;
layout(binding = 3) uniform sampler2D third;

float spot(vec2 off, vec2 wide) { off /= wide; return exp(-0.5 * dot(off, off)); }

vec3 lights(vec2 uv)
{
    float a = 0.93 * spot(uv - spots.xy, vec2(0.155, 0.34) * swell.x);
    float b = 0.5 * spot(uv - spots.zw, vec2(0.15, 0.22) * swell.y);
    // Over one another they are no brighter than one.
    return vec3(0.216, 0.192, 0.196) * (1.0 - (1.0 - a) * (1.0 - b)) + 0.004;
}

void main()
{
    vec2 at = (qt_TexCoord0 - 0.5) * size;
    vec3 c = vec3(0.0);
    // Each only where some of it is to be seen: this is drawn over the whole window in every frame.
    if (art > 0.0) {
        // Covers the window with a tenth to spare, so the drift never shows an edge.
        float cover = max(size.x / 480.0, size.y / 270.0) * 1.1;
        vec2 uv = (at - drift.xy) / (vec2(480.0, 270.0) * cover * drift.z) + 0.5;
        c = canvas.rgb;
        if (weights.x > 0.0 && weights.y < 1.0 && weights.z < 1.0) c = mix(c, textureLod(first, uv, 0.0).rgb, weights.x);
        if (weights.y > 0.0 && weights.z < 1.0) c = mix(c, textureLod(second, uv, 0.0).rgb, weights.y);
        if (weights.z > 0.0) c = mix(c, textureLod(third, uv, 0.0).rgb, weights.z);
        float y = qt_TexCoord0.y;
        float veil = y < 0.45 ? mix(0.5, 0.6, y / 0.45) : mix(0.6, 0.84, (y - 0.45) / 0.55);
        c *= 1.0 - veil;
        float reach = length(at) * 1920.0 / max(size.x, 1.0);
        c *= 1.0 - 0.5 * clamp((reach - 360.0) / 840.0, 0.0, 1.0);
    }
    if (art < 1.0) c = mix(lights(qt_TexCoord0), c, art);
    // A slope this gentle shows its steps in eight bits; noise finer than one step hides them.
    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    fragColor = vec4(c + (grain - 0.5) / 255.0, 1.0) * qt_Opacity;
}
