#version 440
// Letters as if cut from glass: lit along their upper edges and a little darker towards the foot. One
// wide light passes over them and leaves them brighter. Only the light moves: how much of a pixel a
// letter covers never changes, and the light is far wider than a stroke, or its edges would seem to shift.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;   // in points
    float light; // how far it has got, from 0 to 1
};
layout(binding = 1) uniform sampler2D source;

void main()
{
    vec2 uv = qt_TexCoord0, d = vec2(0.8, 1.3) / size;
    float a = texture(source, uv).a;
    float upper = max(a - texture(source, uv - d).a, 0.0), lower = max(a - texture(source, uv + d).a, 0.0);
    float body = mix(0.98, 0.82, smoothstep(0.28, 0.78, uv.y)) + 0.26 * upper - 0.10 * lower;
    float at = uv.x * size.x - (uv.y - 0.5) * size.y * 0.4, off = at - mix(-140.0, size.x + 130.0, light);
    float lit = 1.0 - smoothstep(-130.0, 90.0, off), glow = exp(-off * off / 5200.0);
    fragColor = vec4(vec3(min(body * mix(0.78, 1.0, lit) + 0.2 * glow, 1.0) * a), a) * qt_Opacity;
}
