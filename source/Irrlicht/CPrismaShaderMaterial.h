// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#ifndef __C_PRISMA_SHADER_MATERIAL_H_INCLUDED__
#define __C_PRISMA_SHADER_MATERIAL_H_INCLUDED__

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "IMaterialRenderer.h"
#include "IMaterialRendererServices.h"
#include "EMaterialTypes.h"
#include "CPrismaShaderCompiler.h"
#include "CPrismaShaderTranslator.h"
#include "prisma/rhi/Types.h"

namespace irr
{
namespace video
{

class CPrismaDriver;
class IShaderConstantSetCallBack;

//! A material with shaders of the application, with the behaviour of COpenGLSLMaterialRenderer.
/** The values of the uniforms are kept here, as a GLSL program keeps them, and the
driver copies them into every draw it records. */
class CPrismaShaderMaterial : public IMaterialRenderer, public IMaterialRendererServices
{
public:

	//! one stage with shaders of the application
	struct SStage
	{
		prisma::ShaderHandle Shader;
		//! members of the uniform block of the stage
		core::array<SPrismaUniform> Uniforms;
		core::array<u8> Data;
	};

	CPrismaShaderMaterial(CPrismaDriver* driver, IShaderConstantSetCallBack* callback,
		E_MATERIAL_TYPE baseType, bool transparent, s32 userData);
	virtual ~CPrismaShaderMaterial();

	//! translates and compiles; false with the reason logged
	bool compile(const c8* vertex, const c8* fragment);

	//! destroys the shaders, the renderer may outlive the driver
	void release();

	virtual void OnSetMaterial(const SMaterial& material, const SMaterial& lastMaterial,
		bool resetAllRenderstates, IMaterialRendererServices* services);
	virtual bool OnRender(IMaterialRendererServices* service, E_VERTEX_TYPE vtxtype);
	virtual bool isTransparent() const { return Transparent; }

	virtual void setBasicRenderStates(const SMaterial& material, const SMaterial& lastMaterial,
		bool resetAllRenderstates);
	virtual bool setVertexShaderConstant(const c8* name, const f32* floats, int count);
	virtual bool setVertexShaderConstant(const c8* name, const bool* bools, int count);
	virtual bool setVertexShaderConstant(const c8* name, const s32* ints, int count);
	virtual void setVertexShaderConstant(const f32* data, s32 startRegister, s32 constantAmount=1);
	virtual bool setPixelShaderConstant(const c8* name, const f32* floats, int count);
	virtual bool setPixelShaderConstant(const c8* name, const bool* bools, int count);
	virtual bool setPixelShaderConstant(const c8* name, const s32* ints, int count);
	virtual void setPixelShaderConstant(const f32* data, s32 startRegister, s32 constantAmount=1);
	virtual IVideoDriver* getVideoDriver();

	//! vertex and fragment; the shader of a fixed function stage is invalid
	SStage Stages[2];
	core::array<core::stringc> Samplers;
	//! texture layer each sampler reads
	core::array<s32> SamplerLayers;
	u32 FirstSampler;
	u32 StageSamplers[2];
	//! built in material which gives the states
	E_MATERIAL_TYPE BaseType;
	//! number in the pipeline keys
	u16 Id;

private:

	bool createStage(u32 stage, const SPrismaTranslation& translation);

	enum E_VALUE { EV_FLOAT = 0, EV_INT, EV_BOOL };
	bool setConstant(const c8* name, E_VALUE kind, const void* data, int count);

	CPrismaDriver* Driver;
	IShaderConstantSetCallBack* CallBack;
	bool Transparent;
	s32 UserData;
};

} // end namespace video
} // end namespace irr

#endif // _IRR_COMPILE_WITH_PRISMA_
#endif
