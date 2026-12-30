#version 450

layout(location = 0) in vec2 vTexCoord;

layout(set = 1, binding = 0) uniform sampler2D uTexture;

layout(location = 0) out vec4 oColor;

void main()
{
    oColor = vec4(texture(uTexture, vTexCoord).rgb, 1.0);
}
