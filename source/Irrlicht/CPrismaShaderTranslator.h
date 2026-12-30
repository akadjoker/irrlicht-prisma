// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#ifndef __C_PRISMA_SHADER_TRANSLATOR_H_INCLUDED__
#define __C_PRISMA_SHADER_TRANSLATOR_H_INCLUDED__

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "irrArray.h"
#include "irrString.h"

namespace irr
{
namespace video
{

//! uniform block slots of a material with shaders; 0 and 1 are those of the fixed function stage
enum E_PRISMA_SHADER_BLOCK
{
	EPSB_STATE = 2,
	EPSB_VERTEX = 3,
	EPSB_FRAGMENT = 4
};

//! names of the blocks of EPSB_STATE, EPSB_VERTEX and EPSB_FRAGMENT
extern const c8* const PrismaShaderBlockNames[3];

//! uniform block irr_State
struct SPrismaShaderState
{
	f32 ModelViewProjection[16];
	f32 ModelView[16];
	f32 Projection[16];
	f32 Normal[16];
	f32 Texture[4][16];
	//! -1 when a render target is drawn upside down, its height, alpha reference, point size
	f32 Target[4];
	//! gl_MultiTexCoord1 and 2 present, flat shading, gl_MultiTexCoord0 present
	f32 Vertex[4];
};

//! the shaders of an application in the dialects of the two backends
struct SPrismaTranslation
{
	//! [0] vertex, [1] fragment; empty when that stage is the fixed function one
	core::stringc Vulkan[2];
	core::stringc OpenGL[2];
	//! the sampler irr_sN in the shaders is the uniform Samplers[N - FirstSampler]
	core::array<core::stringc> Samplers;
	u32 FirstSampler;
	//! the samplers each stage reads, one bit per N
	u32 StageSamplers[2];
};

//! GLSL as OpenGL takes it to GLSL of Vulkan and OpenGL; a source may be 0
bool translateGLSL(const c8* vertex, const c8* fragment, SPrismaTranslation& out, core::stringc& log);

} // end namespace video
} // end namespace irr

#endif // _IRR_COMPILE_WITH_PRISMA_
#endif
