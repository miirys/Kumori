#version 440
// A list that goes on past its top or bottom thins out there instead of being cut.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 ends;  // how much there is beyond the top and the bottom, up to 1
    float reach; // how far in it thins, as a share of the height
};
layout(binding = 1) uniform sampler2D source;

void main()
{
    float y = qt_TexCoord0.y;
    float top = mix(1.0, smoothstep(0.0, reach, y), ends.x), bottom = mix(1.0, smoothstep(0.0, reach, 1.0 - y), ends.y);
    fragColor = texture(source, qt_TexCoord0) * top * bottom * qt_Opacity;
}
