#version 440

// The shadow of a rounded card, soft from well inside its edge to where it runs out.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 color;
    vec2 size;
    vec2 core; // half of what lies fully in the dark
    float curve;
    float fall;
};

void main()
{
    vec2 past = max(abs(qt_TexCoord0 * size - 0.5 * size) - core + curve, 0.0);
    float lit = smoothstep(0.0, fall, length(past) - curve);
    fragColor = color * (qt_Opacity * (1.0 - lit) * (1.0 - lit));
}
