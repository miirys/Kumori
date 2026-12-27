#version 440
// Spreads a small picture out over what lies around each dot, in sixteen reads.
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform buf {
    mat4 matrix;
    mat4 toRgb;
    vec4 level; // see picture.glsl
    vec4 reach; // the size of a dot, and how many dots away the inner and the outer reads are
    vec4 kind;  // 0 only spreads, 1 also works out the surroundings, 2 takes the bright parts
};
layout(binding = 1) uniform sampler2D source;

void main()
{
    vec4 sum = vec4(0.0);
    vec4 along = vec4(-reach.w, -reach.z, reach.z, reach.w), share = vec4(0.17, 0.33, 0.33, 0.17);
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
        vec4 c = texture(source, at + vec2(along[x], along[y]) * reach.xy);
        if (kind.x > 1.5) {
            float over = clamp((c.x - 0.6) * 2.5, 0.0, 1.0);
            c = vec4(clamp((toRgb * vec4((c.x - level.y) * level.z, c.yz, 1.0)).rgb, 0.0, 1.0) * over * over, 1.0);
        } else {
            c.w = c.x * c.x;
        }
        sum += c * share[x] * share[y];
    }
    if (kind.x > 0.5 && kind.x < 1.5) {
        // The straight line that best turns a dot's brightness into its surroundings': level where
        // little goes on, and the dot itself where there is an edge.
        float much = max(sum.w - sum.x * sum.x, 0.0) * 200.0, a = much * much / (much * much + 1.0);
        sum = vec4(a, sum.x * (1.0 - a), 0.0, 1.0);
    }
    color = sum;
}
