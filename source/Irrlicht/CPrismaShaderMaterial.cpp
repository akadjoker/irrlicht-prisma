// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "CPrismaShaderMaterial.h"
#include "CPrismaDriver.h"
#include "IShaderConstantSetCallBack.h"
#include "os.h"
#include <stdio.h>

namespace irr
{
namespace video
{

namespace
{
	//! columns, rows and kind of the types glGetActiveUniform names; 0 columns for others
	void typeShape(u32 type, u32& columns, u32& rows, u32& kind)
	{
		columns = 1;
		rows = 1;
		kind = 0;
		switch (type)
		{
		case 0x1406: break; // GL_FLOAT
		case 0x8B50: case 0x8B51: case 0x8B52: rows = type - 0x8B50 + 2; break;
		case 0x8B5A: case 0x8B5B: case 0x8B5C: columns = rows = type - 0x8B5A + 2; break;
		case 0x1404: kind = 1; break; // GL_INT
		case 0x8B53: case 0x8B54: case 0x8B55: kind = 1; rows = type - 0x8B53 + 2; break;
		case 0x8B56: kind = 2; break; // GL_BOOL
		case 0x8B57: case 0x8B58: case 0x8B59: kind = 2; rows = type - 0x8B57 + 2; break;
		default: columns = 0; break;
		}
	}

	const c8* const SamplerNames[8] = { "irr_s0", "irr_s1", "irr_s2", "irr_s3", "irr_s4", "irr_s5", "irr_s6", "irr_s7" };
}


CPrismaShaderMaterial::CPrismaShaderMaterial(CPrismaDriver* driver, IShaderConstantSetCallBack* callback,
		E_MATERIAL_TYPE baseType, bool transparent, s32 userData)
	: FirstSampler(0), BaseType(baseType), Id(0), Driver(driver), CallBack(callback),
	Transparent(transparent), UserData(userData)
{
	#ifdef _DEBUG
	setDebugName("CPrismaShaderMaterial");
	#endif

	StageSamplers[0] = StageSamplers[1] = 0;
	if (CallBack)
		CallBack->grab();
}


CPrismaShaderMaterial::~CPrismaShaderMaterial()
{
	if (CallBack)
		CallBack->drop();
}


void CPrismaShaderMaterial::release()
{
	for (u32 i=0; i<2; ++i)
		if (Stages[i].Shader.valid())
		{
			Driver->getPrisma()->destroy(Stages[i].Shader);
			Stages[i].Shader = prisma::ShaderHandle();
		}
}


bool CPrismaShaderMaterial::compile(const c8* vertex, const c8* fragment)
{
	SPrismaTranslation translation;
	core::stringc log;
	if (!translateGLSL(vertex, fragment, translation, log))
	{
		os::Printer::log("GLSL shader failed to compile", ELL_ERROR);
		os::Printer::log(log.c_str(), ELL_ERROR);
		return false;
	}

	Samplers = translation.Samplers;
	SamplerLayers.set_used(Samplers.size());
	for (u32 i=0; i<SamplerLayers.size(); ++i)
		SamplerLayers[i] = 0;
	FirstSampler = translation.FirstSampler;
	StageSamplers[0] = translation.StageSamplers[0];
	StageSamplers[1] = translation.StageSamplers[1];

	return (!vertex || createStage(0, translation)) && (!fragment || createStage(1, translation));
}


bool CPrismaShaderMaterial::createStage(u32 s, const SPrismaTranslation& translation)
{
	SStage& stage = Stages[s];
	core::array<u32> spirv;
	core::stringc log;
	u32 blockSize = 0;
	if (!compileGLSL(s == 0, translation.Vulkan[s].c_str(), spirv, PrismaShaderBlockNames[1+s],
			stage.Uniforms, blockSize, log))
	{
		os::Printer::log("GLSL shader failed to compile", ELL_ERROR);
		os::Printer::log(log.c_str(), ELL_ERROR);
		return false;
	}
	stage.Data.set_used(blockSize);
	for (u32 i=0; i<blockSize; ++i)
		stage.Data[i] = 0;

	prisma::ShaderBinding bindings[2+8];
	u32 count = 0;
	bindings[count].name = PrismaShaderBlockNames[0];
	bindings[count++].slot = EPSB_STATE;
	if (translation.Vulkan[s].find(PrismaShaderBlockNames[1+s]) >= 0)
	{
		bindings[count].name = PrismaShaderBlockNames[1+s];
		bindings[count++].slot = EPSB_VERTEX + s;
	}
	for (u32 i=0; i<8; ++i)
		if (translation.StageSamplers[s] & (1u << i))
		{
			bindings[count].kind = prisma::BindingKind::Texture;
			bindings[count].name = SamplerNames[i];
			bindings[count++].slot = i;
		}

	prisma::ShaderDesc desc;
	desc.stage = s ? prisma::ShaderStage::Fragment : prisma::ShaderStage::Vertex;
	desc.source = translation.OpenGL[s].c_str();
	desc.spirv = spirv.const_pointer();
	desc.spirvSize = spirv.size() * sizeof(u32);
	desc.bindings = bindings;
	desc.bindingCount = count;
	stage.Shader = Driver->getPrisma()->createShader(desc);
	if (!stage.Shader.valid())
	{
		os::Printer::log("GLSL shader failed to compile", ELL_ERROR);
		return false;
	}
	return true;
}


void CPrismaShaderMaterial::OnSetMaterial(const SMaterial& material, const SMaterial& lastMaterial,
		bool resetAllRenderstates, IMaterialRendererServices* services)
{
	if (CallBack)
		CallBack->OnSetMaterial(material);
}


bool CPrismaShaderMaterial::OnRender(IMaterialRendererServices* service, E_VERTEX_TYPE vtxtype)
{
	if (CallBack)
		CallBack->OnSetConstants(this, UserData);
	// after the callback, which may have drawn something itself
	Driver->useShaderMaterial(this);
	return true;
}


//! the states are those of the material of the draw
void CPrismaShaderMaterial::setBasicRenderStates(const SMaterial& material, const SMaterial& lastMaterial,
		bool resetAllRenderstates)
{
}


//! a GLSL program has one set of uniforms for both of its stages
bool CPrismaShaderMaterial::setConstant(const c8* name, E_VALUE kind, const void* data, int count)
{
	const f32* floats = static_cast<const f32*>(data);
	const s32* ints = static_cast<const s32*>(data);
	const bool* bools = static_cast<const bool*>(data);

	for (u32 i=0; i<Samplers.size(); ++i)
		if (Samplers[i] == name)
		{
			if (kind == EV_BOOL || count < 1)
				return false;
			SamplerLayers[i] = kind == EV_FLOAT ? (s32)floats[0] : ints[0];
			return true;
		}

	// arrays are named "a[0]" by glGetActiveUniform, plain "a" is taken too
	core::stringc plain(name);
	const bool suffix = plain.size() > 3 && plain.subString(plain.size()-3, 3) == "[0]";
	if (suffix)
		plain = plain.subString(0, plain.size()-3);

	bool found = false;
	for (u32 s=0; s<2; ++s)
		for (u32 i=0; i<Stages[s].Uniforms.size(); ++i)
		{
			const SPrismaUniform& uniform = Stages[s].Uniforms[i];
			if (!(uniform.Name == plain) || (suffix && !uniform.Array))
				continue;

			u32 columns, rows, type;
			typeShape(uniform.Type, columns, rows, type);
			if (!columns || type != (u32)kind)
				continue;
			found = true;

			const u32 components = columns * rows;
			u32 elements = count > 0 ? (u32)count / components : 0;
			// OpenGL refuses several values for one which is no array
			if (!uniform.Array && elements > 1)
				continue;
			elements = core::min_(elements, uniform.Size);

			u8* target = Stages[s].Data.pointer() + uniform.Offset;
			u32 value = 0;
			for (u32 e=0; e<elements; ++e)
				for (u32 c=0; c<columns; ++c)
					for (u32 r=0; r<rows; ++r, ++value)
					{
						// std140: columns and array elements 16 bytes apart
						u8* out = target + (e*columns + c)*16 + r*4;
						if (kind == EV_BOOL)
						{
							const u32 b = bools[value] ? 1 : 0;
							memcpy(out, &b, 4);
						}
						else
							memcpy(out, &ints[value], 4);
					}
		}
	return found;
}


bool CPrismaShaderMaterial::setVertexShaderConstant(const c8* name, const f32* floats, int count)
{
	return setConstant(name, EV_FLOAT, floats, count);
}


bool CPrismaShaderMaterial::setVertexShaderConstant(const c8* name, const bool* bools, int count)
{
	return setConstant(name, EV_BOOL, bools, count);
}


bool CPrismaShaderMaterial::setVertexShaderConstant(const c8* name, const s32* ints, int count)
{
	return setConstant(name, EV_INT, ints, count);
}


void CPrismaShaderMaterial::setVertexShaderConstant(const f32* data, s32 startRegister, s32 constantAmount)
{
	os::Printer::log("Cannot set constant, please use high level shader call instead.", ELL_WARNING);
}


bool CPrismaShaderMaterial::setPixelShaderConstant(const c8* name, const f32* floats, int count)
{
	return setConstant(name, EV_FLOAT, floats, count);
}


bool CPrismaShaderMaterial::setPixelShaderConstant(const c8* name, const bool* bools, int count)
{
	return setConstant(name, EV_BOOL, bools, count);
}


bool CPrismaShaderMaterial::setPixelShaderConstant(const c8* name, const s32* ints, int count)
{
	return setConstant(name, EV_INT, ints, count);
}


void CPrismaShaderMaterial::setPixelShaderConstant(const f32* data, s32 startRegister, s32 constantAmount)
{
	os::Printer::log("Cannot set constant, use high level shader call.", ELL_WARNING);
}


IVideoDriver* CPrismaShaderMaterial::getVideoDriver()
{
	return Driver;
}

} // end namespace video
} // end namespace irr

#endif // _IRR_COMPILE_WITH_PRISMA_
