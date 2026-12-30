// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#ifndef __C_PRISMA_SHADER_COMPILER_H_INCLUDED__
#define __C_PRISMA_SHADER_COMPILER_H_INCLUDED__

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "irrArray.h"
#include "irrString.h"

namespace irr
{
namespace video
{

//! a member of a uniform block
struct SPrismaUniform
{
	core::stringc Name;
	//! the type as glGetActiveUniform gives it
	u32 Type;
	//! elements of an array, else 1
	u32 Size;
	u32 Offset;
	bool Array;
};

//! runs the preprocessor of glslang: the macros of the preamble and of the source expanded
bool preprocessGLSL(bool vertex, const c8* preamble, const c8* source, core::stringc& out, core::stringc& log);

//! SPIR-V of a shader in the Vulkan dialect, and the members of the uniform block blockName
bool compileGLSL(bool vertex, const c8* source, core::array<u32>& spirv, const c8* blockName,
	core::array<SPrismaUniform>& uniforms, u32& blockSize, core::stringc& log);

} // end namespace video
} // end namespace irr

#endif // _IRR_COMPILE_WITH_PRISMA_
#endif
