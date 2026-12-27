#version 440
// What the stream stands on while it is held back from the window: a quiet warm dark with two soft
// lights, one behind the menu's glass and one low at the far side, and on it a screen seen straight
// on. Its bezel is one even dark piece that catches light along its upper edge. All in stage points.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float corner;  // of the picture
    float bezel;   // how thick
    vec2 size;
    vec4 screen;   // the picture: left, top, width, height
};

float spot(vec2 off, vec2 wide) { off /= wide; return exp(-0.5 * dot(off, off)); }

float box(vec2 at, vec2 reach, float r)
{
    vec2 q = abs(at) - reach + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void main()
{
    float a = 0.85 * spot(qt_TexCoord0 - vec2(0.13, 0.3), vec2(0.19, 0.42));
    float b = 0.42 * spot(qt_TexCoord0 - vec2(0.9, 0.96), vec2(0.24, 0.26));
    vec3 c = vec3(0.216, 0.192, 0.196) * (1.0 - (1.0 - a) * (1.0 - b)) + 0.018;

    vec2 at = qt_TexCoord0 * size - screen.xy - screen.zw * 0.5;
    vec2 reach = screen.zw * 0.5 + bezel;
    float r = corner + bezel;
    // It stands a little off the ground.
    float under = max(0.0, box(at - vec2(0.0, 22.0), reach - 8.0, r)) / 44.0;
    c *= 1.0 - 0.5 * exp(-0.5 * under * under);

    float d = box(at, reach, r), px = max(fwidth(d), 1e-4);
    if (d < 1.5) {
        vec2 q = abs(at) - reach + r;
        vec2 way = q.x > 0.0 && q.y > 0.0 ? normalize(q) : q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
        way *= vec2(at.x < 0.0 ? -1.0 : 1.0, at.y < 0.0 ? -1.0 : 1.0);
        float facing = dot(way, normalize(vec2(-0.35, -0.94)));
        float light = 0.04 + 0.24 * max(facing, 0.0) + 0.05 * max(-facing, 0.0);
        vec3 body = vec3(0.060, 0.056, 0.057) + vec3(1.0, 0.965, 0.97) * light * exp(min(d, 0.0) / 3.0);
        // The glass of the screen starts a little before the picture does.
        body *= smoothstep(1.0, 4.0, box(at, screen.zw * 0.5, corner));
        c = mix(c, body, clamp(0.5 - d / px, 0.0, 1.0));
    }
    // A slope this gentle shows its steps in eight bits; noise finer than one step hides them.
    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    fragColor = vec4(c + (grain - 0.5) / 255.0, 1.0) * qt_Opacity;
}
