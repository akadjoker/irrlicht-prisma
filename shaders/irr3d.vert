#version 450
#extension GL_GOOGLE_include_directive : require
#include "irr3d.glsl"

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec2 aTexCoord0;
layout(location = 4) in vec2 aTexCoord1;
layout(location = 5) in vec3 aTangent;
layout(location = 6) in vec3 aBinormal;

#ifdef IRR_SHADER_STAGES
// the fixed function vertex stage before a fragment shader of the application
layout(location = 0) out irr_Varyings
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
//! fog factor, or the distance when the fog is per pixel
float vFog;
vec3 vLightVector0;
vec3 vLightVector1;
vec3 vEyeVector;
#else
layout(location = 0) out vec4 vColor;
layout(location = 1) flat out vec4 vFlatColor;
layout(location = 2) out vec4 vSpecular;
layout(location = 3) flat out vec4 vFlatSpecular;
layout(location = 4) out vec2 vTexCoord0;
layout(location = 5) out vec2 vTexCoord1;
//! fog factor, or the distance when the fog is per pixel
layout(location = 6) out float vFog;
layout(location = 7) out vec3 vLightVector0;
layout(location = 8) out vec3 vLightVector1;
layout(location = 9) out vec3 vEyeVector;
#endif

struct Light
{
    vec4 position; // eye space, w = 0 for a directional one
    vec4 ambient;
    vec4 diffuse;
    vec4 specular;
    vec4 spot; // direction and exponent
    vec4 attenuation; // and the cosine of the cutoff, -1 without a cone
};

layout(set = 0, binding = 1, std140) uniform Lights
{
    ivec4 uLightCount;
    Light uLights[8];
};

vec2 transformTexCoord(int unit, vec2 coord)
{
    vec3 t = vec3(coord, 1.0);
    return vec2(dot(uTextureRows[unit*2].xyz, t), dot(uTextureRows[unit*2+1].xyz, t));
}

vec2 sphereCoord(vec3 eye, vec3 normal)
{
    vec3 u = normalize(eye);
    vec3 r = u - 2.0 * normal * dot(normal, u);
    float m = 2.0 * sqrt(r.x*r.x + r.y*r.y + (r.z + 1.0)*(r.z + 1.0));
    return r.xy / m + 0.5;
}

//! the lighting of OpenGL's fixed pipeline with a local viewer and separate specular colour
void light(vec3 eye, vec3 normal, vec4 color, out vec4 primary, out vec3 secondary)
{
    int colorMaterial = uMode.z;
    vec3 ambient = (colorMaterial == 2 || colorMaterial == 5) ? color.rgb : uMaterialAmbient.rgb;
    vec4 diffuse = (colorMaterial == 1 || colorMaterial == 5) ? color : uMaterialDiffuse;
    vec3 emissive = colorMaterial == 3 ? color.rgb : uMaterialEmissive.rgb;
    float shininess = uParams.x;
    vec3 specular = colorMaterial == 4 ? color.rgb : (shininess != 0.0 ? uMaterialSpecular.rgb : vec3(0.0));

    vec3 sum = emissive + ambient * uGlobalAmbient.rgb;
    secondary = vec3(0.0);
    vec3 toViewer = -normalize(eye);
    for (int i = 0; i < uLightCount.x; ++i)
    {
        vec3 toLight;
        float scale = 1.0;
        if (uLights[i].position.w == 0.0)
            toLight = normalize(uLights[i].position.xyz);
        else
        {
            vec3 d = uLights[i].position.xyz - eye;
            float distance = length(d);
            toLight = d / distance;
            vec3 a = uLights[i].attenuation.xyz;
            scale = 1.0 / (a.x + a.y * distance + a.z * distance * distance);
            if (uLights[i].attenuation.w > -1.0)
            {
                float cone = dot(-toLight, normalize(uLights[i].spot.xyz));
                if (cone >= uLights[i].attenuation.w)
                    scale *= pow(max(cone, 0.0), uLights[i].spot.w);
                else
                    scale = 0.0;
            }
        }
        float lambert = dot(normal, toLight);
        sum += scale * (ambient * uLights[i].ambient.rgb + diffuse.rgb * uLights[i].diffuse.rgb * max(lambert, 0.0));
        if (lambert > 0.0)
        {
            float highlight = max(dot(normal, normalize(toLight + toViewer)), 0.0);
            secondary += scale * specular * uLights[i].specular.rgb * pow(highlight, shininess);
        }
    }
    primary = clamp(vec4(sum, diffuse.a), 0.0, 1.0);
    secondary = clamp(secondary, 0.0, 1.0);
}

void main()
{
    int flags = uMode.x;
    int type = uMode.y;
    // SColor lies in memory as blue, green, red, alpha
    vec4 color = aColor.bgra;
    vec4 position = vec4(aPosition, 1.0);
    vec3 eye = (uModelView * position).xyz;
    gl_Position = uTransform * position;

    vec4 primary = color;
    vec3 secondary = vec3(0.0);
    vTexCoord0 = vec2(0.0);
    vTexCoord1 = vec2(0.0);
    vLightVector0 = vec3(0.0);
    vLightVector1 = vec3(0.0);
    vEyeVector = vec3(0.0);
    float fogDistance = (flags & FLAG_RANGE_FOG) != 0 ? length(eye) : abs(eye.z);

    if (type >= NORMAL_MAP_SOLID && type <= PARALLAX_MAP_VERTEX_ALPHA)
    {
        // light and eye vectors in tangent space, the light colours attenuated
        mat3 toTangent = transpose(mat3(aTangent, aBinormal, aNormal));
        vec3 d0 = uBumpLightPosition[0].xyz - aPosition;
        vec3 d1 = uBumpLightPosition[1].xyz - aPosition;
        vLightVector0 = normalize(toTangent * d0) * 0.5 + 0.5;
        vLightVector1 = normalize(toTangent * d1) * 0.5 + 0.5;
        primary = vec4(clamp(uBumpLightColor[0].rgb / sqrt(dot(d0, d0) * uBumpLightColor[0].a), 0.0, 1.0), color.a);
        secondary = clamp(uBumpLightColor[1].rgb / sqrt(dot(d1, d1) * uBumpLightColor[1].a), 0.0, 1.0);
        vec3 toEye = normalize(toTangent * (uBumpEye.xyz - aPosition));
        vEyeVector = toEye * vec3(1.0, -1.0, -1.0) * 0.5 + 0.5;
        vTexCoord0 = aTexCoord0;
        fogDistance = gl_Position.z;
    }
    else
    {
        vec3 normal = mat3(uNormal) * aNormal;
        if ((flags & FLAG_NORMALIZE) != 0)
            normal = normalize(normal);
        if ((flags & FLAG_LIGHTING) != 0)
            light(eye, normal, color, primary, secondary);
        vec2 coord0 = aTexCoord0;
        vec2 coord1 = aTexCoord1;
        if (type == SPHERE_MAP)
            coord0 = sphereCoord(eye, normal);
        if (type == REFLECTION_2_LAYER || type == TRANSPARENT_REFLECTION_2_LAYER)
            coord1 = sphereCoord(eye, normal);
        if ((flags & FLAG_NO_TEXCOORDS) != 0)
            coord0 = coord1 = vec2(0.0);
        vTexCoord0 = transformTexCoord(0, coord0);
        vTexCoord1 = transformTexCoord(1, coord1);
    }

    vColor = vFlatColor = primary;
    vSpecular = vFlatSpecular = vec4(secondary, 1.0);

    vFog = fogDistance;
    if ((flags & FLAG_PIXEL_FOG) == 0)
        vFog = fogFactor(fogDistance);

    // the point size attenuation of the OpenGL driver: constant 1, linear 1
    gl_PointSize = uParams.z;
    if ((flags & FLAG_ATTENUATE_POINTS) != 0)
        gl_PointSize = min(uParams.z * sqrt(1.0 / (1.0 + length(eye))), uParams.z);

#ifdef IRR_SHADER_STAGES
    irr_FrontColor = irr_FlatColor = primary;
    irr_FrontSecondaryColor = vec4(secondary, 1.0);
    irr_FogFragCoord = fogDistance;
    for (int i = 0; i < 8; ++i)
        irr_TexCoord[i] = vec4(0.0, 0.0, 0.0, 1.0);
    irr_TexCoord[0].xy = vTexCoord0;
    irr_TexCoord[1].xy = vTexCoord1;
#endif
}
