#version 440
// The ring that turns while something is on its way: a round-ended arc on a faint track.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float size;
    float stroke;
    float turn;    // where the middle of the arc is, in rounds clockwise from the top
    float part;    // how much of the ring it covers
    vec4 color;
};

void main()
{
    vec2 p = (qt_TexCoord0 - 0.5) * size;
    float px = fwidth(p.x), r = (size - stroke) * 0.5 - px, ring = abs(length(p) - r) - stroke * 0.5;
    float a = 6.2831853 * turn, h = 3.1415927 * part;
    // Turned so that the arc lies evenly about the top.
    vec2 q = vec2(abs(p.x * cos(a) + p.y * sin(a)), p.x * sin(a) - p.y * cos(a)), end = vec2(sin(h), cos(h));
    float arc = end.y * q.x > end.x * q.y ? length(q - end * r) - stroke * 0.5 : ring;
    float amount = max(0.2 * clamp(0.5 - ring / px, 0.0, 1.0), clamp(0.5 - arc / px, 0.0, 1.0));
    fragColor = color * amount * qt_Opacity;
}
