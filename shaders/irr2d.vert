#version 450

layout(location = 0) in vec3 aPosition;
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec2 aTexCoord;

layout(set = 0, binding = 0, std140) uniform Draw
{
    mat4 uTransform;
    vec4 uParams;
};

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec2 vTexCoord;

void main()
{
    // SColor lies in memory as blue, green, red, alpha
    vColor = aColor.bgra;
    vTexCoord = aTexCoord;
    gl_PointSize = uParams.z;
    gl_Position = uTransform * vec4(aPosition.xy, 0.0, 1.0);
}
