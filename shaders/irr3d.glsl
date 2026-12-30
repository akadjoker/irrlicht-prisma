// shared by irr3d.vert and irr3d.frag

// E_MATERIAL_TYPE
const int SOLID = 0;
const int SOLID_2_LAYER = 1;
const int LIGHTMAP = 2;
const int LIGHTMAP_ADD = 3;
const int LIGHTMAP_M2 = 4;
const int LIGHTMAP_M4 = 5;
const int LIGHTMAP_LIGHTING = 6;
const int LIGHTMAP_LIGHTING_M2 = 7;
const int LIGHTMAP_LIGHTING_M4 = 8;
const int DETAIL_MAP = 9;
const int SPHERE_MAP = 10;
const int REFLECTION_2_LAYER = 11;
const int TRANSPARENT_ADD_COLOR = 12;
const int TRANSPARENT_ALPHA_CHANNEL = 13;
const int TRANSPARENT_ALPHA_CHANNEL_REF = 14;
const int TRANSPARENT_VERTEX_ALPHA = 15;
const int TRANSPARENT_REFLECTION_2_LAYER = 16;
const int NORMAL_MAP_SOLID = 17;
const int PARALLAX_MAP_SOLID = 20;
const int PARALLAX_MAP_VERTEX_ALPHA = 22;
const int ONETEXTURE_BLEND = 23;

const int FLAG_LIGHTING = 1;
const int FLAG_NORMALIZE = 2;
const int FLAG_FOG = 4;
const int FLAG_PIXEL_FOG = 8;
const int FLAG_RANGE_FOG = 16;
const int FLAG_FLAT = 32;
const int FLAG_POINT_SPRITE = 64;
const int FLAG_NO_TEXCOORDS = 128;
const int FLAG_ATTENUATE_POINTS = 256;
const int FLAG_FLIP_SPRITE = 512;

layout(set = 0, binding = 0, std140) uniform Draw
{
    mat4 uTransform;
    mat4 uModelView;
    mat4 uNormal;
    vec4 uTextureRows[4];
    vec4 uMaterialAmbient;
    vec4 uMaterialDiffuse;
    vec4 uMaterialEmissive;
    vec4 uMaterialSpecular;
    vec4 uGlobalAmbient;
    vec4 uFogColor;
    vec4 uFog; // start, end, density, E_FOG_TYPE
    vec4 uParams; // shininess, alpha reference, point size, parallax height
    ivec4 uMode; // flags, material type, colour material, textures present
    ivec4 uBlend; // modulate, alpha source
    vec4 uBumpLightPosition[2];
    vec4 uBumpLightColor[2]; // a = 1 / radius^2
    vec4 uBumpEye;
};

float fogFactor(float distance)
{
    float factor;
    if (uFog.w == 1.0) // EFT_FOG_LINEAR
        factor = (uFog.y - distance) / (uFog.y - uFog.x);
    else if (uFog.w == 0.0) // EFT_FOG_EXP
        factor = exp(-uFog.z * distance);
    else
        factor = exp(-uFog.z * uFog.z * distance * distance);
    return clamp(factor, 0.0, 1.0);
}
