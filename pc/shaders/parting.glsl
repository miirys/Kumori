// A picture that gives way to what lies behind it, in depth: it goes out of focus, comes nearer and opens,
// its dark parts first and its lights last. It is out of focus before anything shows behind it, so there
// are never two sharp pictures at once, and how far each part has got lies so close to its neighbours'
// that there is never an edge.
layout(binding = 1) uniform sampler2D page;

vec4 soft(vec2 at, vec2 by, float level)
{
    // Two rings of looks at a smaller copy. Its own pixels are about as wide as the gap between them.
    vec4 c = 0.16 * textureLod(page, at, level);
    for (int i = 0; i < 4; i++) {
        float a = 0.6 + 1.5708 * float(i);
        c += 0.13 * textureLod(page, at + 0.5 * by * vec2(cos(a), sin(a)), level);
    }
    for (int i = 0; i < 6; i++) {
        float a = 0.2 + 1.0472 * float(i);
        c += 0.0533333 * textureLod(page, at + by * vec2(cos(a), sin(a)), level);
    }
    return c;
}

// `go` runs evenly from 0 to 1, `last` says from 0 to 1 how late each part opens.
vec4 parting(vec2 uv, vec2 size, float density, float go, float last)
{
    if (go <= 0.0) return textureLod(page, uv, 0.0);
    vec2 focal = vec2(0.5, 0.46), at = (uv - focal) / (1.0 + 0.24 * go * go * (2.0 - go)) + focal;
    float r = 72.0 * smoothstep(0.0, 0.6, go) * density;
    vec4 c = soft(at, r / (size * density), log2(max(1.0, r / 3.0)));
    float lit = smoothstep(0.02, 0.45, dot(textureLod(page, at, 6.5).rgb, vec3(0.3, 0.55, 0.15)));
    float late = 0.3 * (0.7 * last + 0.3 * lit);
    return c * (1.0 - smoothstep(0.2 + late, 0.64 + late, go));
}
float grain(vec2 at) { return (fract(52.9829189 * fract(dot(at, vec2(0.06711056, 0.00583715)))) - 0.5) / 255.0; }
