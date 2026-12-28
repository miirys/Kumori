#version 440
#extension GL_GOOGLE_include_directive : require
// The way back from a game: its last picture gives way to the page as the page did to the game.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float density;
    vec2 size;
    float go; // less than 0 while it only fades
};
#include "parting.glsl"

void main()
{
    fragColor = go < 0.0 ? texture(page, qt_TexCoord0) * qt_Opacity : parting(qt_TexCoord0, size, density, go, smoothstep(0.1, 0.8, length(qt_TexCoord0 - vec2(0.5, 0.46))));
}
