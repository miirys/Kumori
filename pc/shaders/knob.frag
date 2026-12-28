#version 440
// The knob of a switch: a plain round one, a little domed, lit from above like the glass is. Its
// shadow lies in the track and nowhere else.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float along;   // the knob's middle, in points from the left
    float radius;
    float turned;  // from white to black
    vec2 size;     // of the track
};

float px;
float cover(float d) { return clamp(0.5 - d / px, 0.0, 1.0); }

void main()
{
    vec2 p = qt_TexCoord0 * size;
    px = max(fwidth(p.x), 1e-4);
    float r = 0.5 * size.y;
    vec2 q = p - vec2(along, r);
    float d = length(q) - radius, in_ = cover(d);

    float room = cover(length(vec2(p.x - clamp(p.x, r, size.x - r), p.y - r)) - r);
    float near = length(q - vec2(0.0, 1.0)) - radius, wide = length(q - vec2(0.0, 2.6)) - radius;
    float shade = 0.20 * exp(-pow(max(near, 0.0) / 1.5, 2.0)) + 0.15 * exp(-pow(max(wide, 0.0) / 3.6, 2.0));
    vec4 c = vec4(0.0, 0.0, 0.0, shade * mix(1.0, 0.62, turned) * room * (1.0 - in_));

    vec2 n = q / radius;
    float l = length(n), up = -n.y;
    // Domed: hardly at all in the middle, more towards the edge.
    float dome = up * (0.35 + 0.65 * l * l);
    float white = 0.935 + 0.05 * dome, black = 0.125 + 0.055 * dome;
    float body = mix(white, black, turned);
    // A fine light where the edge faces up, fading out down the sides.
    float e = d + 0.5 * px + 0.55, line = exp(-e * e / (0.30 + 0.35 * px * px));
    float top = smoothstep(-0.05, 0.95, up / max(l, 1e-3)), low = smoothstep(0.2, 1.0, -up / max(l, 1e-3));
    body += line * top * mix(0.05, 0.24, turned);
    body += line * low * mix(-0.07, 0.05, turned);
    // Noise finer than one step hides the steps of a slope this gentle.
    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    body = clamp(body + (grain - 0.5) / 255.0, 0.0, 1.0);
    c = vec4(vec3(body) * in_, in_ + c.a * (1.0 - in_));
    fragColor = c * qt_Opacity;
}
