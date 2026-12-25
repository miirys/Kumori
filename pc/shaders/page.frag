#version 440
// The picture behind a game's page, on its way from the tile it grew out of to the whole window.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;
    float radius;
    float tileAspect;  // 0 until there is one
    float heroAspect;
    float heroAmount;
    float grow;        // how much of the page's own shade is up
    float dim;         // behind the lower sections
    float zoom;        // pushing in, from the banner
    float rise;        // up, as a share of the height
    float lean;        // in, as the page scrolls
    float scrim;       // the banner's own shade, in from the left
    float keep;        // how much of the lower half still covers what is under it
};
layout(binding = 1) uniform sampler2D tile;
layout(binding = 2) uniform sampler2D hero;

vec2 fill(vec2 uv, float aspect)
{
    float frame = size.x / max(size.y, 1.0);
    vec2 part = aspect > frame ? vec2(frame / aspect, 1.0) : vec2(1.0, aspect / frame);
    return clamp((uv - 0.5) * part + 0.5, 0.0, 1.0);
}

float ramp(float a, float b, float x) { return clamp((x - a) / (b - a), 0.0, 1.0); }

void main()
{
    vec2 uv = qt_TexCoord0;
    vec2 at = (uv - 0.5) / (1.0 + lean) + 0.5;
    at.y += rise;
    vec2 anchor = vec2(0.5, 0.3);
    at = (at - anchor) / (1.0 + zoom) + anchor;

    vec4 c = vec4(0.0);
    if (tileAspect > 0.0) c = texture(tile, fill(at, tileAspect));
    if (heroAspect > 0.0) c = mix(c, vec4(texture(hero, fill(at, heroAspect)).rgb, 1.0), heroAmount);

    float up = 1.0 - uv.y;
    float low = up < 0.2 ? mix(1.0, 0.88, up / 0.2)
              : up < 0.44 ? mix(0.88, 0.5, ramp(0.2, 0.44, up))
              : up < 0.66 ? mix(0.5, 0.12, ramp(0.44, 0.66, up))
              : mix(0.12, 0.0, ramp(0.66, 0.8, up));
    float side = uv.x < 0.34 ? mix(0.72, 0.34, uv.x / 0.34) : mix(0.34, 0.0, ramp(0.34, 0.62, uv.x));
    float top = 0.32 * (1.0 - ramp(0.0, 0.16, uv.y));
    c.rgb *= mix(1.0, (1.0 - low) * (1.0 - side) * (1.0 - top), grow);
    float near = uv.x < 0.35 ? mix(0.78, 0.624, uv.x / 0.35) : mix(0.624, 0.10, ramp(0.35, 1.0, uv.x));
    c.rgb *= 1.0 - near * scrim;
    c.rgb *= 1.0 - dim;

    float whole = 1.0 - (1.0 - keep) * ramp(0.5, 1.0, uv.y);
    if (radius > 0.0) {
        vec2 p = abs(uv - 0.5) * size - size * 0.5 + radius;
        float d = length(max(p, 0.0)) + min(max(p.x, p.y), 0.0) - radius;
        whole *= clamp(0.5 - d / max(fwidth(d), 1e-4), 0.0, 1.0);
    }
    // Steps in a gradient this long and dark show on a large screen.
    float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    c.rgb += (grain - 0.5) / 255.0 * c.a;
    fragColor = c * whole * qt_Opacity;
}
