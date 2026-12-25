#version 440
// The background: up to three frosted pictures over one another, drifting, under a veil dark
// enough for words, with the edges of the screen held back. One pass over the window.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;        // in stage points
    vec4 canvas;
    vec4 weights;     // of each picture, over the ones before it
    vec3 drift;       // offset and scale
};
layout(binding = 1) uniform sampler2D first;
layout(binding = 2) uniform sampler2D second;
layout(binding = 3) uniform sampler2D third;

void main()
{
    vec2 at = (qt_TexCoord0 - 0.5) * size;
    // Covers the window with a tenth to spare, so the drift never shows an edge.
    float cover = max(size.x / 480.0, size.y / 270.0) * 1.1;
    vec2 uv = (at - drift.xy) / (vec2(480.0, 270.0) * cover * drift.z) + 0.5;
    vec3 c = canvas.rgb;
    c = mix(c, texture(first, uv).rgb, weights.x);
    c = mix(c, texture(second, uv).rgb, weights.y);
    c = mix(c, texture(third, uv).rgb, weights.z);
    float y = qt_TexCoord0.y;
    float veil = y < 0.45 ? mix(0.5, 0.6, y / 0.45) : mix(0.6, 0.84, (y - 0.45) / 0.55);
    c *= 1.0 - veil;
    float reach = length(at) * 1920.0 / max(size.x, 1.0);
    c *= 1.0 - 0.5 * clamp((reach - 360.0) / 840.0, 0.0, 1.0);
    // A slope this gentle shows its steps in eight bits; noise finer than one step hides them.
    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    fragColor = vec4(c + (grain - 0.5) / 255.0, 1.0) * qt_Opacity;
}
