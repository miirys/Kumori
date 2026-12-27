#version 440
// The account's picture in a circle, or a plain disc for as long as there is none.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float across;   // from the first picture to the second
    float shine;    // white over all of it
    vec4 disc;
    vec2 there;     // which of the two are pictures, and not the disc
};
layout(binding = 1) uniform sampler2D first;
layout(binding = 2) uniform sampler2D second;

vec3 look(vec4 p, float on) { return mix(disc.rgb, disc.rgb * (1.0 - p.a) + p.rgb, on); }

void main()
{
    float d = length(qt_TexCoord0 - 0.5) - 0.5;
    float px = max(fwidth(d), 1e-4);
    // Half a pixel in from the frame, which would cut the edge flat where they touch.
    float inside = clamp(-d / px, 0.0, 1.0);
    vec3 c = mix(look(texture(first, qt_TexCoord0, -0.5), there.x), look(texture(second, qt_TexCoord0, -0.5), there.y), across);
    fragColor = vec4(mix(c, vec3(1.0), shine), 1.0) * inside * qt_Opacity;
}
