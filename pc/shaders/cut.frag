#version 440
// Letters as if cut from glass: lit along their upper edges and a little darker towards the foot. One
// wide light passes over them and leaves them brighter. Only the light moves: how much of a pixel a
// letter covers never changes, and the light is far wider than a stroke, or its edges would seem to shift.
// After that it wanders over them, too slowly and too faintly to be noticed by anyone who isn't looking.
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    vec4 part;   // of the texture, where the letters are
    vec4 drift;  // how much it wanders, from 0 to 1, and where each of its two waves has got to
    vec2 size;   // in points
    float qt_Opacity;
    float light; // how far it has got, from 0 to 1
};
layout(binding = 1) uniform sampler2D source;

float letter(vec2 at) { return texture(source, part.xy + at * part.zw).a; }

void main()
{
    vec2 d = vec2(0.8, 1.3) / size;
    float a = letter(uv);
    float upper = max(a - letter(uv - d), 0.0), lower = max(a - letter(uv + d), 0.0);
    float body = mix(0.98, 0.82, smoothstep(0.28, 0.78, uv.y)) + 0.26 * upper - 0.10 * lower;
    float along = uv.x * size.x - (uv.y - 0.5) * size.y * 0.4, off = along - mix(-140.0, size.x + 130.0, light);
    float lit = 1.0 - smoothstep(-130.0, 90.0, off), glow = exp(-off * off / 5200.0);
    // Two waves, each longer than the name, that pass through each other.
    float wave = 0.6 * sin(along / 88.0 - drift.y) + 0.4 * sin(along / 61.0 + drift.z);
    float wander = drift.x * (0.105 * wave - 0.075);
    fragColor = vec4(vec3(min(body * (mix(0.78, 1.0, lit) + wander) + 0.2 * glow, 1.0) * a), a) * qt_Opacity;
}
