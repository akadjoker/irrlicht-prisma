#version 450

layout(set = 0, binding = 0, std140) uniform Draw
{
    mat4 uTransform;
    vec4 uColor;
};

layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oColor1;
layout(location = 2) out vec4 oColor2;
layout(location = 3) out vec4 oColor3;

void main()
{
    oColor = oColor1 = oColor2 = oColor3 = uColor;
}
