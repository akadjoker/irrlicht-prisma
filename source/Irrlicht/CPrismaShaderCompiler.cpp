// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

// the only file which sees glslang and the standard library

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "CPrismaShaderCompiler.h"

#include <string>
#include <vector>
#include "glslang/Public/ShaderLang.h"
#include "glslang/Public/ResourceLimits.h"
#include "glslang/Include/Types.h"
#include "SPIRV/GlslangToSpv.h"

namespace irr
{
namespace video
{

namespace
{
	//! kept for the life of the process
	void initialize()
	{
		static const bool done = glslang::InitializeProcess();
		(void)done;
	}

	void appendLog(core::stringc& log, glslang::TShader& shader)
	{
		log += shader.getInfoLog();
	}
}


bool preprocessGLSL(bool vertex, const c8* preamble, const c8* source, core::stringc& out, core::stringc& log)
{
	initialize();
	glslang::TShader shader(vertex ? EShLangVertex : EShLangFragment);
	shader.setStrings(&source, 1);
	shader.setPreamble(preamble);
	glslang::TShader::ForbidIncluder includer;
	std::string text;
	if (!shader.preprocess(GetDefaultResources(), 110, ENoProfile, false, false,
			EShMsgOnlyPreprocessor, &text, includer))
	{
		appendLog(log, shader);
		return false;
	}
	out = text.c_str();
	return true;
}


bool compileGLSL(bool vertex, const c8* source, core::array<u32>& spirv, const c8* blockName,
	core::array<SPrismaUniform>& uniforms, u32& blockSize, core::stringc& log)
{
	initialize();
	const EShLanguage stage = vertex ? EShLangVertex : EShLangFragment;
	const EShMessages messages = (EShMessages)(EShMsgSpvRules | EShMsgVulkanRules);

	glslang::TShader shader(stage);
	shader.setStrings(&source, 1);
	shader.setEnvInput(glslang::EShSourceGlsl, stage, glslang::EShClientVulkan, 100);
	shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
	shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_3);
	if (!shader.parse(GetDefaultResources(), 450, false, messages))
	{
		appendLog(log, shader);
		return false;
	}

	glslang::TProgram program;
	program.addShader(&shader);
	if (!program.link(messages) || !program.buildReflection())
	{
		log += program.getInfoLog();
		return false;
	}

	int block = -1;
	blockSize = 0;
	for (int i=0; i<program.getNumUniformBlocks(); ++i)
		if (program.getUniformBlock(i).name == blockName)
		{
			block = i;
			// std140 rounds a block up, which OpenGL checks
			blockSize = ((u32)program.getUniformBlock(i).size + 15) & ~15u;
		}
	uniforms.clear();
	for (int i=0; block >= 0 && i<program.getNumUniformVariables(); ++i)
	{
		const glslang::TObjectReflection& object = program.getUniform(i);
		if (object.index != block || object.offset < 0)
			continue;
		std::string name = object.name;
		SPrismaUniform uniform;
		uniform.Array = object.getType()->isArray();
		if (name.size() > 3 && name.compare(name.size()-3, 3, "[0]") == 0)
			name.resize(name.size()-3);
		uniform.Name = name.c_str();
		uniform.Type = (u32)object.glDefineType;
		uniform.Size = uniform.Array && object.size > 0 ? (u32)object.size : 1;
		uniform.Offset = (u32)object.offset;
		uniforms.push_back(uniform);
	}

	std::vector<unsigned int> words;
	glslang::GlslangToSpv(*program.getIntermediate(stage), words);
	spirv.set_used((u32)words.size());
	for (u32 i=0; i<spirv.size(); ++i)
		spirv[i] = words[i];
	return !words.empty();
}

} // end namespace video
} // end namespace irr

#endif // _IRR_COMPILE_WITH_PRISMA_
