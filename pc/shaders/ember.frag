#version 440
// What lies over a button's words while it would take something away: a light that keeps passing along
// the letters, and a soft shade just round them, so that red can be read on bright glass. The words
// themselves are drawn as ever, so nothing about them can shift.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float much;  // of all of it, from 0 to 1
    float light; // of the light alone
    float turn;  // how far the light has got, from 0 to 1 and round again
    vec2 size;   // in points
};
layout(binding = 1) uniform sampler2D source;

void main()
{
    float a = texture(source, qt_TexCoord0).a, round = 0.0;
    for (int i = 0; i < 12; ++i) {
        float w = 0.5236 * float(i);
        vec2 d = vec2(cos(w), sin(w)) / size;
        round += texture(source, qt_TexCoord0 + 4.0 * d).a + 0.6 * texture(source, qt_TexCoord0 + 9.0 * d).a;
    }
    float shade = 0.42 * min(1.0, round / 9.0) * (1.0 - a) * much;
    // One light at a time, its next one far enough behind.
    float along = (qt_TexCoord0.x * size.x - (qt_TexCoord0.y - 0.5) * size.y * 0.4) / (1.25 * size.x);
    float wave = 0.5 + 0.5 * cos(6.2832 * (along - turn));
    float glow = 0.78 * wave * wave * wave * a * much * light;
    fragColor = vec4(vec3(1.0, 0.86, 0.82) * glow, glow + shade) * qt_Opacity;
}
