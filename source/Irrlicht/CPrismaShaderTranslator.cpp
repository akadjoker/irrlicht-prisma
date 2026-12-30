// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "CPrismaShaderTranslator.h"
#include "CPrismaShaderCompiler.h"
#include "os.h"
#include <stdio.h>
#include <stdlib.h>

namespace irr
{
namespace video
{

const c8* const PrismaShaderBlockNames[3] = { "irr_State", "irr_VertexUniforms", "irr_FragmentUniforms" };

namespace
{
	const u32 MaxSamplers = 8;

	// The built in names of GLSL 1.x are renamed by the preprocessor of glslang, which
	// leaves comments and longer identifiers alone. Vulkan GLSL has none of them.
	const c8* const CommonDefines =
		"#define gl_ModelViewProjectionMatrix irr_uMVP\n"
		"#define gl_ModelViewMatrix irr_uModelView\n"
		"#define gl_ProjectionMatrix irr_uProjection\n"
		"#define gl_NormalMatrix mat3(irr_uNormal)\n"
		"#define gl_TextureMatrix irr_uTexture\n"
		"#define gl_TexCoord irr_TexCoord\n"
		"#define gl_FogFragCoord irr_FogFragCoord\n"
		"#define texture2D irr_fn_texture\n"
		"#define texture2DProj irr_fn_textureProj\n"
		"#define texture2DLod irr_fn_textureLod\n"
		"#define texture2DProjLod irr_fn_textureProjLod\n"
		"#define texture2DLodARB irr_fn_textureLod\n"
		"#define texture2DGradARB irr_fn_textureGrad\n";

	const c8* const VertexDefines =
		"#define gl_Vertex vec4(irr_aPosition, 1.0)\n"
		"#define gl_Normal irr_aNormal\n"
		"#define gl_Color irr_aColor.bgra\n"
		"#define gl_SecondaryColor vec4(0.0, 0.0, 0.0, 1.0)\n"
		"#define gl_MultiTexCoord0 vec4(irr_aCoord0 * irr_uVertex.w, 0.0, 1.0)\n"
		"#define gl_MultiTexCoord1 vec4(irr_aCoord1 * irr_uVertex.x, 1.0)\n"
		"#define gl_MultiTexCoord2 vec4(irr_aCoord2 * irr_uVertex.y, 1.0)\n"
		"#define gl_MultiTexCoord3 vec4(0.0, 0.0, 0.0, 1.0)\n"
		"#define gl_MultiTexCoord4 vec4(0.0, 0.0, 0.0, 1.0)\n"
		"#define gl_MultiTexCoord5 vec4(0.0, 0.0, 0.0, 1.0)\n"
		"#define gl_MultiTexCoord6 vec4(0.0, 0.0, 0.0, 1.0)\n"
		"#define gl_MultiTexCoord7 vec4(0.0, 0.0, 0.0, 1.0)\n"
		"#define gl_FogCoord 0.0\n"
		"#define ftransform() (irr_uMVP * vec4(irr_aPosition, 1.0))\n"
		"#define gl_FrontColor irr_FrontColor\n"
		"#define gl_BackColor irr_BackColor\n"
		"#define gl_FrontSecondaryColor irr_FrontSecondaryColor\n"
		"#define gl_BackSecondaryColor irr_BackSecondaryColor\n"
		"#define gl_ClipVertex irr_ClipVertex\n";

	const c8* const FragmentDefines =
		"#define gl_Color irr_Color\n"
		"#define gl_SecondaryColor irr_SecondaryColor\n"
		"#define gl_FragColor irr_FragColor\n"
		"#define gl_FragData irr_FragData\n"
		"#define gl_FragCoord irr_FragCoord\n"
		"#define dFdy irr_dFdy\n";

	enum E_TOKEN
	{
		ET_NAME = 0,
		ET_NUMBER,
		ET_PUNCTUATION,
		ET_SPACE,
		ET_DIRECTIVE
	};

	struct SToken
	{
		E_TOKEN Type;
		core::stringc Text;
	};

	struct SDeclaration
	{
		//! interpolation and precision qualifiers
		core::stringc Qualifiers;
		core::stringc Type;
		core::stringc Name;
		//! "[n]" or empty
		core::stringc Array;
		s32 Location;
	};

	struct SStage
	{
		core::array<SToken> Tokens;
		u32 Version;
		//! tokens before which the uniform block goes
		u32 BlockPosition;
		core::array<SDeclaration> Uniforms;
		core::array<SDeclaration> Varyings;
		//! attributes of the application and outputs of a modern fragment shader
		core::array<SDeclaration> Attributes;
		core::array<SDeclaration> Outputs;
		//! names and values of the constants which are one integer
		core::array<core::stringc> Constants;
		core::array<core::stringc> Values;
	};

	bool isNameStart(c8 c)
	{
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
	}

	bool isDigit(c8 c)
	{
		return c >= '0' && c <= '9';
	}

	void tokenize(const core::stringc& source, core::array<SToken>& tokens)
	{
		const c8* p = source.c_str();
		bool lineStart = true;
		while (*p)
		{
			const c8* begin = p;
			SToken token;
			if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
			{
				token.Type = ET_SPACE;
				lineStart |= *p == '\n';
				++p;
			}
			else if (p[0] == '/' && p[1] == '/')
			{
				token.Type = ET_SPACE;
				while (*p && *p != '\n')
					++p;
			}
			else if (p[0] == '/' && p[1] == '*')
			{
				token.Type = ET_SPACE;
				p += 2;
				while (*p && !(p[0] == '*' && p[1] == '/'))
					++p;
				if (*p)
					p += 2;
			}
			else if (*p == '#' && lineStart)
			{
				token.Type = ET_DIRECTIVE;
				while (*p && *p != '\n')
					++p;
			}
			else
			{
				lineStart = false;
				if (isNameStart(*p))
				{
					token.Type = ET_NAME;
					while (isNameStart(*p) || isDigit(*p))
						++p;
				}
				else if (isDigit(*p) || (*p == '.' && isDigit(p[1])))
				{
					token.Type = ET_NUMBER;
					while (isNameStart(*p) || isDigit(*p) || *p == '.' ||
							((*p == '+' || *p == '-') && (p[-1] == 'e' || p[-1] == 'E')))
						++p;
				}
				else
				{
					token.Type = ET_PUNCTUATION;
					++p;
				}
			}
			token.Text = core::stringc(begin, (u32)(p - begin));
			tokens.push_back(token);
		}
	}

	//! index of the next token which is not space, or the number of tokens
	u32 next(const core::array<SToken>& tokens, u32 i)
	{
		++i;
		while (i < tokens.size() && (tokens[i].Type == ET_SPACE || tokens[i].Type == ET_DIRECTIVE))
			++i;
		return i;
	}

	bool is(const core::array<SToken>& tokens, u32 i, const c8* text)
	{
		return i < tokens.size() && tokens[i].Text == text;
	}

	//! i is an opening bracket, returns the index of the closing one
	u32 closing(const core::array<SToken>& tokens, u32 i)
	{
		s32 depth = 0;
		for (; i < tokens.size(); ++i)
		{
			const core::stringc& t = tokens[i].Text;
			if (t == "(" || t == "[" || t == "{")
				++depth;
			else if (t == ")" || t == "]" || t == "}")
			{
				if (!--depth)
					return i;
			}
		}
		return tokens.size();
	}

	core::stringc join(const core::array<SToken>& tokens, u32 from, u32 to)
	{
		core::stringc out;
		for (u32 i=from; i<=to && i<tokens.size(); ++i)
			if (tokens[i].Type != ET_DIRECTIVE)
				out += tokens[i].Text == "\n" ? core::stringc(" ") : tokens[i].Text;
		return out;
	}

	//! "[n]" of a varying has to be the same text in the block of both stages
	core::stringc arraySize(const SStage& stage, const core::array<SToken>& tokens, u32 open, u32 close)
	{
		const u32 name = next(tokens, open);
		for (u32 i=0; next(tokens, name) == close && i<stage.Constants.size(); ++i)
			if (stage.Constants[i] == tokens[name].Text)
				return core::stringc("[") + stage.Values[i] + core::stringc("]");
		return join(tokens, open, close);
	}

	//! empties the tokens but keeps the lines
	void erase(core::array<SToken>& tokens, u32 from, u32 to)
	{
		for (u32 i=from; i<=to && i<tokens.size(); ++i)
			if (tokens[i].Text != "\n")
			{
				tokens[i].Text = "";
				tokens[i].Type = ET_SPACE;
			}
	}

	bool isOneOf(const core::stringc& text, const c8* const* list)
	{
		for (; *list; ++list)
			if (text == *list)
				return true;
		return false;
	}

	//! names a newer GLSL has taken for itself
	void rename(SStage& stage)
	{
		static const c8* const reserved[] = { "sample", "patch", "buffer", "shared", "subroutine",
			"precise", "coherent", "restrict", "readonly", "writeonly", "smooth", "flat", 0 };

		core::array<SToken>& tokens = stage.Tokens;
		for (u32 i=0; i<tokens.size(); ++i)
		{
			if (tokens[i].Type != ET_NAME)
				continue;
			core::stringc& text = tokens[i].Text;
			const bool call = is(tokens, next(tokens, i), "(");
			if (text == "main" && call)
				text = "irr_userMain";
			else if (text == "texture" && (stage.Version < 130 || !call))
				text = "irr_user_texture";
			else if (stage.Version < 130 && isOneOf(text, reserved))
				text = core::stringc("irr_user_") + text;
			else if (text.find("irr_fn_") == 0)
				text = text.subString(7, text.size()-7);
		}
	}

	//! takes the global uniforms, attributes and varyings out of a stage
	bool parse(SStage& stage, bool vertex, core::stringc& log)
	{
		static const c8* const qualifiers[] = { "flat", "smooth", "noperspective", "centroid",
			"highp", "mediump", "lowp", 0 };

		core::array<SToken>& tokens = stage.Tokens;
		stage.BlockPosition = tokens.size();
		for (u32 start=next(tokens, u32(-1)); start<tokens.size(); )
		{
			u32 i = start;
			core::stringc storage;
			SDeclaration declaration;
			declaration.Location = -1;
			for (;;)
			{
				if (is(tokens, i, "layout") && is(tokens, next(tokens, i), "("))
				{
					const u32 open = next(tokens, i);
					const u32 close = closing(tokens, open);
					for (u32 j=next(tokens, open); j<close; j=next(tokens, j))
						if (tokens[j].Text == "location")
							declaration.Location = atoi(tokens[next(tokens, next(tokens, j))].Text.c_str());
					i = next(tokens, close);
				}
				else if (i < tokens.size() && isOneOf(tokens[i].Text, qualifiers))
				{
					declaration.Qualifiers += tokens[i].Text + core::stringc(" ");
					i = next(tokens, i);
				}
				else if (is(tokens, i, "invariant") || is(tokens, i, "const"))
					i = next(tokens, i);
				else if (is(tokens, i, "uniform") || is(tokens, i, "attribute") || is(tokens, i, "varying") ||
						is(tokens, i, "in") || is(tokens, i, "out"))
				{
					storage = tokens[i].Text;
					i = next(tokens, i);
				}
				else
					break;
			}

			// the end of the statement or of the function
			u32 end = i;
			bool function = false;
			bool body = false;
			bool assigned = false;
			while (end < tokens.size() && tokens[end].Text != ";")
			{
				const core::stringc& t = tokens[end].Text;
				if (t == "=")
					assigned = true;
				if (t == "(" && !assigned)
				{
					function = true;
					end = next(tokens, closing(tokens, end));
					body = is(tokens, end, "{");
					if (body)
						end = closing(tokens, end);
					break;
				}
				if (t == "(" || t == "[" || t == "{")
					end = closing(tokens, end);
				end = next(tokens, end);
			}

			if (is(tokens, start, "const") && is(tokens, i, "int"))
			{
				const u32 name = next(tokens, i);
				const u32 value = next(tokens, next(tokens, name));
				if (is(tokens, next(tokens, name), "=") && value < tokens.size() &&
						tokens[value].Type == ET_NUMBER && next(tokens, value) == end)
				{
					stage.Constants.push_back(tokens[name].Text);
					stage.Values.push_back(tokens[value].Text);
				}
			}

			// a prototype uses no uniform, and structs may still follow it
			if (body && stage.BlockPosition == tokens.size())
				stage.BlockPosition = start;

			const bool removes = storage.size() && !function && i < end && !is(tokens, i, "gl_Position");
			if (removes)
			{
				u32 removeFrom = start;
				if (is(tokens, i, "struct"))
				{
					u32 open = next(tokens, i);
					core::stringc name;
					if (!is(tokens, open, "{"))
					{
						name = tokens[open].Text;
						open = next(tokens, open);
					}
					if (!name.size())
					{
						log += "a uniform of a struct without a name is not supported\n";
						return false;
					}
					if (!is(tokens, open, "{"))
					{
						// struct Name name;
						declaration.Type = name;
						i = open;
					}
					else
					{
						// the struct stays where it was declared
						const u32 close = closing(tokens, open);
						erase(tokens, start, i-1);
						tokens[close].Text += ";";
						removeFrom = next(tokens, close);
						declaration.Type = name;
						i = removeFrom;
					}
				}
				else
				{
					declaration.Type = tokens[i].Text;
					i = next(tokens, i);
				}
				if (is(tokens, i, "{"))
				{
					log += "uniform and interface blocks are not supported\n";
					return false;
				}
				if (is(tokens, i, "["))
				{
					const u32 close = closing(tokens, i);
					declaration.Array = arraySize(stage, tokens, i, close);
					i = next(tokens, close);
				}
				const core::stringc typeArray = declaration.Array;
				while (i < end)
				{
					declaration.Name = tokens[i].Text;
					declaration.Array = typeArray;
					i = next(tokens, i);
					if (is(tokens, i, "["))
					{
						const u32 close = closing(tokens, i);
						declaration.Array = arraySize(stage, tokens, i, close);
						i = next(tokens, close);
					}
					if (is(tokens, i, "="))
					{
						os::Printer::log("GLSL: the initial value of a uniform is not set", declaration.Name.c_str(), ELL_WARNING);
						while (i < end && !is(tokens, i, ","))
						{
							if (is(tokens, i, "(") || is(tokens, i, "{"))
								i = closing(tokens, i);
							i = next(tokens, i);
						}
					}
					if (is(tokens, i, ","))
						i = next(tokens, i);

					if (declaration.Name.find("irr_") != 0 || declaration.Name.find("irr_user_") == 0)
					{
						if (storage == "uniform")
							stage.Uniforms.push_back(declaration);
						else if (storage == "varying" || storage == (vertex ? "out" : "in"))
							stage.Varyings.push_back(declaration);
						else if (vertex)
							stage.Attributes.push_back(declaration);
						else
							stage.Outputs.push_back(declaration);
					}
				}
				erase(tokens, removeFrom, end);
			}
			start = next(tokens, end);
		}
		return true;
	}

	//! times the name stands in the stage, member names left out
	u32 countUses(const core::array<SToken>& tokens, const core::stringc& name)
	{
		u32 count = 0;
		for (u32 i=0, last=u32(-1); i<tokens.size(); ++i)
		{
			if (tokens[i].Type == ET_SPACE || tokens[i].Type == ET_DIRECTIVE)
				continue;
			if (tokens[i].Text == name && (last == u32(-1) || tokens[last].Text != "."))
				++count;
			last = i;
		}
		return count;
	}

	void replaceName(core::array<SToken>& tokens, const core::stringc& name, const core::stringc& with)
	{
		for (u32 i=0, last=u32(-1); i<tokens.size(); ++i)
		{
			if (tokens[i].Type == ET_SPACE || tokens[i].Type == ET_DIRECTIVE)
				continue;
			if (tokens[i].Text == name && (last == u32(-1) || tokens[last].Text != "."))
				tokens[i].Text = with;
			last = i;
		}
	}

	bool isSampler(const core::stringc& type)
	{
		return type.find("sampler") == 0 || type.find("isampler") == 0 || type.find("usampler") == 0;
	}

	core::stringc declare(const SDeclaration& d)
	{
		core::stringc out = d.Qualifiers;
		out += d.Type;
		out += " ";
		out += d.Name;
		out += d.Array;
		return out;
	}

	core::stringc blockHead(u32 binding, const c8* name, bool vulkan)
	{
		c8 text[128];
		snprintf(text, sizeof(text), "layout(std140, %sbinding = %u) uniform %s\n{\n",
			vulkan ? "set = 0, " : "", binding, name);
		return text;
	}

	core::stringc assemble(const SStage& stage, bool vertex, bool vulkan, bool linked,
		const core::array<SDeclaration>& varyings, u32 samplerMask)
	{
		core::stringc out = vulkan ? "#version 450\n" : "#version 460\n";

		out += blockHead(EPSB_STATE, PrismaShaderBlockNames[0], vulkan);
		out += "mat4 irr_uMVP;\nmat4 irr_uModelView;\nmat4 irr_uProjection;\nmat4 irr_uNormal;\n"
			"mat4 irr_uTexture[4];\nvec4 irr_uTarget;\nvec4 irr_uVertex;\n};\n";

		if (vertex)
			out += "layout(location = 0) in vec3 irr_aPosition;\n"
				"layout(location = 1) in vec3 irr_aNormal;\n"
				"layout(location = 2) in vec4 irr_aColor;\n"
				"layout(location = 3) in vec2 irr_aCoord0;\n"
				"layout(location = 4) in vec3 irr_aCoord1;\n"
				// not read: the tangent is gl_MultiTexCoord1 of the slot before
				"layout(location = 5) in vec3 irr_aTangent;\n"
				"layout(location = 6) in vec3 irr_aCoord2;\n";

		// the same block in both stages, and in irr3d when a stage is the fixed function one
		out += "layout(location = 0) ";
		out += vertex ? "out" : "in";
		out += " irr_Varyings\n{\nvec4 irr_FrontColor;\nflat vec4 irr_FlatColor;\n"
			"vec4 irr_FrontSecondaryColor;\nfloat irr_FogFragCoord;\nvec4 irr_TexCoord[8];\n";
		if (linked)
			for (u32 i=0; i<varyings.size(); ++i)
				out += declare(varyings[i]) + core::stringc(";\n");
		out += "};\n";
		if (!linked)
		{
			const core::array<SDeclaration>& own = stage.Varyings;
			for (u32 i=0; i<own.size(); ++i)
				out += own[i].Type + core::stringc(" ") + own[i].Name + own[i].Array + core::stringc(";\n");
		}

		const bool fragColor = countUses(stage.Tokens, "irr_FragColor") != 0;
		const bool fragData = countUses(stage.Tokens, "irr_FragData") != 0;
		if (vertex)
		{
			out += "vec4 irr_BackColor;\nvec4 irr_BackSecondaryColor;\nvec4 irr_ClipVertex;\n";
			for (u32 i=0; i<stage.Attributes.size(); ++i)
			{
				const SDeclaration& a = stage.Attributes[i];
				out += declare(a);
				if (!a.Array.size())
				{
					out += core::stringc(" = ") + a.Type;
					out += a.Type == "vec4" ? "(0.0, 0.0, 0.0, 1.0)" : "(0)";
				}
				out += ";\n";
			}
		}
		else
		{
			if (fragColor || fragData)
				out += "layout(location = 0) out vec4 irr_FragData[4];\n";
			for (u32 i=0; i<stage.Outputs.size(); ++i)
			{
				c8 text[32];
				snprintf(text, sizeof(text), "layout(location = %d) out ",
					stage.Outputs[i].Location >= 0 ? stage.Outputs[i].Location : (s32)i);
				out += core::stringc(text) + declare(stage.Outputs[i]) + core::stringc(";\n");
			}
			out += "vec4 irr_Color;\nvec4 irr_SecondaryColor;\nvec4 irr_FragCoord;\nvec4 irr_FragColor;\n"
				"#define irr_dFdy(v) (irr_uTarget.x * dFdy(v))\n";
		}

		for (u32 i=0; i<MaxSamplers; ++i)
			if (samplerMask & (1u << i))
			{
				c8 text[96];
				if (vulkan)
					snprintf(text, sizeof(text), "layout(set = 1, binding = %u) uniform sampler2D irr_s%u;\n", i, i);
				else
					snprintf(text, sizeof(text), "layout(binding = %u) uniform sampler2D irr_s%u;\n", i, i);
				out += text;
			}

		core::stringc block;
		for (u32 i=0; i<stage.Uniforms.size(); ++i)
			if (!isSampler(stage.Uniforms[i].Type))
				block += declare(stage.Uniforms[i]) + core::stringc(";\n");

		out += "#line 1\n";
		u32 line = 1;
		for (u32 i=0; i<=stage.Tokens.size(); ++i)
		{
			if (i == stage.BlockPosition && block.size())
			{
				out += "\n";
				out += blockHead(vertex ? EPSB_VERTEX : EPSB_FRAGMENT,
					PrismaShaderBlockNames[vertex ? 1 : 2], vulkan);
				c8 text[32];
				snprintf(text, sizeof(text), "};\n#line %u\n", line);
				out += block + text;
			}
			if (i == stage.Tokens.size())
				break;
			const SToken& token = stage.Tokens[i];
			if (token.Type == ET_DIRECTIVE && (token.Text.find("version") >= 0 ||
					token.Text.find("extension") >= 0 || token.Text.find("line") >= 0))
				continue;
			out += token.Text;
			if (token.Text == "\n")
				++line;
		}

		out += "\nvoid main()\n{\n";
		if (vertex)
		{
			out += "irr_FrontColor = vec4(1.0);\n"
				"irr_FrontSecondaryColor = vec4(0.0, 0.0, 0.0, 1.0);\n"
				"irr_FogFragCoord = 0.0;\n"
				"for (int irr_i = 0; irr_i < 8; ++irr_i)\n\tirr_TexCoord[irr_i] = vec4(0.0, 0.0, 0.0, 1.0);\n"
				"irr_userMain();\n"
				// the colour clamping of OpenGL
				"irr_FrontColor = clamp(irr_FrontColor, 0.0, 1.0);\n"
				"irr_FrontSecondaryColor = clamp(irr_FrontSecondaryColor, 0.0, 1.0);\n"
				"irr_FlatColor = irr_FrontColor;\n"
				"gl_Position.y *= irr_uTarget.x;\n"
				"gl_PointSize = irr_uTarget.w;\n";
		}
		else
		{
			out += "irr_Color = irr_uVertex.z != 0.0 ? irr_FlatColor : irr_FrontColor;\n"
				"irr_SecondaryColor = irr_FrontSecondaryColor;\n"
				// gl_FragCoord counts from the bottom of the picture
				"irr_FragCoord = gl_FragCoord;\n"
				"if (irr_uTarget.x < 0.0)\n\tirr_FragCoord.y = irr_uTarget.y - gl_FragCoord.y;\n"
				"irr_userMain();\n";
			if (fragColor && !fragData)
				out += "for (int irr_i = 0; irr_i < 4; ++irr_i)\n\tirr_FragData[irr_i] = irr_FragColor;\n";
			// glAlphaFunc(GL_GREATER), which OpenGL applies to shaders too
			core::stringc alpha;
			if (fragColor || fragData)
				alpha = "irr_FragData[0].a";
			else
				for (u32 i=0; i<stage.Outputs.size(); ++i)
					if (stage.Outputs[i].Type == "vec4" && stage.Outputs[i].Location <= 0 && !stage.Outputs[i].Array.size())
					{
						alpha = stage.Outputs[i].Name + ".a";
						break;
					}
			if (alpha.size())
				out += core::stringc("if (irr_uTarget.z >= 0.0 && ") + alpha + core::stringc(" <= irr_uTarget.z)\n\tdiscard;\n");
		}
		out += "}\n";
		return out;
	}
}


bool translateGLSL(const c8* vertex, const c8* fragment, SPrismaTranslation& out, core::stringc& log)
{
	const c8* sources[2] = { vertex, fragment };
	SStage stages[2];

	for (u32 s=0; s<2; ++s)
	{
		out.StageSamplers[s] = 0;
		if (!sources[s])
			continue;

		core::stringc preamble = CommonDefines;
		preamble += s ? FragmentDefines : VertexDefines;
		core::stringc expanded;
		if (!preprocessGLSL(s == 0, preamble.c_str(), sources[s], expanded, log))
			return false;

		tokenize(expanded, stages[s].Tokens);
		stages[s].Version = 110;
		for (u32 i=0; i<stages[s].Tokens.size(); ++i)
		{
			const SToken& token = stages[s].Tokens[i];
			const s32 at = token.Type == ET_DIRECTIVE ? token.Text.find("version") : -1;
			if (at >= 0)
				stages[s].Version = (u32)atoi(token.Text.c_str() + at + 7);
		}
		rename(stages[s]);
		if (!parse(stages[s], s == 0, log))
			return false;
	}

	// a varying is one thing for both stages
	core::array<SDeclaration> varyings = stages[0].Varyings;
	const bool linked = vertex && fragment;
	for (u32 i=0; linked && i<stages[1].Varyings.size(); ++i)
	{
		const SDeclaration& d = stages[1].Varyings[i];
		u32 j = 0;
		while (j < varyings.size() && !(varyings[j].Name == d.Name))
			++j;
		if (j == varyings.size())
		{
			os::Printer::log("GLSL: the vertex shader does not declare a varying", d.Name.c_str(), ELL_WARNING);
			varyings.push_back(d);
		}
		else if (!(varyings[j].Type == d.Type) || !(varyings[j].Array == d.Array))
		{
			log += core::stringc("varying ") + d.Name + " has another type in the vertex shader\n";
			return false;
		}
	}

	// samplers of both stages share their numbers, by name
	out.FirstSampler = fragment ? 0 : 2;
	out.Samplers.clear();
	for (u32 s=0; s<2; ++s)
	{
		for (u32 i=0; i<stages[s].Uniforms.size(); ++i)
		{
			const SDeclaration& d = stages[s].Uniforms[i];
			if (!isSampler(d.Type) || !countUses(stages[s].Tokens, d.Name))
				continue;
			if (!(d.Type == "sampler2D") || d.Array.size())
			{
				log += core::stringc("only single sampler2D uniforms are supported, not ") + d.Type + " " + d.Name + "\n";
				return false;
			}
			u32 j = 0;
			while (j < out.Samplers.size() && !(out.Samplers[j] == d.Name))
				++j;
			if (j == out.Samplers.size())
			{
				if (out.FirstSampler + j >= MaxSamplers)
				{
					log += "too many samplers\n";
					return false;
				}
				out.Samplers.push_back(d.Name);
			}
			const u32 slot = out.FirstSampler + j;
			c8 text[16];
			snprintf(text, sizeof(text), "irr_s%u", slot);
			replaceName(stages[s].Tokens, d.Name, text);
			out.StageSamplers[s] |= 1u << slot;
		}
	}

	for (u32 s=0; s<2; ++s)
	{
		if (!sources[s])
			continue;
		out.Vulkan[s] = assemble(stages[s], s == 0, true, linked, varyings, out.StageSamplers[s]);
		out.OpenGL[s] = assemble(stages[s], s == 0, false, linked, varyings, out.StageSamplers[s]);
	}
	// the names of the application
	for (u32 i=0; i<out.Samplers.size(); ++i)
		if (out.Samplers[i].find("irr_user_") == 0)
			out.Samplers[i] = out.Samplers[i].subString(9, out.Samplers[i].size()-9);
	return true;
}

} // end namespace video
} // end namespace irr

#endif // _IRR_COMPILE_WITH_PRISMA_
