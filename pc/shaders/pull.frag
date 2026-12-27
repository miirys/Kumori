#version 440
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float density; // pixels to a point
    vec2 size;     // in points, like everything below
    vec4 slot;     // the whole bar
    vec2 edge;     // how far the game has been drawn in, at the bar and away from it
    float end;     // where the bar ends
    float swell;   // how much thicker it is there
    float shown;   // how much of the bar is to be seen
};
layout(binding = 1) uniform sampler2D page;

float inside(float d) { return clamp(0.5 - d * density, 0.0, 1.0); }

// A bar whose leading end swells as it runs on into the game.
float bar(vec2 p, float end, float swell)
{
    float r = slot.w * 0.5, x = clamp(p.x, slot.x + r, max(slot.x + r, end - r)), k = (end - r - x) / 46.0;
    return length(p - vec2(x, slot.y + r)) - r - swell * exp(-k * k);
}

// The page with its bar on it. Once full, the bar runs on across the screen and draws the game in
// behind it: there the page is gone, and what lies under it shows.
void main()
{
    vec2 p = qt_TexCoord0 * size;
    vec3 c = texture(page, qt_TexCoord0).rgb;
    c = mix(c, vec3(1.0), 0.22 * shown * inside(bar(p, slot.x + slot.z, 0.0)));
    float full = bar(p, max(end, edge.x), swell);
    c = mix(c, vec3(1.0), shown * inside(full));
    float away = (p.y - slot.y - slot.w * 0.5) / 300.0, close = exp(-away * away);
    float x = mix(edge.y, edge.x - 26.0, close);
    float slope = (edge.x - 26.0 - edge.y) * close * 2.0 * away / 300.0;
    float left = 1.0 - inside((p.x - x) / sqrt(1.0 + slope * slope));
    fragColor = vec4(c, 1.0) * left * qt_Opacity;
}
