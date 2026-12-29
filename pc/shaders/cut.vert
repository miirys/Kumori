#version 440
layout(location = 0) in vec4 qt_Vertex;
layout(location = 1) in vec2 qt_MultiTexCoord0;
layout(location = 0) out vec2 uv; // from the upper left corner, whichever way up the letters' copy is
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    vec4 part;
    vec4 drift;
    vec2 size;
    float qt_Opacity;
    float light;
};

void main()
{
    uv = qt_MultiTexCoord0;
    gl_Position = qt_Matrix * qt_Vertex;
}
