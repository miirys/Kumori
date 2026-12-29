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
    float blurred;     // how far out of focus the tile's picture is
    float calm;        // how much a bright picture is held down
    float under;       // how much of the tile's own shade is on it
    float held;        // which part of a wide picture is kept: the tile's own at first, then the middle
    vec4 part;         // which part of it this draws: left, top, width, height
};
layout(binding = 1) uniform sampler2D tile;
layout(binding = 2) uniform sampler2D hero;

vec2 fill(vec2 uv, float aspect)
{
    float frame = size.x / max(size.y, 1.0);
    vec2 part = aspect > frame ? vec2(frame / aspect, 1.0) : vec2(1.0, aspect / frame);
    return clamp(uv * part + (1.0 - part) * vec2(held, 0.5), 0.0, 1.0);
}

float ramp(float a, float b, float x) { return clamp((x - a) / (b - a), 0.0, 1.0); }

// Holds a bright picture down to the dark the app is in, and leaves a dark one alone. How bright it
// is comes from its own small copies: around here, so that detail keeps its contrast, and overall.
vec3 calmed(vec3 c, vec3 around, vec3 all)
{
    const vec3 grey = vec3(0.2126, 0.7152, 0.0722);
    // A flat field of one strong colour is as loud as a white one, whatever its grey says.
    float a = max(dot(around, grey), 0.55 * max(around.r, max(around.g, around.b)));
    float b = max(dot(all, grey), 0.55 * max(all.r, max(all.g, all.b)));
    float y = mix(a, b, 0.45);
    float over = max(0.0, y - 0.24);
    c *= 0.24 / (0.24 + 0.7 * over) * (1.0 - 0.2 * over);
    float g = dot(c, grey);
    return mix(vec3(g), c, 1.0 - 0.22 * clamp(over * 2.5, 0.0, 1.0));
}

vec3 look(sampler2D t, vec2 at, vec3 c) { return mix(c, calmed(c, textureLod(t, at, 6.0).rgb, textureLod(t, vec2(0.5), 12.0).rgb), calm); }

// The tile's picture is far too small for a window. Read in two rings from its smaller copies it
// is evenly soft, with none of its pixels left to see.
vec3 unfocused(vec2 at)
{
    if (blurred < 0.004) return texture(tile, at).rgb;
    float lod = 2.2 * blurred;
    vec2 r = 0.02 * blurred * vec2(1.0 / tileAspect, 1.0);
    vec3 c = 0.16 * textureLod(tile, at, lod).rgb;
    c += 0.13 * (textureLod(tile, at + r * vec2(0.46, 0.19), lod).rgb + textureLod(tile, at + r * vec2(-0.19, 0.46), lod).rgb
        + textureLod(tile, at + r * vec2(-0.46, -0.19), lod).rgb + textureLod(tile, at + r * vec2(0.19, -0.46), lod).rgb);
    c += 0.08 * (textureLod(tile, at + r * vec2(0.38, 0.92), lod).rgb + textureLod(tile, at + r * vec2(-0.92, 0.38), lod).rgb
        + textureLod(tile, at + r * vec2(-0.38, -0.92), lod).rgb + textureLod(tile, at + r * vec2(0.92, -0.38), lod).rgb);
    return c;
}

void main()
{
    vec2 uv = part.xy + qt_TexCoord0 * part.zw;
    vec2 at = (uv - 0.5) / (1.0 + lean) + 0.5;
    at.y += rise;
    vec2 anchor = vec2(0.5, 0.3);
    at = (at - anchor) / (1.0 + zoom) + anchor;

    vec4 c = vec4(0.0);
    if (tileAspect > 0.0 && heroAmount < 1.0) { vec2 t = fill(at, tileAspect); c = vec4(look(tile, t, unfocused(t)), 1.0); }
    if (heroAspect > 0.0 && heroAmount > 0.0) { vec2 t = fill(at, heroAspect); c = mix(c, vec4(look(hero, t, texture(hero, t).rgb), 1.0), heroAmount); }

    float up = 1.0 - uv.y;
    float low = up < 0.2 ? mix(1.0, 0.88, up / 0.2)
              : up < 0.44 ? mix(0.88, 0.5, ramp(0.2, 0.44, up))
              : up < 0.66 ? mix(0.5, 0.12, ramp(0.44, 0.66, up))
              : mix(0.12, 0.0, ramp(0.66, 0.8, up));
    float side = uv.x < 0.34 ? mix(0.72, 0.34, uv.x / 0.34) : mix(0.34, 0.0, ramp(0.34, 0.62, uv.x));
    float top = 0.32 * (1.0 - ramp(0.0, 0.16, uv.y));
    // The shade the tile has under its words, as card.frag draws it, goes over into the page's.
    float own = 1.0 - (0.8 + 0.2 * under) * 0.86 * (1.0 - smoothstep(0.0, 0.72 + 0.7 * under, up));
    c.rgb *= mix(under < 0.0 ? 1.0 : own, (1.0 - low) * (1.0 - side) * (1.0 - top), grow);
    float near = uv.x < 0.35 ? mix(0.78, 0.624, uv.x / 0.35) : mix(0.624, 0.10, ramp(0.35, 1.0, uv.x));
    c.rgb *= 1.0 - near * scrim;
    // Further down than the picture goes there is only the dark of the page, and it runs out into that.
    float past = max(0.0, (0.5 / (1.0 + lean) + 0.5 + rise - anchor.y) / (1.0 + zoom) + anchor.y - 1.0);
    if (past > 0.0) { float t = ramp(0.0, min(0.5, 3.0 * past) * max(keep, 0.1), 1.0 - at.y); c.rgb *= t * t * (3.0 - 2.0 * t); }
    c.rgb *= 1.0 - dim;

    // Home's banner thins out in its own lower half, wherever it was scrolled to.
    float whole = 1.0 - (1.0 - keep) * ramp(0.5, 1.0, at.y);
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
