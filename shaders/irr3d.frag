#version 450
#extension GL_GOOGLE_include_directive : require
#include "irr3d.glsl"

#ifdef IRR_SHADER_STAGES
// the fixed function fragment stage behind a vertex shader of the application
layout(location = 0) in irr_Varyings
{
    vec4 irr_FrontColor;
    flat vec4 irr_FlatColor;
    vec4 irr_FrontSecondaryColor;
    float irr_FogFragCoord;
    vec4 irr_TexCoord[8];
};

vec4 vColor;
vec4 vFlatColor;
vec4 vSpecular;
vec4 vFlatSpecular;
vec2 vTexCoord0;
vec2 vTexCoord1;
float vFog;
vec3 vLightVector0;
vec3 vLightVector1;
vec3 vEyeVector;
#else
layout(location = 0) in vec4 vColor;
layout(location = 1) flat in vec4 vFlatColor;
layout(location = 2) in vec4 vSpecular;
layout(location = 3) flat in vec4 vFlatSpecular;
layout(location = 4) in vec2 vTexCoord0;
layout(location = 5) in vec2 vTexCoord1;
layout(location = 6) in float vFog;
layout(location = 7) in vec3 vLightVector0;
layout(location = 8) in vec3 vLightVector1;
layout(location = 9) in vec3 vEyeVector;
#endif

layout(set = 1, binding = 0) uniform sampler2D uTexture0;
layout(set = 1, binding = 1) uniform sampler2D uTexture1;

// the fixed pipeline writes its colour to every target
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oColor1;
layout(location = 2) out vec4 oColor2;
layout(location = 3) out vec4 oColor3;

//! the texture units of the OpenGL material renderers
vec4 combine(int type, vec4 primary, vec2 coord0, vec2 coord1)
{
    bool has0 = (uMode.w & 1) != 0;
    bool has1 = (uMode.w & 2) != 0;
    vec4 texel0 = texture(uTexture0, coord0);
    vec4 texel1 = texture(uTexture1, coord1);
    vec4 result = primary;

    if (type == ONETEXTURE_BLEND)
    {
        if (has0)
        {
            result.rgb = min(texel0.rgb * primary.rgb * float(uBlend.x), 1.0);
            // E_ALPHA_SOURCE: 0 modulates, 1 vertex colour, 2 texture
            result.a = uBlend.y == 1 ? primary.a : (uBlend.y == 2 ? texel0.a : texel0.a * primary.a);
        }
        return result;
    }

    bool lightmap = type >= LIGHTMAP && type <= LIGHTMAP_LIGHTING_M4;
    if (has0)
        result = (lightmap && type < LIGHTMAP_LIGHTING) ? texel0 : texel0 * primary;

    if (type == TRANSPARENT_ALPHA_CHANNEL && has0)
        result.a = texel0.a;
    else if (type == TRANSPARENT_VERTEX_ALPHA || type == TRANSPARENT_REFLECTION_2_LAYER)
        result.a = primary.a;

    if (!has1)
        return result;

    if (type == SOLID_2_LAYER)
    {
        result.rgb = texel1.rgb * primary.a + result.rgb * (1.0 - primary.a);
        result.a = primary.a;
    }
    else if (lightmap)
    {
        float scale = 1.0;
        if (type == LIGHTMAP_M2 || type == LIGHTMAP_LIGHTING_M2)
            scale = 2.0;
        else if (type == LIGHTMAP_M4 || type == LIGHTMAP_LIGHTING_M4)
            scale = 4.0;
        vec3 color = type == LIGHTMAP_ADD ? texel1.rgb + result.rgb : texel1.rgb * result.rgb;
        result = vec4(min(color * scale, 1.0), texel1.a * result.a);
    }
    else if (type == DETAIL_MAP)
    {
        result.rgb = clamp(texel1.rgb + result.rgb - 0.5, 0.0, 1.0);
        result.a *= texel1.a;
    }
    else if (type == REFLECTION_2_LAYER)
        result *= texel1;
    else if (type == TRANSPARENT_REFLECTION_2_LAYER)
        result.rgb *= texel1.rgb;
    return result;
}

//! COpenGLNormalMapRenderer and COpenGLParallaxMapRenderer
vec4 bump(int type, vec4 light0, vec3 light1)
{
    vec2 coord = vTexCoord0;
    if (type >= PARALLAX_MAP_SOLID)
    {
        float height = (texture(uTexture1, coord).a * 2.0 - 1.0) * uParams.w;
        coord += (vEyeVector.xy * 2.0 - 1.0) * height;
    }
    vec4 base = texture(uTexture0, coord);
    vec3 normal = texture(uTexture1, coord).rgb * 2.0 - 1.0;
    vec3 sum = light0.rgb * clamp(dot(normal, vLightVector0 * 2.0 - 1.0), 0.0, 1.0) +
        light1 * clamp(dot(normal, vLightVector1 * 2.0 - 1.0), 0.0, 1.0);
    return vec4(min(sum * base.rgb, 1.0), light0.a);
}

void main()
{
#ifdef IRR_SHADER_STAGES
    vColor = irr_FrontColor;
    vFlatColor = irr_FlatColor;
    vSpecular = vFlatSpecular = irr_FrontSecondaryColor;
    vTexCoord0 = irr_TexCoord[0].xy / irr_TexCoord[0].w;
    vTexCoord1 = irr_TexCoord[1].xy / irr_TexCoord[1].w;
    // gl_FogFragCoord is a distance, and the shader has added no specular colour
    vFog = irr_FogFragCoord;
    int flags = uMode.x | FLAG_PIXEL_FOG | FLAG_LIGHTING;
#else
    int flags = uMode.x;
#endif
    int type = uMode.y;
    bool flatShading = (flags & FLAG_FLAT) != 0;
    vec4 primary = flatShading ? vFlatColor : vColor;
    vec3 secondary = flatShading ? vFlatSpecular.rgb : vSpecular.rgb;
    vec2 coord0 = vTexCoord0;
    vec2 coord1 = vTexCoord1;
    if ((flags & FLAG_POINT_SPRITE) != 0)
        coord0 = coord1 = (flags & FLAG_FLIP_SPRITE) != 0 ? vec2(gl_PointCoord.x, 1.0 - gl_PointCoord.y) : gl_PointCoord;

    vec4 color;
    if (type >= NORMAL_MAP_SOLID && type <= PARALLAX_MAP_VERTEX_ALPHA)
        color = bump(type, primary, secondary);
    else
    {
        color = combine(type, primary, coord0, coord1);
        if ((flags & FLAG_LIGHTING) != 0)
            color.rgb = min(color.rgb + secondary, 1.0);
    }

    if ((flags & FLAG_FOG) != 0)
    {
        float factor = (flags & FLAG_PIXEL_FOG) != 0 ? fogFactor(vFog) : vFog;
        color.rgb = mix(uFogColor.rgb, color.rgb, factor);
    }

    // glAlphaFunc(GL_GREATER)
    if (uParams.y >= 0.0 && color.a <= uParams.y)
        discard;
    oColor = oColor1 = oColor2 = oColor3 = color;
}
