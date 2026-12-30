#version 450

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec2 vTexCoord;

layout(set = 0, binding = 0, std140) uniform Draw
{
    mat4 uTransform;
    vec4 uParams;
};

layout(set = 1, binding = 0) uniform sampler2D uTexture;

layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oColor1;
layout(location = 2) out vec4 oColor2;
layout(location = 3) out vec4 oColor3;

void main()
{
    vec4 texel = texture(uTexture, vTexCoord);
    float alpha = texel.a * vColor.a;
    if (uParams.x == 1.0)
        alpha = texel.a;
    else if (uParams.x == 2.0)
        alpha = vColor.a;
    if (uParams.y != 0.0 && alpha <= 0.0)
        discard;
    oColor = oColor1 = oColor2 = oColor3 = vec4(texel.rgb * vColor.rgb, alpha);
}
