#version 440
// A picture under a round window. What the window leaves out stays in sight, only darker.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float radius;   // of the frame's corners
    float hole;     // the window's radius
    float zoom;
    float dim;      // how much of the light is taken from what is left out
    float there;    // how much of the picture is there
    vec2 size;
    vec2 span;      // the picture at its smallest, in points
    vec2 middle;    // what of it lies in the middle of the window
    vec4 disc;      // under a picture one can see through
};
layout(binding = 1) uniform sampler2D picture;

void main()
{
    vec2 at = (qt_TexCoord0 - 0.5) * size;
    vec2 q = abs(at) - size * 0.5 + radius;
    float frame = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
    float px = max(fwidth(at.x), 1e-4);
    float inside = clamp(0.5 - frame / px, 0.0, 1.0);

    vec2 on = at / zoom + middle;
    vec2 past = abs(on) - span * 0.5;
    float picked = clamp(0.5 - max(past.x, past.y) * zoom / px, 0.0, 1.0) * there;
    vec4 p = texture(picture, on / span + 0.5, -0.5);
    vec3 c = mix(vec3(0.045), disc.rgb * (1.0 - p.a) + p.rgb, picked);
    float out_ = clamp(0.5 + (length(at) - hole) / px, 0.0, 1.0);
    fragColor = vec4(c * (1.0 - dim * out_), 1.0) * inside * qt_Opacity;
}
