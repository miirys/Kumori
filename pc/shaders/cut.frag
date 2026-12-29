#version 440
// Letters as if cut from glass: lit along their upper edges and a little darker towards the foot. They
// can be read from the start, and a light goes through them once and leaves them brighter.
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
    // It leans, as a light does on something thick, and splits a little at its front.
    float at = uv.x * size.x - (uv.y - 0.5) * size.y * 0.5;
    vec3 off = at - mix(-60.0, size.x + 90.0, light) + vec3(-3.0, 0.0, 3.0);
    vec3 lit = 1.0 - smoothstep(-34.0, 16.0, off);
    vec3 there = mix(vec3(0.76), vec3(1.0), lit), front = exp(-off * off / 420.0) * step(light, 0.9999);
    fragColor = vec4(min(body * there + 0.5 * front, 1.0) * a, a * min(there.g + 0.5 * front.g, 1.0)) * qt_Opacity;
}
