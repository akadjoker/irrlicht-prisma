// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "CPrismaDriver.h"
#include "CPrismaTexture.h"
#include "CPrismaShaderMaterial.h"
#include "CColorConverter.h"
#include "os.h"
#include "IMaterialRenderer.h"
#include "IMesh.h"
#include "ISceneNode.h"
#include "platform.h"
#include "prisma/rhi/ShaderBlob.h"

#include "irr3d.vert.h"
#include "irr3d.frag.h"
#include "irr3d_fixed.vert.h"
#include "irr3d_fixed.frag.h"
#include "irr2d.vert.h"
#include "irr2d.frag.h"
#include "shadow.vert.h"
#include "shadow.frag.h"
#include "present.vert.h"
#include "present.frag.h"

namespace irr
{
namespace video
{

namespace
{
	void prismaLog(const char* message)
	{
		os::Printer::log("prisma", message, ELL_WARNING);
	}

	prisma::AddressMode toAddressMode(u8 clamp)
	{
		switch (clamp)
		{
		case ETC_CLAMP:
		case ETC_CLAMP_TO_EDGE:
			return prisma::AddressMode::ClampToEdge;
		case ETC_MIRROR:
			return prisma::AddressMode::MirroredRepeat;
		default:
			return prisma::AddressMode::Repeat;
		}
	}

	bool sameViewport(const prisma::Viewport& a, const prisma::Viewport& b)
	{
		return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
	}

	bool sameRect(const prisma::Rect& a, const prisma::Rect& b)
	{
		return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
	}

	//! clips an image drawn at targetPos, as the 2d calls of the OpenGL driver do
	bool clipImage(core::position2d<s32>& targetPos, core::position2d<s32>& sourcePos,
		core::dimension2d<s32>& sourceSize, const core::rect<s32>* clipRect,
		const core::dimension2d<u32>& renderTargetSize)
	{
		if (clipRect)
		{
			if (targetPos.X < clipRect->UpperLeftCorner.X)
			{
				sourceSize.Width += targetPos.X - clipRect->UpperLeftCorner.X;
				if (sourceSize.Width <= 0)
					return false;

				sourcePos.X -= targetPos.X - clipRect->UpperLeftCorner.X;
				targetPos.X = clipRect->UpperLeftCorner.X;
			}

			if (targetPos.X + sourceSize.Width > clipRect->LowerRightCorner.X)
			{
				sourceSize.Width -= (targetPos.X + sourceSize.Width) - clipRect->LowerRightCorner.X;
				if (sourceSize.Width <= 0)
					return false;
			}

			if (targetPos.Y < clipRect->UpperLeftCorner.Y)
			{
				sourceSize.Height += targetPos.Y - clipRect->UpperLeftCorner.Y;
				if (sourceSize.Height <= 0)
					return false;

				sourcePos.Y -= targetPos.Y - clipRect->UpperLeftCorner.Y;
				targetPos.Y = clipRect->UpperLeftCorner.Y;
			}

			if (targetPos.Y + sourceSize.Height > clipRect->LowerRightCorner.Y)
			{
				sourceSize.Height -= (targetPos.Y + sourceSize.Height) - clipRect->LowerRightCorner.Y;
				if (sourceSize.Height <= 0)
					return false;
			}
		}

		if (targetPos.X<0)
		{
			sourceSize.Width += targetPos.X;
			if (sourceSize.Width <= 0)
				return false;

			sourcePos.X -= targetPos.X;
			targetPos.X = 0;
		}

		if (targetPos.X + sourceSize.Width > (s32)renderTargetSize.Width)
		{
			sourceSize.Width -= (targetPos.X + sourceSize.Width) - renderTargetSize.Width;
			if (sourceSize.Width <= 0)
				return false;
		}

		if (targetPos.Y<0)
		{
			sourceSize.Height += targetPos.Y;
			if (sourceSize.Height <= 0)
				return false;

			sourcePos.Y -= targetPos.Y;
			targetPos.Y = 0;
		}

		if (targetPos.Y + sourceSize.Height > (s32)renderTargetSize.Height)
		{
			sourceSize.Height -= (targetPos.Y + sourceSize.Height) - renderTargetSize.Height;
			if (sourceSize.Height <= 0)
				return false;
		}
		return true;
	}

	//! the built in materials are drawn by the driver, a renderer only says if it is transparent
	class CPrismaMaterialRenderer : public IMaterialRenderer
	{
	public:
		CPrismaMaterialRenderer(bool transparent) : Transparent(transparent) {}

		virtual bool isTransparent() const { return Transparent; }

	private:
		bool Transparent;
	};

	//! FLAG_ and material type constants of irr3d.glsl
	enum E_SHADER_FLAG
	{
		ESF_LIGHTING = 1,
		ESF_NORMALIZE = 2,
		ESF_FOG = 4,
		ESF_PIXEL_FOG = 8,
		ESF_RANGE_FOG = 16,
		ESF_FLAT = 32,
		ESF_POINT_SPRITE = 64,
		ESF_NO_TEXCOORDS = 128,
		ESF_ATTENUATE_POINTS = 256,
		ESF_FLIP_SPRITE = 512
	};

	prisma::BlendFactor toBlendFactor(E_BLEND_FACTOR factor)
	{
		switch (factor)
		{
		case EBF_ZERO: return prisma::BlendFactor::Zero;
		case EBF_ONE: return prisma::BlendFactor::One;
		case EBF_DST_COLOR: return prisma::BlendFactor::DstColor;
		case EBF_ONE_MINUS_DST_COLOR: return prisma::BlendFactor::OneMinusDstColor;
		case EBF_SRC_COLOR: return prisma::BlendFactor::SrcColor;
		case EBF_ONE_MINUS_SRC_COLOR: return prisma::BlendFactor::OneMinusSrcColor;
		case EBF_SRC_ALPHA: return prisma::BlendFactor::SrcAlpha;
		case EBF_ONE_MINUS_SRC_ALPHA: return prisma::BlendFactor::OneMinusSrcAlpha;
		case EBF_DST_ALPHA: return prisma::BlendFactor::DstAlpha;
		case EBF_ONE_MINUS_DST_ALPHA: return prisma::BlendFactor::OneMinusDstAlpha;
		case EBF_SRC_ALPHA_SATURATE: return prisma::BlendFactor::SrcAlphaSaturate;
		}
		return prisma::BlendFactor::One;
	}

	prisma::BlendOp toBlendOp(E_BLEND_OPERATION operation)
	{
		switch (operation)
		{
		case EBO_SUBTRACT: return prisma::BlendOp::Subtract;
		case EBO_REVSUBTRACT: return prisma::BlendOp::ReverseSubtract;
		case EBO_MIN:
		case EBO_MIN_FACTOR:
		case EBO_MIN_ALPHA: return prisma::BlendOp::Min;
		case EBO_MAX:
		case EBO_MAX_FACTOR:
		case EBO_MAX_ALPHA: return prisma::BlendOp::Max;
		default: return prisma::BlendOp::Add;
		}
	}

	prisma::CompareOp toCompareOp(u8 func)
	{
		switch (func)
		{
		case ECFN_EQUAL: return prisma::CompareOp::Equal;
		case ECFN_LESS: return prisma::CompareOp::Less;
		case ECFN_NOTEQUAL: return prisma::CompareOp::NotEqual;
		case ECFN_GREATEREQUAL: return prisma::CompareOp::GreaterEqual;
		case ECFN_GREATER: return prisma::CompareOp::Greater;
		case ECFN_ALWAYS: return prisma::CompareOp::Always;
		default: return prisma::CompareOp::LessEqual;
		}
	}

	u8 toColorMask(u8 mask)
	{
		return ((mask & ECP_RED) ? prisma::kColorRed : 0) | ((mask & ECP_GREEN) ? prisma::kColorGreen : 0) |
			((mask & ECP_BLUE) ? prisma::kColorBlue : 0) | ((mask & ECP_ALPHA) ? prisma::kColorAlpha : 0);
	}

	void toFloats(const SColorf& color, f32* out)
	{
		out[0] = color.r;
		out[1] = color.g;
		out[2] = color.b;
		out[3] = color.a;
	}

	void toFloats(const core::vector3df& v, f32 w, f32* out)
	{
		out[0] = v.X;
		out[1] = v.Y;
		out[2] = v.Z;
		out[3] = w;
	}

	S3DVertex vertex2D(s32 x, s32 y, SColor color, f32 u=0.f, f32 v=0.f)
	{
		return S3DVertex((f32)x, (f32)y, 0.f, 0.f, 0.f, 0.f, color, u, v);
	}
}


CPrismaDriver::CPrismaDriver(const SIrrlichtCreationParameters& params, io::IFileSystem* io,
		const core::dimension2d<u32>& screenSize)
	: CNullDriver(io, screenSize), Params(params), Prisma(0), QueryDrawn(false),
	ResetMaterial(true), ActiveShader(0),
	VertexCapacity(0), IndexCapacity(0), UniformCapacity(0),
	PendingClearColor(true), PendingClearDepth(true), PendingClearStencil(true),
	ClearColor(255,0,0,0), FrameOpen(false), PassSerial(1), FrameCount(0),
	AmbientLight(0.f,0.f,0.f,0.f), LightsChanged(true), LightsSerial(0), LightsOffset(0),
	Stats(false), StatFrames(0), StatDraws(0), StatFlushes(0), StatBytes(0.0), StatStart(0.0)
{
	#ifdef _DEBUG
	setDebugName("CPrismaDriver");
	#endif

	for (u32 i=0; i<MaxLights; ++i)
		LightUsed[i] = false;

	DriverAttributes->setAttribute("MaxLights", (s32)MaxLights);
	DriverAttributes->setAttribute("MaxMultipleRenderTargets", (s32)MaxTargets);

	// one per E_MATERIAL_TYPE, in its order
	for (u32 i=0; i<=EMT_ONETEXTURE_BLEND; ++i)
	{
		const bool transparent = i == EMT_TRANSPARENT_ADD_COLOR || i == EMT_TRANSPARENT_ALPHA_CHANNEL ||
			i == EMT_TRANSPARENT_VERTEX_ALPHA || i == EMT_TRANSPARENT_REFLECTION_2_LAYER ||
			i == EMT_NORMAL_MAP_TRANSPARENT_ADD_COLOR || i == EMT_NORMAL_MAP_TRANSPARENT_VERTEX_ALPHA ||
			i == EMT_PARALLAX_MAP_TRANSPARENT_ADD_COLOR || i == EMT_PARALLAX_MAP_TRANSPARENT_VERTEX_ALPHA ||
			i == EMT_ONETEXTURE_BLEND;
		addAndDropMaterialRenderer(new CPrismaMaterialRenderer(transparent));
	}
}


CPrismaDriver::~CPrismaDriver()
{
	Commands.clear();
	if (Prisma)
	{
		removeAllOcclusionQueries();
		removeAllHardwareBuffers();
	}
	releaseTargets();
	deleteAllTextures();

	if (!Prisma)
		return;

	if (Stats && StatFrames > 1)
	{
		const u32 frames = StatFrames - 1;
		c8 text[256];
		snprintf(text, sizeof(text), "%u frames, %.2f ms, %.1f draws, %.1f flushes, %.0f bytes uploaded per frame",
			frames, (time_seconds() - StatStart) * 1000.0 / frames, (f64)StatDraws / frames,
			(f64)StatFlushes / frames, StatBytes / frames);
		os::Printer::log("Frame cost", text, ELL_INFORMATION);
	}

	if (FrameOpen)
	{
		Prisma->endFrame();
		Prisma->present();
	}

	destroyBackBuffer();
	for (core::map<SPipelineKey, prisma::PipelineHandle>::Iterator it = Pipelines.getIterator(); !it.atEnd(); it++)
		Prisma->destroy(it->getValue());
	for (core::map<u32, prisma::SamplerHandle>::Iterator it = Samplers.getIterator(); !it.atEnd(); it++)
		Prisma->destroy(it->getValue());
	if (PresentPipeline.valid())
		Prisma->destroy(PresentPipeline);
	for (u32 i=0; i<ShaderMaterials.size(); ++i)
	{
		ShaderMaterials[i]->release();
		ShaderMaterials[i]->drop();
	}
	const prisma::ShaderHandle shaders[] = { VertexShader3D, FragmentShader3D, VertexShader2D,
		FragmentShader2D, ShadowVertexShader, ShadowFragmentShader, PresentVertexShader, PresentFragmentShader,
		FixedVertexShader, FixedFragmentShader };
	for (u32 i=0; i<10; ++i)
		if (shaders[i].valid())
			Prisma->destroy(shaders[i]);
	const prisma::BufferHandle buffers[] = { VertexBuffer, IndexBuffer, UniformBuffer };
	for (u32 i=0; i<3; ++i)
		if (buffers[i].valid())
			Prisma->destroy(buffers[i]);
	if (White.valid())
		Prisma->destroy(White);
	if (Black.valid())
		Prisma->destroy(Black);

	prisma::destroyDriver(Prisma);
}


bool CPrismaDriver::initDriver(const prisma::DriverDesc& desc)
{
	prisma::DriverDesc withLog = desc;
	withLog.log = prismaLog;
	prisma::DriverError error = prisma::DriverError::None;
	Prisma = prisma::createDriver(withLog, &error);
	if (!Prisma)
	{
		os::Printer::log("Could not create the prisma driver", prisma::driverErrorText(error), ELL_ERROR);
		return false;
	}

	Stats = getenv("IRR_STATS") != 0;
	Name = desc.type == prisma::DriverType::OpenGL ? L"prisma OpenGL" : L"prisma Vulkan";
	printVersion();
	os::Printer::log(Prisma->caps().deviceName, ELL_INFORMATION);

	DriverAttributes->setAttribute("MaxTextureSize", (s32)Prisma->caps().maxTextureSize);

	return createResources();
}


bool CPrismaDriver::createResources()
{
	const prisma::Caps& caps = Prisma->caps();
	VertexShader3D = Prisma->createShader(prisma::shaderDesc(irr3d_vert, caps));
	FragmentShader3D = Prisma->createShader(prisma::shaderDesc(irr3d_frag, caps));
	if (!VertexShader3D.valid() || !FragmentShader3D.valid())
		return false;
	FixedVertexShader = Prisma->createShader(prisma::shaderDesc(irr3d_fixed_vert, caps));
	FixedFragmentShader = Prisma->createShader(prisma::shaderDesc(irr3d_fixed_frag, caps));
	if (!FixedVertexShader.valid() || !FixedFragmentShader.valid())
		return false;
	VertexShader2D = Prisma->createShader(prisma::shaderDesc(irr2d_vert, caps));
	FragmentShader2D = Prisma->createShader(prisma::shaderDesc(irr2d_frag, caps));
	ShadowVertexShader = Prisma->createShader(prisma::shaderDesc(shadow_vert, caps));
	ShadowFragmentShader = Prisma->createShader(prisma::shaderDesc(shadow_frag, caps));
	PresentVertexShader = Prisma->createShader(prisma::shaderDesc(present_vert, caps));
	PresentFragmentShader = Prisma->createShader(prisma::shaderDesc(present_frag, caps));
	if (!VertexShader2D.valid() || !FragmentShader2D.valid() ||
			!ShadowVertexShader.valid() || !ShadowFragmentShader.valid() ||
			!PresentVertexShader.valid() || !PresentFragmentShader.valid())
		return false;

	prisma::PipelineDesc present;
	present.vertexShader = PresentVertexShader;
	present.fragmentShader = PresentFragmentShader;
	present.textures[0] = { "uTexture", 0 };
	present.textureCount = 1;
	PresentPipeline = Prisma->createPipeline(present);

	const u32 white = 0xffffffff;
	prisma::TextureDesc desc;
	desc.width = 1;
	desc.height = 1;
	desc.data = &white;
	White = Prisma->createTexture(desc);

	const u32 black = 0xff000000;
	desc.data = &black;
	Black = Prisma->createTexture(desc);

	return PresentPipeline.valid() && White.valid() && Black.valid();
}


void CPrismaDriver::destroyBackBuffer()
{
	if (BackBuffer.valid())
		Prisma->destroy(BackBuffer);
	if (DepthBuffer.valid())
		Prisma->destroy(DepthBuffer);
	BackBuffer = prisma::TextureHandle();
	DepthBuffer = prisma::TextureHandle();
	BackBufferSize = core::dimension2d<u32>(0,0);
}


bool CPrismaDriver::ensureBackBuffer()
{
	if (BackBuffer.valid() && BackBufferSize == ScreenSize)
		return true;
	destroyBackBuffer();
	if (!ScreenSize.Width || !ScreenSize.Height)
		return false;

	prisma::TextureDesc desc;
	desc.width = ScreenSize.Width;
	desc.height = ScreenSize.Height;
	desc.usage = prisma::kTextureRenderTarget | prisma::kTextureSampled;
	desc.debugName = "back buffer";
	BackBuffer = Prisma->createTexture(desc);
	desc.format = prisma::TextureFormat::Depth24Stencil8;
	desc.usage = prisma::kTextureRenderTarget;
	desc.debugName = "depth buffer";
	DepthBuffer = Prisma->createTexture(desc);
	BackBufferSize = ScreenSize;
	PendingClearColor = PendingClearDepth = PendingClearStencil = true;
	return BackBuffer.valid() && DepthBuffer.valid();
}


void CPrismaDriver::ensureFrame()
{
	if (FrameOpen)
		return;
	Prisma->beginFrame();
	FrameOpen = true;
}


bool CPrismaDriver::beginScene(bool backBuffer, bool zBuffer, SColor color,
		const SExposedVideoData& videoData, core::rect<s32>* sourceRect)
{
	CNullDriver::beginScene(backBuffer, zBuffer, color, videoData, sourceRect);

	if (Commands.size())
		flush();
	ensureFrame();
	if (backBuffer)
	{
		PendingClearColor = true;
		ClearColor = color;
	}
	if (zBuffer)
		PendingClearDepth = true;
	return !Prisma->deviceLost();
}


bool CPrismaDriver::endScene()
{
	flush();
	// reads the occlusion queries and drops unused hardware buffers
	CNullDriver::endScene();
	ensureFrame();
	if (ensureBackBuffer())
	{
		// a back buffer made just now still has to be cleared
		flush();
		prisma::RenderPassDesc pass;
		pass.colorLoad = prisma::LoadOp::DontCare;
		Prisma->beginRenderPass(pass);
		Prisma->bindPipeline(PresentPipeline);
		Prisma->bindTexture(0, BackBuffer, getSampler(0));
		Prisma->draw(3, 0);
		Prisma->endRenderPass();
	}
	Prisma->endFrame();
	Prisma->present();
	FrameOpen = false;
	++FrameCount;
	// the first frame loads and is left out
	if (Stats && !StatFrames++)
	{
		StatDraws = StatFlushes = 0;
		StatBytes = 0.0;
		StatStart = time_seconds();
	}
	return !Prisma->deviceLost();
}


u8* CPrismaDriver::append(core::array<u8>& array, u32 size, u32 alignment, u32& offset)
{
	offset = (array.size() + alignment - 1) / alignment * alignment;
	const u32 needed = offset + size;
	if (needed > array.allocated_size())
		array.reallocate(core::max_(needed, array.allocated_size()*2, 4096u));
	array.set_used(needed);
	return array.pointer() + offset;
}


bool CPrismaDriver::updateStream(prisma::BufferHandle& buffer, u32& capacity, prisma::BufferUsage usage,
		const void* data, u32 size)
{
	if (size > capacity)
	{
		if (buffer.valid())
			Prisma->destroy(buffer);
		capacity = core::max_(size, capacity*2, 65536u);
		prisma::BufferDesc desc;
		desc.usage = usage;
		desc.size = capacity;
		desc.update = prisma::BufferUpdate::Stream;
		desc.indexFormat = prisma::IndexFormat::UInt32;
		buffer = Prisma->createBuffer(desc);
		if (!buffer.valid())
		{
			capacity = 0;
			return false;
		}
	}
	Prisma->updateBuffer(buffer, 0, data, size);
	StatBytes += size;
	return true;
}


void CPrismaDriver::flush()
{
	if (!Commands.size() && !PendingClearColor && !PendingClearDepth)
		return;

	ensureFrame();
	bool ready = Targets.size() || ensureBackBuffer();
	if (ready && Commands.size())
		ready = (!Vertices.size() || updateStream(VertexBuffer, VertexCapacity, prisma::BufferUsage::Vertex, Vertices.const_pointer(), Vertices.size())) &&
			(!Indices.size() || updateStream(IndexBuffer, IndexCapacity, prisma::BufferUsage::Index, Indices.const_pointer(), Indices.size())) &&
			updateStream(UniformBuffer, UniformCapacity, prisma::BufferUsage::Uniform, Uniforms.const_pointer(), Uniforms.size());

	if (ready)
	{
		prisma::RenderPassDesc pass;
		bool freshDepth = false;
		if (Targets.size())
		{
			pass.colorCount = Targets.size();
			for (u32 i=0; i<Targets.size(); ++i)
				pass.colors[i].texture = Targets[i]->getHandle();
			pass.depth.texture = Targets[0]->getDepthBuffer();
			for (u32 i=0; i<DepthBuffers.size(); ++i)
				if (DepthBuffers[i].Handle == pass.depth.texture)
				{
					freshDepth = DepthBuffers[i].Fresh;
					DepthBuffers[i].Fresh = false;
				}
		}
		else
		{
			pass.colorCount = 1;
			pass.colors[0].texture = BackBuffer;
			pass.depth.texture = DepthBuffer;
		}
		pass.colorLoad = PendingClearColor ? prisma::LoadOp::Clear : prisma::LoadOp::Load;
		pass.depthLoad = (PendingClearDepth || freshDepth) ? prisma::LoadOp::Clear : prisma::LoadOp::Load;
		pass.stencilLoad = (PendingClearStencil || freshDepth) ? prisma::LoadOp::Clear : prisma::LoadOp::Load;
		pass.clearColor[0] = ClearColor.getRed() / 255.f;
		pass.clearColor[1] = ClearColor.getGreen() / 255.f;
		pass.clearColor[2] = ClearColor.getBlue() / 255.f;
		pass.clearColor[3] = ClearColor.getAlpha() / 255.f;
		Prisma->beginRenderPass(pass);
		prisma::QueryHandle query;
		for (u32 i=0; i<Commands.size(); ++i)
		{
			const SCommand& command = Commands[i];
			if (!(command.Query == query))
			{
				if (query.valid())
					Prisma->endQuery(query);
				query = command.Query;
				if (query.valid())
					Prisma->beginQuery(query);
			}
			Prisma->setViewport(command.Viewport);
			Prisma->setScissor(command.Scissor);
			Prisma->bindPipeline(command.Pipeline);
			Prisma->bindVertexBuffer(0, command.VertexBuffer.valid() ? command.VertexBuffer : VertexBuffer, command.VertexOffset);
			Prisma->bindIndexBuffer(command.IndexBuffer.valid() ? command.IndexBuffer : IndexBuffer);
			if (command.User)
			{
				if (command.BlockMask & 1)
					Prisma->bindUniformBuffer(0, UniformBuffer, command.UniformOffset, sizeof(SUniforms3D));
				if (command.BlockMask & 2)
					Prisma->bindUniformBuffer(1, UniformBuffer, command.LightOffset, sizeof(SLightUniforms));
				Prisma->bindUniformBuffer(EPSB_STATE, UniformBuffer, command.StateOffset, sizeof(SPrismaShaderState));
				for (u32 i=0; i<2; ++i)
					if (command.BlockSize[i])
						Prisma->bindUniformBuffer(EPSB_VERTEX+i, UniformBuffer, command.BlockOffset[i], command.BlockSize[i]);
				for (u32 unit=0; unit<MaxSamplers; ++unit)
					if (command.TextureMask & (1u << unit))
						Prisma->bindTexture(unit, command.Textures[unit], command.Samplers[unit]);
			}
			else
			{
				Prisma->bindUniformBuffer(0, UniformBuffer, command.UniformOffset,
					command.Is3D ? sizeof(SUniforms3D) : sizeof(SDrawUniforms));
				if (command.Is3D)
					Prisma->bindUniformBuffer(1, UniformBuffer, command.LightOffset, sizeof(SLightUniforms));
				for (u32 unit=0; unit<(command.Is3D ? Units : 1); ++unit)
					Prisma->bindTexture(unit, command.Textures[unit], command.Samplers[unit]);
			}
			Prisma->drawIndexed(command.IndexCount, command.FirstIndex);
		}
		if (query.valid())
			Prisma->endQuery(query);
		StatDraws += Commands.size();
		++StatFlushes;
		Prisma->endRenderPass();
		PendingClearColor = PendingClearDepth = PendingClearStencil = false;
	}

	Commands.set_used(0);
	Vertices.set_used(0);
	Indices.set_used(0);
	Uniforms.set_used(0);
	++PassSerial;
}


void CPrismaDriver::syncTexture(const CPrismaTexture* texture)
{
	// a target may also have nothing but a clear to do
	if (isTarget(texture) || (texture->RecordedSerial == PassSerial && Commands.size()))
		flush();
}


void CPrismaDriver::releaseTexture(CPrismaTexture* texture)
{
	if (texture->RecordedSerial == PassSerial && Commands.size())
		flush();
	Prisma->destroy(texture->getHandle());
}


void CPrismaDriver::setVSync(bool enabled)
{
	Prisma->setVSync(enabled);
}


const CPrismaTexture* CPrismaDriver::ownTexture(const video::ITexture* texture) const
{
	if (!texture)
		return 0;
	if (texture->getDriverType() != getDriverType())
	{
		os::Printer::log("Fatal Error: Tried to set a texture not owned by this driver.", ELL_ERROR);
		return 0;
	}
	return static_cast<const CPrismaTexture*>(texture);
}


prisma::PipelineHandle CPrismaDriver::getPipeline(const SPipelineKey& key)
{
	core::map<SPipelineKey, prisma::PipelineHandle>::Node* node = Pipelines.find(key);
	if (node)
		return node->getValue();

	const CPrismaShaderMaterial* user = key.Shader == ES_USER ? ShaderMaterials[key.User-1] : 0;
	// attributes and textures of the built in 3d shader
	const bool is3D = key.Shader == ES_3D || user;

	prisma::PipelineDesc desc;
	if (user)
	{
		desc.vertexShader = user->Stages[0].Shader.valid() ? user->Stages[0].Shader : FixedVertexShader;
		desc.fragmentShader = user->Stages[1].Shader.valid() ? user->Stages[1].Shader : FixedFragmentShader;
	}
	else
	{
		desc.vertexShader = key.Shader == ES_3D ? VertexShader3D : (key.Shader == ES_2D ? VertexShader2D : ShadowVertexShader);
		desc.fragmentShader = key.Shader == ES_3D ? FragmentShader3D : (key.Shader == ES_2D ? FragmentShader2D : ShadowFragmentShader);
	}
	desc.topology = (prisma::Topology)key.Topology;

	// the three vertex types begin like S3DVertex
	struct SAttribute
	{
		u32 Location;
		prisma::VertexFormat Format;
		u32 Offset;
	};
	const E_VERTEX_TYPE vType = (E_VERTEX_TYPE)key.VertexType;
	// what a type does not have is read from the start of the vertex and not used
	const u32 coord1 = vType == EVT_STANDARD ? 28 : 36;
	const u32 tangent = vType == EVT_TANGENTS ? 36 : 0;
	const u32 binormal = vType == EVT_TANGENTS ? 48 : 0;
	const SAttribute attributes3D[] =
	{
		{ 0, prisma::VertexFormat::Float3, 0 },
		{ 1, prisma::VertexFormat::Float3, 12 },
		{ 2, prisma::VertexFormat::UByte4Norm, 24 },
		{ 3, prisma::VertexFormat::Float2, 28 },
		{ 4, prisma::VertexFormat::Float2, coord1 },
		{ 5, prisma::VertexFormat::Float3, tangent },
		{ 6, prisma::VertexFormat::Float3, binormal }
	};
	const SAttribute attributes2D[] =
	{
		{ 0, prisma::VertexFormat::Float3, 0 },
		{ 2, prisma::VertexFormat::UByte4Norm, 24 },
		{ 3, prisma::VertexFormat::Float2, 28 }
	};
	const SAttribute* attributes = is3D ? attributes3D : attributes2D;
	// a shadow volume is positions alone
	desc.attributeCount = is3D ? 7 : (key.Shader == ES_2D ? 3 : 1);
	for (u32 i=0; i<desc.attributeCount; ++i)
	{
		desc.attributes[i].location = attributes[i].Location;
		desc.attributes[i].format = attributes[i].Format;
		desc.attributes[i].offset = attributes[i].Offset;
	}
	// gl_MultiTexCoord1 of a shader is the whole tangent
	if (user && vType == EVT_TANGENTS)
	{
		desc.attributes[4].format = prisma::VertexFormat::Float3;
		desc.attributes[4].offset = 36;
	}
	desc.vertexBuffers[0].stride = key.Shader == ES_SHADOW ? sizeof(core::vector3df) : getVertexPitchFromType(vType);
	desc.vertexBufferCount = 1;

	desc.targets.window = false;
	desc.targets.colorCount = key.ColorCount;
	for (u32 i=0; i<key.ColorCount; ++i)
		desc.targets.colors[i] = (prisma::TextureFormat)key.ColorFormat[i];
	desc.targets.depth = prisma::TextureFormat::Depth24Stencil8;

	desc.uniformBlocks[0] = { "Draw", 0 };
	desc.uniformBlockCount = 1;
	if (user)
	{
		const bool fixedVertex = !user->Stages[0].Shader.valid();
		const bool fixedFragment = !user->Stages[1].Shader.valid();
		desc.uniformBlockCount = 0;
		if (fixedVertex || fixedFragment)
			desc.uniformBlocks[desc.uniformBlockCount++] = { "Draw", 0 };
		if (fixedVertex)
			desc.uniformBlocks[desc.uniformBlockCount++] = { "Lights", 1 };
		desc.uniformBlocks[desc.uniformBlockCount++] = { PrismaShaderBlockNames[0], EPSB_STATE };
		for (u32 i=0; i<2; ++i)
			if (user->Stages[i].Data.size())
				desc.uniformBlocks[desc.uniformBlockCount++] = { PrismaShaderBlockNames[1+i], EPSB_VERTEX+i };

		static const c8* const names[MaxSamplers] = { "irr_s0", "irr_s1", "irr_s2", "irr_s3", "irr_s4", "irr_s5", "irr_s6", "irr_s7" };
		if (fixedFragment)
		{
			desc.textures[desc.textureCount++] = { "uTexture0", 0 };
			desc.textures[desc.textureCount++] = { "uTexture1", 1 };
		}
		for (u32 i=0; i<MaxSamplers; ++i)
			if ((user->StageSamplers[0] | user->StageSamplers[1]) & (1u << i))
				desc.textures[desc.textureCount++] = { names[i], i };
	}
	else if (key.Shader != ES_SHADOW)
	{
		desc.textures[0] = { key.Shader == ES_3D ? "uTexture0" : "uTexture", 0 };
		desc.textureCount = 1;
	}
	if (key.Shader == ES_3D)
	{
		desc.uniformBlocks[1] = { "Lights", 1 };
		desc.uniformBlockCount = 2;
		desc.textures[1] = { "uTexture1", 1 };
		desc.textureCount = 2;
	}

	desc.depthTest = key.DepthTest != 0;
	desc.depthWrite = key.DepthWrite != 0;
	desc.depthCompare = toCompareOp(key.DepthFunc);
	desc.cullMode = (prisma::CullMode)key.Cull;
	// glFrontFace(GL_CW)
	desc.frontFace = key.Flipped ? prisma::FrontFace::CounterClockwise : prisma::FrontFace::Clockwise;
	desc.depthClamp = key.DepthClamp != 0;
	if (key.Stencil != ESM_NONE)
	{
		desc.stencilTest = true;
		prisma::StencilFace& front = desc.stencilFront;
		prisma::StencilFace& back = desc.stencilBack;
		switch (key.Stencil)
		{
		case ESM_ZPASS:
			front.passOp = prisma::StencilOp::IncrementWrap;
			back.passOp = prisma::StencilOp::DecrementWrap;
			break;
		case ESM_ZFAIL:
			front.depthFailOp = prisma::StencilOp::DecrementWrap;
			back.depthFailOp = prisma::StencilOp::IncrementWrap;
			break;
		default:
			// where the reference 0 differs from the buffer
			front.compare = prisma::CompareOp::NotEqual;
			front.passOp = key.Stencil == ESM_SHADOW_ZERO ? prisma::StencilOp::Zero : prisma::StencilOp::Keep;
			back = front;
			break;
		}
	}
	desc.blend = key.Blend != 0;
	desc.srcColor = desc.srcAlpha = toBlendFactor((E_BLEND_FACTOR)key.SrcBlend);
	desc.dstColor = desc.dstAlpha = toBlendFactor((E_BLEND_FACTOR)key.DstBlend);
	desc.colorBlendOp = desc.alphaBlendOp = toBlendOp((E_BLEND_OPERATION)key.BlendOp);
	desc.colorMask = key.ColorMask;
	desc.wireframe = key.Wireframe != 0;
	desc.depthBiasConstant = key.BiasConstant;
	desc.depthBiasSlope = key.BiasSlope;

	const prisma::PipelineHandle handle = Prisma->createPipeline(desc);
	Pipelines.insert(key, handle);
	return handle;
}


//! sampler of a 2d draw; 0 is the nearest and clamped one of the copy to the window
prisma::SamplerHandle CPrismaDriver::getSampler(const CPrismaTexture* texture)
{
	prisma::SamplerDesc desc;
	desc.minFilter = desc.magFilter = prisma::Filter::Nearest;
	desc.mipFilter = prisma::MipFilter::None;
	desc.addressU = desc.addressV = desc.addressW = prisma::AddressMode::ClampToEdge;

	if (texture)
	{
		const SMaterialLayer& layer = (OverrideMaterial2DEnabled ? OverrideMaterial2D : InitMaterial2D).TextureLayer[0];
		const bool useMipMaps = OverrideMaterial2DEnabled && OverrideMaterial2D.UseMipMaps && texture->hasMipMaps();
		desc.addressU = toAddressMode(OverrideMaterial2DEnabled ? layer.TextureWrapU : (u8)ETC_REPEAT);
		desc.addressV = toAddressMode(OverrideMaterial2DEnabled ? layer.TextureWrapV : (u8)ETC_REPEAT);
		if (OverrideMaterial2DEnabled)
		{
			const bool linear = layer.BilinearFilter || layer.TrilinearFilter;
			desc.magFilter = linear ? prisma::Filter::Linear : prisma::Filter::Nearest;
			desc.minFilter = desc.magFilter;
			if (useMipMaps)
			{
				desc.mipFilter = layer.TrilinearFilter ? prisma::MipFilter::Linear : prisma::MipFilter::Nearest;
				desc.minFilter = (layer.TrilinearFilter || layer.BilinearFilter) ? prisma::Filter::Linear : prisma::Filter::Nearest;
			}
			if (layer.AnisotropicFilter > 1)
				desc.maxAnisotropy = core::min_((f32)layer.AnisotropicFilter, Prisma->caps().maxAnisotropy);
		}
	}

	return createSampler(desc);
}


//! the filters of a texture layer of the current material, as the OpenGL driver sets them
prisma::SamplerHandle CPrismaDriver::getLayerSampler(u32 unit, const CPrismaTexture* texture)
{
	const SMaterialLayer& layer = Material.TextureLayer[unit];
	const bool linear = layer.BilinearFilter || layer.TrilinearFilter;

	prisma::SamplerDesc desc;
	desc.addressU = toAddressMode(layer.TextureWrapU);
	desc.addressV = toAddressMode(layer.TextureWrapV);
	desc.addressW = prisma::AddressMode::ClampToEdge;
	desc.magFilter = linear ? prisma::Filter::Linear : prisma::Filter::Nearest;
	desc.minFilter = desc.magFilter;
	desc.mipFilter = prisma::MipFilter::None;
	if (texture && Material.UseMipMaps && texture->hasMipMaps())
		desc.mipFilter = layer.TrilinearFilter ? prisma::MipFilter::Linear : prisma::MipFilter::Nearest;
	if (layer.AnisotropicFilter > 1)
		desc.maxAnisotropy = core::min_((f32)layer.AnisotropicFilter, Prisma->caps().maxAnisotropy);
	return createSampler(desc);
}


prisma::SamplerHandle CPrismaDriver::createSampler(const prisma::SamplerDesc& desc)
{
	const u32 key = (u32)desc.minFilter | ((u32)desc.magFilter << 1) | ((u32)desc.mipFilter << 2) |
		((u32)desc.addressU << 4) | ((u32)desc.addressV << 6) | ((u32)desc.maxAnisotropy << 8);
	core::map<u32, prisma::SamplerHandle>::Node* node = Samplers.find(key);
	if (node)
		return node->getValue();
	const prisma::SamplerHandle handle = Prisma->createSampler(desc);
	Samplers.insert(key, handle);
	return handle;
}


void CPrismaDriver::record(const void* vertices, u32 vertexCount, E_VERTEX_TYPE vType,
		const u32* indices, u32 indexCount, prisma::Topology topology, const SState2D& state)
{
	if (!vertexCount || !indexCount)
		return;
	const core::dimension2d<u32>& size = getCurrentRenderTargetSize();
	if (!size.Width || !size.Height)
		return;

	if (state.Texture && isTarget(state.Texture))
		return;

	const bool textureAlpha = state.TextureAlpha && state.Texture;
	E_ALPHA_SOURCE source = EAS_MODULATE_BOTH;
	if (state.Texture && textureAlpha != state.ColorAlpha)
		source = textureAlpha ? EAS_TEXTURE_ONLY : (state.ColorAlpha ? EAS_COLOR_ONLY : EAS_MODULATE_BOTH);
	const bool blend = textureAlpha || state.ColorAlpha;

	unsetMaterialRenderer();

	SPipelineKey key;
	memset(&key, 0, sizeof(key));
	setTargetKey(key);
	key.VertexType = (u8)vType;
	key.Topology = (u8)topology;
	key.Blend = blend ? 1 : 0;
	key.SrcBlend = EBF_SRC_ALPHA;
	key.DstBlend = EBF_ONE_MINUS_SRC_ALPHA;
	key.BlendOp = EBO_ADD;
	key.ColorMask = toColorMask(OverrideMaterial2DEnabled ? OverrideMaterial2D.ColorMask : (u8)ECP_ALL);

	// pixels from the top left to clip space, moved by 0.375 as the OpenGL driver does
	SDrawUniforms uniforms;
	core::matrix4 projection(core::matrix4::EM4CONST_NOTHING);
	projection.buildProjectionMatrixOrthoLH(f32(size.Width), f32(-(s32)size.Height), -1.0f, 1.0f);
	projection.setTranslation(core::vector3df(-1,1,0));
	core::matrix4 shift;
	shift.setTranslation(core::vector3df(0.375f, 0.375f, 0.f));
	const core::matrix4 transform = projection * shift;
	memcpy(uniforms.Transform, transform.pointer(), sizeof(uniforms.Transform));
	flipForTarget(uniforms.Transform);
	uniforms.Params[0] = (f32)source;
	uniforms.Params[1] = blend ? 1.f : 0.f;
	uniforms.Params[2] = core::max_(1.f, OverrideMaterial2DEnabled ? OverrideMaterial2D.Thickness : 1.f);
	uniforms.Params[3] = 0.f;

	SCommand command;
	command.Pipeline = getPipeline(key);
	command.Textures[0] = state.Texture ? state.Texture->getHandle() : White;
	command.Samplers[0] = getSampler(state.Texture);
	command.Topology = topology;
	command.Stride = getVertexPitchFromType(vType);
	setArea(command, state.Scissor);

	if (state.Texture)
		state.Texture->RecordedSerial = PassSerial;

	submit(command, &uniforms, sizeof(uniforms), vertices, vertexCount, indices, indexCount);
}


void CPrismaDriver::setArea(SCommand& command, const core::rect<s32>* scissor) const
{
	const core::dimension2d<u32>& size = getCurrentRenderTargetSize();
	command.Viewport.x = (f32)ViewPort.UpperLeftCorner.X;
	command.Viewport.y = (f32)ViewPort.UpperLeftCorner.Y;
	command.Viewport.width = (f32)ViewPort.getWidth();
	command.Viewport.height = (f32)ViewPort.getHeight();
	command.Scissor.width = size.Width;
	command.Scissor.height = size.Height;
	if (scissor)
	{
		command.Scissor.x = scissor->UpperLeftCorner.X;
		command.Scissor.y = scissor->UpperLeftCorner.Y;
		command.Scissor.width = (u32)core::max_(0, scissor->getWidth());
		command.Scissor.height = (u32)core::max_(0, scissor->getHeight());
	}

	if (Targets.size())
	{
		// prisma counts rows from the other end than the upside down picture
		command.Viewport.y = (f32)size.Height - command.Viewport.y - command.Viewport.height;
		command.Scissor.y = (s32)size.Height - command.Scissor.y - (s32)command.Scissor.height;
	}
}


void CPrismaDriver::submit(SCommand& command, const void* uniforms, u32 uniformSize,
		const void* vertices, u32 vertexCount, const u32* indices, u32 indexCount)
{
	const u32 alignment = core::max_(Prisma->caps().uniformBufferOffsetAlignment, 16u);
	SCommand* last = Commands.size() ? &Commands[Commands.size()-1] : 0;
	if (last && last->Is3D == command.Is3D &&
			memcmp(Uniforms.const_pointer() + last->UniformOffset, uniforms, uniformSize) == 0)
		command.UniformOffset = last->UniformOffset;
	else
		memcpy(append(Uniforms, uniformSize, alignment, command.UniformOffset), uniforms, uniformSize);

	command.Query = CurrentQuery;
	QueryDrawn |= CurrentQuery.valid();

	// a command with buffers of its own comes complete
	if (!vertices)
	{
		Commands.push_back(command);
		return;
	}

	const u32 vertexBytes = vertexCount * command.Stride;
	memcpy(append(Vertices, vertexBytes, 4, command.VertexOffset), vertices, vertexBytes);

	// draws with the same state become one
	const prisma::Topology topology = command.Topology;
	const bool list = topology == prisma::Topology::Triangles || topology == prisma::Topology::Lines ||
		topology == prisma::Topology::Points;
	const bool merge = list && last && !last->VertexBuffer.valid() && !last->IndexBuffer.valid() &&
		last->Pipeline == command.Pipeline && last->Textures[0] == command.Textures[0] &&
		last->Samplers[0] == command.Samplers[0] && last->Textures[1] == command.Textures[1] &&
		last->Samplers[1] == command.Samplers[1] && last->UniformOffset == command.UniformOffset &&
		last->LightOffset == command.LightOffset && last->Query == command.Query &&
		sameShaderState(*last, command) &&
		sameViewport(last->Viewport, command.Viewport) && sameRect(last->Scissor, command.Scissor) &&
		(command.VertexOffset - last->VertexOffset) % command.Stride == 0;
	const u32 base = merge ? (command.VertexOffset - last->VertexOffset) / command.Stride : 0;

	u32 indexOffset;
	u32* target = reinterpret_cast<u32*>(append(Indices, indexCount*sizeof(u32), sizeof(u32), indexOffset));
	for (u32 i=0; i<indexCount; ++i)
		target[i] = base + indices[i];

	if (merge)
		last->IndexCount += indexCount;
	else
	{
		command.FirstIndex = indexOffset / sizeof(u32);
		command.IndexCount = indexCount;
		Commands.push_back(command);
	}
}


//! corners clockwise from the upper left one
void CPrismaDriver::recordQuad(const S3DVertex* corners, const SState2D& state)
{
	static const u32 indices[6] = { 0, 1, 2, 0, 2, 3 };
	record(corners, 4, EVT_STANDARD, indices, 6, prisma::Topology::Triangles, state);
}


void CPrismaDriver::draw2DImage(const video::ITexture* texture,
				const core::position2d<s32>& pos,
				const core::rect<s32>& sourceRect,
				const core::rect<s32>* clipRect, SColor color,
				bool useAlphaChannelOfTexture)
{
	if (!texture || !sourceRect.isValid())
		return;

	core::position2d<s32> targetPos(pos);
	core::position2d<s32> sourcePos(sourceRect.UpperLeftCorner);
	// This needs to be signed as it may go negative.
	core::dimension2d<s32> sourceSize(sourceRect.getSize());
	if (!clipImage(targetPos, sourcePos, sourceSize, clipRect, getCurrentRenderTargetSize()))
		return;

	const core::dimension2d<u32>& ss = texture->getOriginalSize();
	const f32 invW = 1.f / static_cast<f32>(ss.Width);
	const f32 invH = 1.f / static_cast<f32>(ss.Height);
	const core::rect<f32> tcoords(
			sourcePos.X * invW,
			sourcePos.Y * invH,
			(sourcePos.X + sourceSize.Width) * invW,
			(sourcePos.Y + sourceSize.Height) * invH);

	const core::rect<s32> poss(targetPos, sourceSize);

	SState2D state;
	state.Texture = ownTexture(texture);
	if (!state.Texture)
		return;
	state.ColorAlpha = color.getAlpha() < 255;
	state.TextureAlpha = useAlphaChannelOfTexture;
	Material.setTexture(0, const_cast<video::ITexture*>(texture));

	const S3DVertex corners[4] =
	{
		vertex2D(poss.UpperLeftCorner.X, poss.UpperLeftCorner.Y, color, tcoords.UpperLeftCorner.X, tcoords.UpperLeftCorner.Y),
		vertex2D(poss.LowerRightCorner.X, poss.UpperLeftCorner.Y, color, tcoords.LowerRightCorner.X, tcoords.UpperLeftCorner.Y),
		vertex2D(poss.LowerRightCorner.X, poss.LowerRightCorner.Y, color, tcoords.LowerRightCorner.X, tcoords.LowerRightCorner.Y),
		vertex2D(poss.UpperLeftCorner.X, poss.LowerRightCorner.Y, color, tcoords.UpperLeftCorner.X, tcoords.LowerRightCorner.Y)
	};
	recordQuad(corners, state);
}


void CPrismaDriver::draw2DImage(const video::ITexture* texture, const core::rect<s32>& destRect,
		const core::rect<s32>& sourceRect, const core::rect<s32>* clipRect,
		const video::SColor* const colors, bool useAlphaChannelOfTexture)
{
	if (!texture || (clipRect && !clipRect->isValid()))
		return;

	const core::dimension2d<u32>& ss = texture->getOriginalSize();
	const f32 invW = 1.f / static_cast<f32>(ss.Width);
	const f32 invH = 1.f / static_cast<f32>(ss.Height);
	const core::rect<f32> tcoords(
			sourceRect.UpperLeftCorner.X * invW,
			sourceRect.UpperLeftCorner.Y * invH,
			sourceRect.LowerRightCorner.X * invW,
			sourceRect.LowerRightCorner.Y *invH);

	const video::SColor white[4] = { 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF };
	const video::SColor* const useColor = colors ? colors : white;

	SState2D state;
	state.Texture = ownTexture(texture);
	if (!state.Texture)
		return;
	state.ColorAlpha = useColor[0].getAlpha()<255 || useColor[1].getAlpha()<255 ||
			useColor[2].getAlpha()<255 || useColor[3].getAlpha()<255;
	state.TextureAlpha = useAlphaChannelOfTexture;
	state.Scissor = clipRect;
	Material.setTexture(0, const_cast<video::ITexture*>(texture));

	const S3DVertex corners[4] =
	{
		vertex2D(destRect.UpperLeftCorner.X, destRect.UpperLeftCorner.Y, useColor[0], tcoords.UpperLeftCorner.X, tcoords.UpperLeftCorner.Y),
		vertex2D(destRect.LowerRightCorner.X, destRect.UpperLeftCorner.Y, useColor[3], tcoords.LowerRightCorner.X, tcoords.UpperLeftCorner.Y),
		vertex2D(destRect.LowerRightCorner.X, destRect.LowerRightCorner.Y, useColor[2], tcoords.LowerRightCorner.X, tcoords.LowerRightCorner.Y),
		vertex2D(destRect.UpperLeftCorner.X, destRect.LowerRightCorner.Y, useColor[1], tcoords.UpperLeftCorner.X, tcoords.LowerRightCorner.Y)
	};
	recordQuad(corners, state);
}


void CPrismaDriver::draw2DRectangle(SColor color, const core::rect<s32>& position,
		const core::rect<s32>* clip)
{
	draw2DRectangle(position, color, color, color, color, clip);
}


void CPrismaDriver::draw2DRectangle(const core::rect<s32>& position,
			SColor colorLeftUp, SColor colorRightUp, SColor colorLeftDown, SColor colorRightDown,
			const core::rect<s32>* clip)
{
	core::rect<s32> pos = position;

	if (clip)
		pos.clipAgainst(*clip);

	if (!pos.isValid())
		return;

	SState2D state;
	state.ColorAlpha = colorLeftUp.getAlpha() < 255 || colorRightUp.getAlpha() < 255 ||
		colorLeftDown.getAlpha() < 255 || colorRightDown.getAlpha() < 255;

	const S3DVertex corners[4] =
	{
		vertex2D(pos.UpperLeftCorner.X, pos.UpperLeftCorner.Y, colorLeftUp),
		vertex2D(pos.LowerRightCorner.X, pos.UpperLeftCorner.Y, colorRightUp),
		vertex2D(pos.LowerRightCorner.X, pos.LowerRightCorner.Y, colorRightDown),
		vertex2D(pos.UpperLeftCorner.X, pos.LowerRightCorner.Y, colorLeftDown)
	};
	recordQuad(corners, state);
}


void CPrismaDriver::draw2DLine(const core::position2d<s32>& start,
				const core::position2d<s32>& end, SColor color)
{
	if (start==end)
	{
		drawPixel(start.X, start.Y, color);
		return;
	}

	SState2D state;
	state.ColorAlpha = color.getAlpha() < 255;

	S3DVertex points[2] = { vertex2D(start.X, start.Y, color), vertex2D(end.X, end.Y, color) };
	if (start.X > end.X)
		points[0].Pos.X += 0.5f;
	if (start.Y > end.Y)
		points[0].Pos.Y += 0.5f;
	if (end.X > points[0].Pos.X)
		points[1].Pos.X += 0.5f;
	if (end.Y > points[0].Pos.Y)
		points[1].Pos.Y += 0.5f;

	static const u32 indices[2] = { 0, 1 };
	record(points, 2, EVT_STANDARD, indices, 2, prisma::Topology::Lines, state);
}


void CPrismaDriver::drawPixel(u32 x, u32 y, const SColor &color)
{
	const core::dimension2d<u32>& renderTargetSize = getCurrentRenderTargetSize();
	if (x > (u32)renderTargetSize.Width || y > (u32)renderTargetSize.Height)
		return;

	SState2D state;
	state.ColorAlpha = color.getAlpha() < 255;

	const S3DVertex point = vertex2D(x, y, color);
	const u32 index = 0;
	record(&point, 1, EVT_STANDARD, &index, 1, prisma::Topology::Points, state);
}


void CPrismaDriver::convertIndices(u32 vertexCount, const void* indexList, u32 primitiveCount,
		scene::E_PRIMITIVE_TYPE pType, E_INDEX_TYPE iType, prisma::Topology& topology)
{
	const u16* indices16 = static_cast<const u16*>(indexList);
	const u32* indices32 = static_cast<const u32*>(indexList);
	#define IRR_INDEX(i) (iType == EIT_16BIT ? (u32)indices16[i] : indices32[i])

	core::array<u32>& out = IndexScratch;
	out.set_used(0);
	topology = prisma::Topology::Triangles;

	switch (pType)
	{
	case scene::EPT_POINTS:
	case scene::EPT_POINT_SPRITES:
		topology = prisma::Topology::Points;
		for (u32 i=0; i<primitiveCount && i<vertexCount; ++i)
			out.push_back(i);
		break;
	case scene::EPT_LINE_STRIP:
		topology = prisma::Topology::LineStrip;
		for (u32 i=0; i<primitiveCount+1; ++i)
			out.push_back(IRR_INDEX(i));
		break;
	case scene::EPT_LINE_LOOP:
		topology = prisma::Topology::LineStrip;
		for (u32 i=0; i<primitiveCount; ++i)
			out.push_back(IRR_INDEX(i));
		out.push_back(IRR_INDEX(0));
		break;
	case scene::EPT_LINES:
		topology = prisma::Topology::Lines;
		for (u32 i=0; i<primitiveCount*2; ++i)
			out.push_back(IRR_INDEX(i));
		break;
	case scene::EPT_TRIANGLE_STRIP:
		topology = prisma::Topology::TriangleStrip;
		for (u32 i=0; i<primitiveCount+2; ++i)
			out.push_back(IRR_INDEX(i));
		break;
	case scene::EPT_QUAD_STRIP:
		topology = prisma::Topology::TriangleStrip;
		for (u32 i=0; i<primitiveCount*2+2; ++i)
			out.push_back(IRR_INDEX(i));
		break;
	case scene::EPT_TRIANGLES:
		for (u32 i=0; i<primitiveCount*3; ++i)
			out.push_back(IRR_INDEX(i));
		break;
	case scene::EPT_QUADS:
		for (u32 i=0; i<primitiveCount; ++i)
		{
			static const u32 corner[6] = { 0, 1, 2, 0, 2, 3 };
			for (u32 j=0; j<6; ++j)
				out.push_back(IRR_INDEX(i*4 + corner[j]));
		}
		break;
	case scene::EPT_TRIANGLE_FAN:
	case scene::EPT_POLYGON:
		{
			const u32 count = pType == scene::EPT_POLYGON ? primitiveCount : primitiveCount+2;
			for (u32 i=2; i<count; ++i)
			{
				// flat shading takes the first vertex: that of the polygon, the second of a fan
				const bool fan = pType == scene::EPT_TRIANGLE_FAN;
				out.push_back(IRR_INDEX(fan ? i-1 : 0));
				out.push_back(IRR_INDEX(fan ? i : i-1));
				out.push_back(IRR_INDEX(fan ? 0 : i));
			}
		}
		break;
	}
	#undef IRR_INDEX
}


void CPrismaDriver::draw2DVertexPrimitiveList(const void* vertices, u32 vertexCount,
		const void* indexList, u32 primitiveCount,
		E_VERTEX_TYPE vType, scene::E_PRIMITIVE_TYPE pType, E_INDEX_TYPE iType)
{
	if (!primitiveCount || !vertexCount || !vertices)
		return;

	if (!checkPrimitiveCount(primitiveCount))
		return;

	CNullDriver::draw2DVertexPrimitiveList(vertices, vertexCount, indexList, primitiveCount, vType, pType, iType);

	const bool points = pType == scene::EPT_POINTS || pType == scene::EPT_POINT_SPRITES;
	if (!points && !indexList)
		return;

	prisma::Topology topology;
	convertIndices(vertexCount, indexList, primitiveCount, pType, iType, topology);

	SState2D state;
	state.Texture = ownTexture(Material.getTexture(0));
	if (Material.MaterialType == EMT_ONETEXTURE_BLEND)
	{
		E_BLEND_FACTOR srcFact;
		E_BLEND_FACTOR dstFact;
		E_MODULATE_FUNC modulo;
		u32 alphaSource;
		unpack_textureBlendFunc(srcFact, dstFact, modulo, alphaSource, Material.MaterialTypeParam);
		state.ColorAlpha = (alphaSource & video::EAS_VERTEX_COLOR) != 0;
		state.TextureAlpha = (alphaSource & video::EAS_TEXTURE) != 0;
	}
	else
	{
		state.ColorAlpha = Material.MaterialType == EMT_TRANSPARENT_VERTEX_ALPHA;
		state.TextureAlpha = Material.MaterialType == EMT_TRANSPARENT_ALPHA_CHANNEL;
	}

	record(vertices, vertexCount, vType, IndexScratch.const_pointer(), IndexScratch.size(), topology, state);
}


bool CPrismaDriver::queryFeature(E_VIDEO_DRIVER_FEATURE feature) const
{
	if (!FeatureEnabled[feature])
		return false;

	switch (feature)
	{
	case EVDF_HARDWARE_TL:
	case EVDF_MULTITEXTURE:
	case EVDF_BILINEAR_FILTER:
	case EVDF_MIP_MAP:
	case EVDF_MIP_MAP_AUTO_UPDATE:
	case EVDF_TEXTURE_NSQUARE:
	case EVDF_TEXTURE_NPOT:
	case EVDF_COLOR_MASK:
	case EVDF_BLEND_OPERATIONS:
	case EVDF_POLYGON_OFFSET:
	case EVDF_VERTEX_BUFFER_OBJECT:
	case EVDF_RENDER_TO_TARGET:
	case EVDF_FRAMEBUFFER_OBJECT:
	case EVDF_MULTIPLE_RENDER_TARGETS:
	// GLSL only; the assembly programs the other features speak of are not there
	case EVDF_ARB_GLSL:
	case EVDF_VERTEX_SHADER_1_1:
	case EVDF_VERTEX_SHADER_2_0:
	case EVDF_PIXEL_SHADER_1_1:
	case EVDF_PIXEL_SHADER_1_2:
	case EVDF_PIXEL_SHADER_2_0:
		return true;
	case EVDF_STENCIL_BUFFER:
		return Params.Stencilbuffer;
	case EVDF_OCCLUSION_QUERY:
		return Prisma->caps().occlusionQueries;
	default:
		return false;
	}
}


void CPrismaDriver::setTransform(E_TRANSFORMATION_STATE state, const core::matrix4& mat)
{
	if (state < ETS_COUNT)
		Matrices[state] = mat;
}


const core::matrix4& CPrismaDriver::getTransform(E_TRANSFORMATION_STATE state) const
{
	return Matrices[state];
}


void CPrismaDriver::setMaterial(const SMaterial& material)
{
	Material = material;
	OverrideMaterial.apply(Material);
	for (u32 i=0; i<MATERIAL_MAX_TEXTURES; ++i)
		setTransform((E_TRANSFORMATION_STATE)(ETS_TEXTURE_0 + i), Material.getTextureMatrix(i));
}


void CPrismaDriver::removeTexture(ITexture* texture)
{
	for (u32 i=0; i<MATERIAL_MAX_TEXTURES; ++i)
	{
		if (Material.getTexture(i) == texture)
			Material.setTexture(i, 0);
		if (LastMaterial.getTexture(i) == texture)
			LastMaterial.setTexture(i, 0);
	}
	CNullDriver::removeTexture(texture);
}


void CPrismaDriver::setViewPort(const core::rect<s32>& area)
{
	core::rect<s32> vp = area;
	core::rect<s32> rendert(0,0, getCurrentRenderTargetSize().Width, getCurrentRenderTargetSize().Height);
	vp.clipAgainst(rendert);

	if (vp.getHeight()>0 && vp.getWidth()>0)
		ViewPort = vp;
}


video::ITexture* CPrismaDriver::createDeviceDependentTexture(IImage* surface, const io::path& name, void* mipmapData)
{
	return new CPrismaTexture(surface, name, mipmapData, this);
}


bool CPrismaDriver::isTarget(const CPrismaTexture* texture) const
{
	for (u32 i=0; i<Targets.size(); ++i)
		if (Targets[i] == texture)
			return true;
	return false;
}


void CPrismaDriver::setTargetKey(SPipelineKey& key) const
{
	if (!Targets.size())
	{
		key.ColorCount = 1;
		key.ColorFormat[0] = (u8)prisma::TextureFormat::RGBA8;
		return;
	}
	key.Flipped = 1;
	key.ColorCount = (u8)Targets.size();
	for (u32 i=0; i<Targets.size(); ++i)
		key.ColorFormat[i] = (u8)Targets[i]->getFormat();
}


void CPrismaDriver::flipForTarget(f32* transform) const
{
	if (Targets.size())
		for (u32 i=1; i<16; i+=4)
			transform[i] = -transform[i];
}


const core::dimension2d<u32>& CPrismaDriver::getCurrentRenderTargetSize() const
{
	return Targets.size() ? TargetSize : ScreenSize;
}


prisma::TextureHandle CPrismaDriver::grabDepthBuffer(const core::dimension2d<u32>& size)
{
	for (u32 i=0; i<DepthBuffers.size(); ++i)
		if (DepthBuffers[i].Size == size)
		{
			++DepthBuffers[i].Users;
			return DepthBuffers[i].Handle;
		}

	prisma::TextureDesc desc;
	desc.format = prisma::TextureFormat::Depth24Stencil8;
	desc.width = size.Width;
	desc.height = size.Height;
	desc.usage = prisma::kTextureRenderTarget;
	desc.debugName = "target depth buffer";
	SDepthBuffer depth;
	depth.Size = size;
	depth.Handle = Prisma->createTexture(desc);
	depth.Users = 1;
	depth.Fresh = true;
	if (depth.Handle.valid())
		DepthBuffers.push_back(depth);
	return depth.Handle;
}


void CPrismaDriver::dropDepthBuffer(prisma::TextureHandle handle)
{
	for (u32 i=0; i<DepthBuffers.size(); ++i)
		if (DepthBuffers[i].Handle == handle)
		{
			// no pass is recorded with it: a current target is held by the driver
			if (!--DepthBuffers[i].Users)
			{
				Prisma->destroy(handle);
				DepthBuffers.erase(i);
			}
			return;
		}
}


ITexture* CPrismaDriver::addRenderTargetTexture(const core::dimension2d<u32>& size,
		const io::path& name, const ECOLOR_FORMAT format)
{
	const u32 maxSize = Prisma->caps().maxTextureSize;
	if (!size.Width || !size.Height || size.Width > maxSize || size.Height > maxSize)
	{
		os::Printer::log("Invalid size of render target texture", ELL_ERROR);
		return 0;
	}

	CPrismaTexture* texture = new CPrismaTexture(size, name, format, this);
	if (!texture->getHandle().valid() || !texture->getDepthBuffer().valid())
	{
		texture->drop();
		return 0;
	}
	addTexture(texture);
	texture->drop();
	return texture;
}


//! the targets are held, so that removing a texture which is drawn to is safe
void CPrismaDriver::releaseTargets()
{
	core::array<CPrismaTexture*> old = Targets;
	Targets.clear();
	for (u32 i=0; i<old.size(); ++i)
		old[i]->drop();
}


bool CPrismaDriver::bindTargets(const core::array<CPrismaTexture*>& targets, bool clearColor,
		bool clearDepth, SColor color)
{
	bool change = targets.size() != Targets.size();
	for (u32 i=0; !change && i<targets.size(); ++i)
		change = targets[i] != Targets[i];

	// what is recorded belongs before the change or the clear
	if (change || ((clearColor || clearDepth) && Commands.size()))
		flush();

	if (change)
	{
		for (u32 i=0; i<targets.size(); ++i)
			targets[i]->grab();
		releaseTargets();
		Targets = targets;
		TargetSize = Targets.size() ? Targets[0]->getSize() : core::dimension2d<u32>(0,0);
		const core::dimension2d<u32>& size = getCurrentRenderTargetSize();
		ViewPort = core::rect<s32>(0, 0, size.Width, size.Height);
		PendingClearColor = PendingClearDepth = PendingClearStencil = false;
	}

	if (clearColor)
	{
		PendingClearColor = true;
		ClearColor = color;
	}
	if (clearDepth)
		PendingClearDepth = true;
	return true;
}


bool CPrismaDriver::setRenderTarget(video::E_RENDER_TARGET target, bool clearTarget,
		bool clearZBuffer, SColor color)
{
	if (target == ERT_RENDER_TEXTURE)
	{
		os::Printer::log("For render textures call setRenderTarget with the actual texture as first parameter.", ELL_ERROR);
		return false;
	}
	if (target == ERT_MULTI_RENDER_TEXTURES)
	{
		os::Printer::log("For multiple render textures call setRenderTarget with the texture array as first parameter.", ELL_ERROR);
		return false;
	}
	// no stereo or auxiliary buffers: the frame buffer stays usable
	if (target != ERT_FRAME_BUFFER)
	{
		bindTargets(core::array<CPrismaTexture*>(), false, false, color);
		return false;
	}
	return bindTargets(core::array<CPrismaTexture*>(), clearTarget, clearZBuffer, color);
}


bool CPrismaDriver::setRenderTarget(video::ITexture* texture, bool clearBackBuffer,
		bool clearZBuffer, SColor color)
{
	core::array<CPrismaTexture*> targets;
	if (texture)
	{
		if (texture->getDriverType() != getDriverType())
		{
			os::Printer::log("Fatal Error: Tried to set a texture not owned by this driver.", ELL_ERROR);
			return false;
		}
		if (!texture->isRenderTarget())
		{
			os::Printer::log("Tried to set a texture which is no render target.", ELL_ERROR);
			return false;
		}
		targets.push_back(static_cast<CPrismaTexture*>(texture));
	}
	return bindTargets(targets, clearBackBuffer, clearZBuffer, color);
}


//! the colour mask and blend settings of the targets are not used, see queryFeature
bool CPrismaDriver::setRenderTarget(const core::array<video::IRenderTarget>& targets,
		bool clearBackBuffer, bool clearZBuffer, SColor color)
{
	if (!targets.size())
		return setRenderTarget((ITexture*)0, clearBackBuffer, clearZBuffer, color);
	if (targets.size() == 1 && targets[0].TargetType != ERT_RENDER_TEXTURE)
		return setRenderTarget(targets[0].TargetType, clearBackBuffer, clearZBuffer, color);

	core::array<CPrismaTexture*> textures;
	for (u32 i=0; i<targets.size() && i<MaxTargets; ++i)
	{
		video::ITexture* texture = targets[i].TargetType == ERT_RENDER_TEXTURE ? targets[i].RenderTexture : 0;
		if (!texture)
		{
			os::Printer::log("Missing render texture for MRT.", ELL_WARNING);
			break;
		}
		if (texture->getDriverType() != getDriverType() || !texture->isRenderTarget())
		{
			os::Printer::log("Tried to set a non render target as render target.", ELL_WARNING);
			break;
		}
		if (textures.size() && texture->getSize() != textures[0]->getSize())
		{
			os::Printer::log("Render target texture has wrong size.", ELL_WARNING);
			break;
		}
		textures.push_back(static_cast<CPrismaTexture*>(texture));
	}
	if (!textures.size())
	{
		os::Printer::log("No valid MRTs.", ELL_ERROR);
		return false;
	}
	return bindTargets(textures, clearBackBuffer, clearZBuffer, color);
}


void CPrismaDriver::drawStencilShadowVolume(const core::array<core::vector3df>& triangles, bool zfail,
		u32 debugDataVisible)
{
	const u32 count = triangles.size();
	if (!count || !queryFeature(EVDF_STENCIL_BUFFER))
		return;

	const bool visible = (debugDataVisible & (scene::EDS_SKELETON|scene::EDS_MESH_WIRE_OVERLAY)) != 0;
	unsetMaterialRenderer();

	SPipelineKey key;
	memset(&key, 0, sizeof(key));
	setTargetKey(key);
	key.Shader = ES_SHADOW;
	key.Topology = (u8)prisma::Topology::Triangles;
	key.DepthTest = 1;
	key.DepthFunc = ECFN_LESS;
	key.DepthClamp = Prisma->caps().depthClamp ? 1 : 0;
	key.Wireframe = (debugDataVisible & scene::EDS_MESH_WIRE_OVERLAY) && Prisma->caps().wireframe;
	// for debugging the volume itself is shown
	if (visible)
		key.ColorMask = prisma::kColorAll;
	else
		key.Stencil = zfail ? ESM_ZFAIL : ESM_ZPASS;

	SDrawUniforms uniforms;
	const core::matrix4 transform = Matrices[ETS_PROJECTION] * Matrices[ETS_VIEW] * Matrices[ETS_WORLD];
	memcpy(uniforms.Transform, transform.pointer(), sizeof(uniforms.Transform));
	flipForTarget(uniforms.Transform);
	for (u32 i=0; i<4; ++i)
		uniforms.Params[i] = 1.f;

	IndexScratch.set_used(count);
	for (u32 i=0; i<count; ++i)
		IndexScratch[i] = i;

	SCommand command;
	command.Pipeline = getPipeline(key);
	command.Textures[0] = White;
	command.Samplers[0] = getSampler(0);
	command.Stride = sizeof(core::vector3df);
	setArea(command, 0);
	submit(command, &uniforms, sizeof(uniforms), triangles.const_pointer(), count,
		IndexScratch.const_pointer(), count);
}


//! a rectangle over the view port where the stencil buffer is not zero. It is flat shaded,
//! so the colour of the last corner fills it. Zeroing the stencil where it draws stands for
//! the clear of the OpenGL driver, which a render pass cannot do halfway
void CPrismaDriver::drawStencilShadow(bool clearStencilBuffer, video::SColor leftUpEdge,
		video::SColor rightUpEdge, video::SColor leftDownEdge, video::SColor rightDownEdge)
{
	if (!queryFeature(EVDF_STENCIL_BUFFER))
		return;
	unsetMaterialRenderer();

	SPipelineKey key;
	memset(&key, 0, sizeof(key));
	setTargetKey(key);
	key.Shader = ES_SHADOW;
	key.Topology = (u8)prisma::Topology::Triangles;
	key.Blend = 1;
	key.SrcBlend = EBF_SRC_ALPHA;
	key.DstBlend = EBF_ONE_MINUS_SRC_ALPHA;
	key.BlendOp = EBO_ADD;
	key.ColorMask = prisma::kColorAll;
	key.Stencil = clearStencilBuffer ? ESM_SHADOW_ZERO : ESM_SHADOW_KEEP;

	SDrawUniforms uniforms;
	const core::matrix4 identity;
	memcpy(uniforms.Transform, identity.pointer(), sizeof(uniforms.Transform));
	const SColorf color(rightDownEdge);
	uniforms.Params[0] = color.r;
	uniforms.Params[1] = color.g;
	uniforms.Params[2] = color.b;
	uniforms.Params[3] = color.a;

	static const core::vector3df corners[4] =
	{
		core::vector3df(-1.f,-1.f,0.f), core::vector3df(-1.f,1.f,0.f),
		core::vector3df(1.f,1.f,0.f), core::vector3df(1.f,-1.f,0.f)
	};
	static const u32 indices[6] = { 0, 1, 2, 0, 2, 3 };

	SCommand command;
	command.Pipeline = getPipeline(key);
	command.Textures[0] = White;
	command.Samplers[0] = getSampler(0);
	command.Stride = sizeof(core::vector3df);
	setArea(command, 0);
	submit(command, &uniforms, sizeof(uniforms), corners, 4, indices, 6);
}


void CPrismaDriver::addOcclusionQuery(scene::ISceneNode* node, const scene::IMesh* mesh)
{
	if (!queryFeature(EVDF_OCCLUSION_QUERY))
		return;

	CNullDriver::addOcclusionQuery(node, mesh);
	const s32 index = OcclusionQueries.linear_search(SOccQuery(node));
	if (index == -1 || OcclusionQueries[index].UID)
		return;

	if (FreeQueries.size())
	{
		OcclusionQueries[index].UID = FreeQueries.getLast();
		FreeQueries.erase(FreeQueries.size()-1);
	}
	else
	{
		Queries.push_back(core::array<SQueryRun>());
		OcclusionQueries[index].UID = Queries.size();
	}
}


//! destroys the oldest count runs
void CPrismaDriver::destroyRuns(core::array<SQueryRun>& runs, u32 count)
{
	for (u32 i=0; i<count; ++i)
	{
		// recorded draws still name it
		if (runs[i].Serial == PassSerial && Commands.size())
			flush();
		Prisma->destroy(runs[i].Handle);
	}
	if (count)
		runs.erase(0, count);
}


void CPrismaDriver::removeOcclusionQuery(scene::ISceneNode* node)
{
	const s32 index = OcclusionQueries.linear_search(SOccQuery(node));
	if (index == -1)
		return;

	const u32 id = OcclusionQueries[index].UID;
	if (id)
	{
		destroyRuns(Queries[id-1], Queries[id-1].size());
		FreeQueries.push_back(id);
	}
	CNullDriver::removeOcclusionQuery(node);
}


//! every run has a prisma query of its own, so that a result is known to be of its run
void CPrismaDriver::runOcclusionQuery(scene::ISceneNode* node, bool visible)
{
	if (!node)
		return;

	const s32 index = OcclusionQueries.linear_search(SOccQuery(node));
	if (index == -1 || !OcclusionQueries[index].UID)
		return;

	// a buffer that changed is uploaded now: a flush between the draws would split the query
	const scene::IMesh* mesh = OcclusionQueries[index].Mesh;
	for (u32 i=0; i<mesh->getMeshBufferCount(); ++i)
	{
		core::map<const scene::IMeshBuffer*, SHWBufferLink*>::Node* link = HWBufferMap.find(mesh->getMeshBuffer(i));
		if (link)
			updateHardwareBuffer(link->getValue());
	}

	CurrentQuery = Prisma->createQuery(Prisma->caps().sampleQueries ?
		prisma::QueryType::Samples : prisma::QueryType::Occlusion);
	if (!CurrentQuery.valid())
		return;
	QueryDrawn = false;
	CNullDriver::runOcclusionQuery(node, visible);

	core::array<SQueryRun>& runs = Queries[OcclusionQueries[index].UID-1];
	if (QueryDrawn)
	{
		SQueryRun run;
		run.Handle = CurrentQuery;
		run.Serial = PassSerial;
		runs.push_back(run);
		// results nobody asks for are not kept for ever
		if (runs.size() > 4)
			destroyRuns(runs, runs.size() - 4);
	}
	else
	{
		// nothing to draw, so nothing is seen
		Prisma->destroy(CurrentQuery);
		destroyRuns(runs, runs.size());
		OcclusionQueries[index].Result = 0;
	}
	CurrentQuery = prisma::QueryHandle();
}


void CPrismaDriver::updateOcclusionQuery(scene::ISceneNode* node, bool block)
{
	const s32 index = OcclusionQueries.linear_search(SOccQuery(node));
	// not yet started
	if (index == -1 || OcclusionQueries[index].Run == u32(~0) || !OcclusionQueries[index].UID)
		return;

	core::array<SQueryRun>& runs = Queries[OcclusionQueries[index].UID-1];
	for (s32 i=(s32)runs.size()-1; i>=0; --i)
	{
		if (block && runs[i].Serial == PassSerial && Commands.size())
			flush();
		u64 result = 0;
		if (Prisma->queryResult(runs[i].Handle, &result, block))
		{
			OcclusionQueries[index].Result = (u32)core::min_(result, (u64)0xfffffffe);
			destroyRuns(runs, (u32)i+1);
			return;
		}
		// blocking asks for the last run only
		if (block)
			return;
	}
}


u32 CPrismaDriver::getOcclusionQueryResult(scene::ISceneNode* node) const
{
	const s32 index = OcclusionQueries.linear_search(SOccQuery(node));
	return index != -1 ? OcclusionQueries[index].Result : ~0;
}


void CPrismaDriver::clearZBuffer()
{
	if (Commands.size())
		flush();
	PendingClearDepth = true;
}


IImage* CPrismaDriver::createScreenShot(video::ECOLOR_FORMAT format, video::E_RENDER_TARGET target)
{
	if (target != video::ERT_FRAME_BUFFER)
		return 0;
	if (format == video::ECF_UNKNOWN)
		format = getColorFormat();
	if (format != ECF_A1R5G5B5 && format != ECF_R5G6B5 && format != ECF_R8G8B8 && format != ECF_A8R8G8B8)
		return 0;

	flush();
	if (!ensureBackBuffer())
		return 0;

	const u32 width = BackBufferSize.Width;
	const u32 height = BackBufferSize.Height;
	core::array<u32> pixels;
	pixels.set_used(width*height);
	prisma::RenderTarget source;
	source.texture = BackBuffer;
	prisma::Rect rect;
	rect.width = width;
	rect.height = height;
	if (!Prisma->readPixels(source, rect, pixels.pointer()))
		return 0;

	IImage* image = createImage(format, BackBufferSize);
	u8* out = static_cast<u8*>(image->lock());
	core::array<u32> line;
	line.set_used(width);
	for (u32 y=0; y<height; ++y)
	{
		const u32* in = pixels.const_pointer() + (height-1-y)*width;
		for (u32 x=0; x<width; ++x)
			line[x] = (in[x] & 0xff00ff00) | ((in[x] >> 16) & 0xff) | ((in[x] & 0xff) << 16);
		CColorConverter::convert_viaFormat(line.const_pointer(), ECF_A8R8G8B8, width, out + y*image->getPitch(), format);
	}
	image->unlock();
	return image;
}


void CPrismaDriver::OnResize(const core::dimension2d<u32>& size)
{
	if (Commands.size())
		flush();
	CNullDriver::OnResize(size);
	if (!Targets.size())
		ViewPort = core::rect<s32>(0, 0, size.Width, size.Height);
}


const wchar_t* CPrismaDriver::getName() const
{
	return Name.c_str();
}


E_DRIVER_TYPE CPrismaDriver::getDriverType() const
{
	return (Prisma && Prisma->type() == prisma::DriverType::OpenGL) ? EDT_PRISMA_OPENGL : EDT_PRISMA_VULKAN;
}


ECOLOR_FORMAT CPrismaDriver::getColorFormat() const
{
	return ECF_R8G8B8;
}


u32 CPrismaDriver::getMaximalPrimitiveCount() const
{
	return 0x7fffffff;
}


core::dimension2du CPrismaDriver::getMaxTextureSize() const
{
	const u32 size = Prisma->caps().maxTextureSize;
	return core::dimension2du(size, size);
}


//! Irrlicht's projection matrices are left handed with depth from 0 to 1, which is what
//! prisma clips to on every backend, so they reach the shader as they are
bool CPrismaDriver::prepare3D(SCommand& command, SUniforms3D& uniforms, E_VERTEX_TYPE vType,
		prisma::Topology topology, bool points, bool sprites)
{
	const core::dimension2d<u32>& size = getCurrentRenderTargetSize();
	if (!size.Width || !size.Height)
		return false;

	const bool triangles = topology == prisma::Topology::Triangles || topology == prisma::Topology::TriangleStrip;
	if (triangles && Material.FrontfaceCulling && Material.BackfaceCulling)
		return false;

	// may call into the application, which may change transforms, so it comes first
	CPrismaShaderMaterial* shader = applyMaterialRenderer();
	u32 type = (u32)Material.MaterialType <= EMT_ONETEXTURE_BLEND ? (u32)Material.MaterialType : (u32)EMT_SOLID;
	if (shader)
	{
		type = shader->BaseType;
		// of a normal or parallax map only the blending is left
		if (type == EMT_NORMAL_MAP_TRANSPARENT_ADD_COLOR || type == EMT_PARALLAX_MAP_TRANSPARENT_ADD_COLOR)
			type = EMT_TRANSPARENT_ADD_COLOR;
		else if (type == EMT_NORMAL_MAP_TRANSPARENT_VERTEX_ALPHA || type == EMT_PARALLAX_MAP_TRANSPARENT_VERTEX_ALPHA)
			type = EMT_TRANSPARENT_VERTEX_ALPHA;
		else if (type == EMT_NORMAL_MAP_SOLID || type == EMT_PARALLAX_MAP_SOLID)
			type = EMT_SOLID;
	}
	const bool bump = type >= EMT_NORMAL_MAP_SOLID && type <= EMT_PARALLAX_MAP_TRANSPARENT_VERTEX_ALPHA;

	SPipelineKey key;
	memset(&key, 0, sizeof(key));
	setTargetKey(key);
	key.Shader = ES_3D;
	key.VertexType = (u8)vType;
	key.Topology = (u8)topology;
	key.SrcBlend = EBF_SRC_ALPHA;
	key.DstBlend = EBF_ONE_MINUS_SRC_ALPHA;
	key.BlendOp = EBO_ADD;

	f32 alphaRef = -1.f;
	s32 modulate = 1;
	s32 alphaSource = 0;
	switch (type)
	{
	case EMT_TRANSPARENT_ADD_COLOR:
	case EMT_NORMAL_MAP_TRANSPARENT_ADD_COLOR:
	case EMT_PARALLAX_MAP_TRANSPARENT_ADD_COLOR:
		key.Blend = 1;
		key.SrcBlend = EBF_ONE;
		key.DstBlend = EBF_ONE_MINUS_SRC_COLOR;
		break;
	case EMT_TRANSPARENT_ALPHA_CHANNEL:
		key.Blend = 1;
		alphaRef = Material.MaterialTypeParam;
		break;
	case EMT_TRANSPARENT_ALPHA_CHANNEL_REF:
		alphaRef = 0.5f;
		break;
	case EMT_TRANSPARENT_VERTEX_ALPHA:
	case EMT_TRANSPARENT_REFLECTION_2_LAYER:
	case EMT_NORMAL_MAP_TRANSPARENT_VERTEX_ALPHA:
	case EMT_PARALLAX_MAP_TRANSPARENT_VERTEX_ALPHA:
		key.Blend = 1;
		break;
	case EMT_ONETEXTURE_BLEND:
		{
			E_BLEND_FACTOR source;
			E_BLEND_FACTOR destination;
			E_MODULATE_FUNC modulo;
			u32 alpha;
			unpack_textureBlendFunc(source, destination, modulo, alpha, Material.MaterialTypeParam);
			key.Blend = 1;
			key.SrcBlend = (u8)source;
			key.DstBlend = (u8)destination;
			modulate = modulo;
			if ((textureBlendFunc_hasAlpha(source) || textureBlendFunc_hasAlpha(destination)) &&
					(alpha == EAS_VERTEX_COLOR || alpha == EAS_TEXTURE))
				alphaSource = alpha;
			alphaRef = 0.f;
		}
		break;
	default:
		break;
	}
	if (Material.BlendOperation != EBO_NONE)
	{
		key.Blend = 1;
		key.BlendOp = (u8)Material.BlendOperation;
	}

	key.ColorMask = toColorMask(Material.ColorMask);
	key.DepthTest = Material.ZBuffer != ECFN_NEVER;
	key.DepthFunc = Material.ZBuffer;
	key.DepthWrite = key.DepthTest && Material.ZWriteEnable &&
		(AllowZWriteOnTransparent || !Material.isTransparent());
	key.Cull = (u8)(Material.BackfaceCulling ? prisma::CullMode::Back :
		(Material.FrontfaceCulling ? prisma::CullMode::Front : prisma::CullMode::None));
	key.Wireframe = Material.Wireframe && triangles && Prisma->caps().wireframe;
	if (Material.PolygonOffsetFactor)
	{
		const s8 sign = Material.PolygonOffsetDirection == EPO_BACK ? 1 : -1;
		key.BiasSlope = sign;
		key.BiasConstant = (s8)(sign * Material.PolygonOffsetFactor);
	}

	memset(&uniforms, 0, sizeof(uniforms));
	const core::matrix4& world = Matrices[ETS_WORLD];
	const core::matrix4 modelView = Matrices[ETS_VIEW] * world;
	const core::matrix4 transform = Matrices[ETS_PROJECTION] * modelView;
	core::matrix4 inverse;
	const core::matrix4 normal = modelView.getInverse(inverse) ? inverse.getTransposed() : modelView;
	memcpy(uniforms.Transform, transform.pointer(), sizeof(uniforms.Transform));
	flipForTarget(uniforms.Transform);
	memcpy(uniforms.ModelView, modelView.pointer(), sizeof(uniforms.ModelView));
	memcpy(uniforms.Normal, normal.pointer(), sizeof(uniforms.Normal));

	for (u32 unit=0; unit<Units; ++unit)
	{
		// the two dimensional part, as the OpenGL driver loads it
		const core::matrix4& m = Matrices[ETS_TEXTURE_0 + unit];
		f32* row0 = uniforms.TextureRows[unit*2];
		f32* row1 = uniforms.TextureRows[unit*2+1];
		row0[0] = m[0]; row0[1] = m[4]; row0[2] = m[8];
		row1[0] = m[1]; row1[1] = m[5]; row1[2] = m[9];
		// the sphere map renderer mirrors t
		if (type == EMT_SPHERE_MAP && unit == 0)
			row1[1] = -row1[1];
	}

	toFloats(SColorf(Material.AmbientColor), uniforms.MaterialAmbient);
	toFloats(SColorf(Material.DiffuseColor), uniforms.MaterialDiffuse);
	toFloats(SColorf(Material.EmissiveColor), uniforms.MaterialEmissive);
	toFloats(SColorf(Material.SpecularColor), uniforms.MaterialSpecular);
	toFloats(AmbientLight, uniforms.GlobalAmbient);
	toFloats(SColorf(FogColor), uniforms.FogColor);
	uniforms.Fog[0] = FogStart;
	uniforms.Fog[1] = FogEnd;
	uniforms.Fog[2] = FogDensity;
	uniforms.Fog[3] = (f32)FogType;
	uniforms.Params[0] = Material.Shininess;
	uniforms.Params[1] = alphaRef;
	uniforms.Params[2] = core::max_(1.f, Material.Thickness);
	uniforms.Params[3] = Material.MaterialTypeParam != 0.f ? Material.MaterialTypeParam : 0.02f;

	s32 flags = 0;
	if (Material.Lighting && !bump)
		flags |= ESF_LIGHTING;
	if (Material.NormalizeNormals)
		flags |= ESF_NORMALIZE;
	if (Material.FogEnable)
		flags |= ESF_FOG;
	if (PixelFog)
		flags |= ESF_PIXEL_FOG;
	if (RangeFog)
		flags |= ESF_RANGE_FOG;
	if (!Material.GouraudShading)
		flags |= ESF_FLAT;
	if (points)
		flags |= ESF_NO_TEXCOORDS | ESF_ATTENUATE_POINTS;
	if (sprites)
		flags |= ESF_POINT_SPRITE | (Targets.size() ? ESF_FLIP_SPRITE : 0);

	command.Is3D = true;
	command.Topology = topology;
	command.Stride = getVertexPitchFromType(vType);

	s32 present = 0;
	for (u32 unit=0; unit<Units; ++unit)
	{
		const CPrismaTexture* texture = ownTexture(Material.getTexture(unit));
		if (texture && isTarget(texture))
			texture = 0;
		command.Textures[unit] = texture ? texture->getHandle() : White;
		command.Samplers[unit] = getLayerSampler(unit, texture);
		if (texture)
		{
			present |= 1 << unit;
			texture->RecordedSerial = PassSerial;
		}
	}
	uniforms.Mode[0] = flags;
	uniforms.Mode[1] = (s32)type;
	uniforms.Mode[2] = Material.ColorMaterial;
	uniforms.Mode[3] = present;
	uniforms.Blend[0] = modulate;
	uniforms.Blend[1] = alphaSource;

	if (bump)
	{
		// the first two lights, in object space
		core::matrix4 inverseWorld;
		world.getInverse(inverseWorld);
		for (u32 i=0; i<2; ++i)
		{
			SLight light;
			if (i < Lights.size())
				light = Lights[i];
			else
			{
				light.DiffuseColor.set(0,0,0);
				light.Radius = 1.f;
			}
			inverseWorld.transformVect(light.Position);
			toFloats(light.Position, 0.f, uniforms.BumpLightPosition[i]);
			toFloats(light.DiffuseColor, uniforms.BumpLightColor[i]);
			uniforms.BumpLightColor[i][3] = 1.f / (light.Radius * light.Radius);
		}
		core::matrix4 inverseView;
		Matrices[ETS_VIEW].getInverse(inverseView);
		core::vector3df eye(0.f, 0.f, 0.f);
		inverseView.transformVect(eye);
		inverseWorld.transformVect(eye);
		toFloats(eye, 1.f, uniforms.BumpEye);
	}

	if (shader)
	{
		key.Shader = ES_USER;
		key.User = shader->Id;
	}
	command.Pipeline = getPipeline(key);
	setArea(command, 0);
	command.LightOffset = recordLights();

	if (shader)
	{
		SPrismaShaderState state;
		memcpy(state.ModelViewProjection, transform.pointer(), sizeof(state.ModelViewProjection));
		memcpy(state.ModelView, modelView.pointer(), sizeof(state.ModelView));
		memcpy(state.Projection, Matrices[ETS_PROJECTION].pointer(), sizeof(state.Projection));
		memcpy(state.Normal, normal.pointer(), sizeof(state.Normal));
		for (u32 unit=0; unit<4; ++unit)
		{
			// gl_TextureMatrix as the OpenGL driver loads it
			const core::matrix4& m = Matrices[ETS_TEXTURE_0 + unit];
			core::matrix4 texture;
			texture[0] = m[0];
			texture[1] = m[1];
			texture[4] = m[4];
			texture[5] = m[5];
			texture[12] = m[8];
			texture[13] = m[9];
			memcpy(state.Texture[unit], texture.pointer(), sizeof(state.Texture[unit]));
		}
		state.Target[0] = Targets.size() ? -1.f : 1.f;
		state.Target[1] = (f32)size.Height;
		state.Target[2] = alphaRef;
		state.Target[3] = uniforms.Params[2];
		// the arrays the OpenGL driver enables
		state.Vertex[0] = !points && (vType != EVT_STANDARD || Material.getTexture(1)) ? 1.f : 0.f;
		state.Vertex[1] = !points && vType == EVT_TANGENTS ? 1.f : 0.f;
		state.Vertex[2] = Material.GouraudShading ? 0.f : 1.f;
		state.Vertex[3] = points ? 0.f : 1.f;
		prepareShader(command, *shader, state);
	}
	return true;
}


//! appends the lights to the uniforms of the frame when they are not there yet
u32 CPrismaDriver::recordLights()
{
	if (!LightsChanged && LightsSerial == PassSerial)
		return LightsOffset;

	SLightUniforms block;
	memset(&block, 0, sizeof(block));
	for (u32 i=0; i<MaxLights; ++i)
		if (LightUsed[i])
			block.Lights[block.Count[0]++] = HardwareLights[i];

	const u32 alignment = core::max_(Prisma->caps().uniformBufferOffsetAlignment, 16u);
	memcpy(append(Uniforms, sizeof(block), alignment, LightsOffset), &block, sizeof(block));
	LightsSerial = PassSerial;
	LightsChanged = false;
	return LightsOffset;
}


void CPrismaDriver::draw3D(const void* vertices, u32 vertexCount, E_VERTEX_TYPE vType,
		const u32* indices, u32 indexCount, prisma::Topology topology, bool points, bool sprites)
{
	if (!vertexCount || !indexCount)
		return;

	SCommand command;
	SUniforms3D uniforms;
	if (prepare3D(command, uniforms, vType, topology, points, sprites))
		submit(command, &uniforms, sizeof(uniforms), vertices, vertexCount, indices, indexCount);
}


void CPrismaDriver::drawVertexPrimitiveList(const void* vertices, u32 vertexCount,
		const void* indexList, u32 primitiveCount,
		E_VERTEX_TYPE vType, scene::E_PRIMITIVE_TYPE pType, E_INDEX_TYPE iType)
{
	if (!primitiveCount || !vertexCount || !vertices)
		return;

	if (!checkPrimitiveCount(primitiveCount))
		return;

	CNullDriver::drawVertexPrimitiveList(vertices, vertexCount, indexList, primitiveCount, vType, pType, iType);

	const bool points = pType == scene::EPT_POINTS || pType == scene::EPT_POINT_SPRITES;
	if (!points && !indexList)
		return;

	prisma::Topology topology;
	convertIndices(vertexCount, indexList, primitiveCount, pType, iType, topology);
	draw3D(vertices, vertexCount, vType, IndexScratch.const_pointer(), IndexScratch.size(), topology,
		points, pType == scene::EPT_POINT_SPRITES);
}


void CPrismaDriver::draw3DLine(const core::vector3df& start, const core::vector3df& end, SColor color)
{
	// the normal is the default one of OpenGL
	const S3DVertex vertices[2] =
	{
		S3DVertex(start.X, start.Y, start.Z, 0.f, 0.f, 1.f, color, 0.f, 0.f),
		S3DVertex(end.X, end.Y, end.Z, 0.f, 0.f, 1.f, color, 0.f, 0.f)
	};
	static const u32 indices[2] = { 0, 1 };
	draw3D(vertices, 2, EVT_STANDARD, indices, 2, prisma::Topology::Lines, false, false);
}


void CPrismaDriver::setAmbientLight(const SColorf& color)
{
	AmbientLight = color;
}


void CPrismaDriver::deleteAllDynamicLights()
{
	for (u32 i=0; i<MaxLights; ++i)
		LightUsed[i] = false;
	RequestedLights.clear();
	LightsChanged = true;
	CNullDriver::deleteAllDynamicLights();
}


s32 CPrismaDriver::addDynamicLight(const SLight& light)
{
	CNullDriver::addDynamicLight(light);

	SRequestedLight requested;
	requested.Data = light;
	requested.Slot = -1;
	requested.Desired = true;
	RequestedLights.push_back(requested);

	const u32 index = RequestedLights.size() - 1;
	assignLight(index);
	return (s32)index;
}


//! gives a light one of the free slots, its position taken to eye space by the current view
void CPrismaDriver::assignLight(u32 lightIndex)
{
	// the OpenGL driver does this to have the view alone as model view matrix
	setTransform(ETS_WORLD, core::matrix4());

	u32 slot = 0;
	while (slot < MaxLights && LightUsed[slot])
		++slot;
	if (slot == MaxLights)
		return;

	RequestedLights[lightIndex].Slot = slot;
	const SLight& light = RequestedLights[lightIndex].Data;
	const core::matrix4& view = Matrices[ETS_VIEW];
	SEyeLight& out = HardwareLights[slot];
	memset(&out, 0, sizeof(out));
	out.Attenuation[3] = -1.f;

	core::vector3df position = light.Position;
	core::vector3df direction = light.Direction;
	view.transformVect(position);
	view.rotateVect(direction);

	switch (light.Type)
	{
	case ELT_SPOT:
		toFloats(position, 1.f, out.Position);
		toFloats(direction, light.Falloff, out.Spot);
		if (light.OuterCone < 180.f)
			out.Attenuation[3] = cosf(light.OuterCone * core::DEGTORAD);
		break;
	case ELT_DIRECTIONAL:
		toFloats(-direction, 0.f, out.Position);
		break;
	default:
		toFloats(position, 1.f, out.Position);
		break;
	}
	toFloats(light.AmbientColor, out.Ambient);
	toFloats(light.DiffuseColor, out.Diffuse);
	toFloats(light.SpecularColor, out.Specular);
	out.Attenuation[0] = light.Attenuation.X;
	out.Attenuation[1] = light.Attenuation.Y;
	out.Attenuation[2] = light.Attenuation.Z;

	LightUsed[slot] = true;
	LightsChanged = true;
}


void CPrismaDriver::turnLightOn(s32 lightIndex, bool turnOn)
{
	if (lightIndex < 0 || lightIndex >= (s32)RequestedLights.size())
		return;

	SRequestedLight& requested = RequestedLights[lightIndex];
	requested.Desired = turnOn;

	if (turnOn)
	{
		if (requested.Slot == -1)
			assignLight(lightIndex);
	}
	else if (requested.Slot != -1)
	{
		LightUsed[requested.Slot] = false;
		requested.Slot = -1;
		LightsChanged = true;
		// the first light waiting for a slot takes it
		for (u32 i=0; i<RequestedLights.size(); ++i)
			if (RequestedLights[i].Desired && RequestedLights[i].Slot == -1)
			{
				assignLight(i);
				break;
			}
	}
}


u32 CPrismaDriver::getMaximalDynamicLightAmount() const
{
	return MaxLights;
}


CNullDriver::SHWBufferLink* CPrismaDriver::createHardwareBuffer(const scene::IMeshBuffer* mb)
{
	if (!mb || (mb->getHardwareMappingHint_Index()==scene::EHM_NEVER && mb->getHardwareMappingHint_Vertex()==scene::EHM_NEVER))
		return 0;

	SPrismaHWBuffer* buffer = new SPrismaHWBuffer(mb);
	HWBufferMap.insert(buffer->MeshBuffer, buffer);
	buffer->ChangedID_Vertex = mb->getChangedID_Vertex();
	buffer->ChangedID_Index = mb->getChangedID_Index();
	buffer->Mapped_Vertex = mb->getHardwareMappingHint_Vertex();
	buffer->Mapped_Index = mb->getHardwareMappingHint_Index();
	buffer->LastUsed = 0;

	if (!updateHardwareBuffer(buffer))
	{
		deleteHardwareBuffer(buffer);
		return 0;
	}
	return buffer;
}


bool CPrismaDriver::uploadBuffer(SPrismaHWBuffer* buffer, prisma::BufferHandle& handle, u32& capacity,
		prisma::BufferUsage usage, prisma::IndexFormat indexFormat,
		scene::E_HARDWARE_MAPPING mapping, const void* data, u32 size)
{
	// the draws recorded so far want the old contents
	if (handle.valid() && buffer->RecordedSerial == PassSerial && Commands.size())
		flush();

	if (!size)
		return false;

	if (size > capacity)
	{
		if (handle.valid())
			Prisma->destroy(handle);
		prisma::BufferDesc desc;
		desc.usage = usage;
		desc.size = size;
		desc.data = data;
		desc.indexFormat = indexFormat;
		desc.update = mapping == scene::EHM_STATIC ? prisma::BufferUpdate::Static :
			(mapping == scene::EHM_DYNAMIC ? prisma::BufferUpdate::Dynamic : prisma::BufferUpdate::Stream);
		handle = Prisma->createBuffer(desc);
		capacity = handle.valid() ? size : 0;
	}
	else
		Prisma->updateBuffer(handle, 0, data, size);
	StatBytes += size;
	return handle.valid();
}


bool CPrismaDriver::updateHardwareBuffer(SHWBufferLink* link)
{
	if (!link)
		return false;

	SPrismaHWBuffer* buffer = static_cast<SPrismaHWBuffer*>(link);
	const scene::IMeshBuffer* mb = buffer->MeshBuffer;

	if (buffer->Mapped_Vertex != scene::EHM_NEVER &&
			(buffer->ChangedID_Vertex != mb->getChangedID_Vertex() || !buffer->Vertices.valid()))
	{
		buffer->ChangedID_Vertex = mb->getChangedID_Vertex();
		if (!uploadBuffer(buffer, buffer->Vertices, buffer->VertexSize, prisma::BufferUsage::Vertex,
				prisma::IndexFormat::UInt16, buffer->Mapped_Vertex, mb->getVertices(),
				mb->getVertexCount() * getVertexPitchFromType(mb->getVertexType())))
			return false;
	}

	if (buffer->Mapped_Index != scene::EHM_NEVER &&
			(buffer->ChangedID_Index != mb->getChangedID_Index() || !buffer->Indices.valid()))
	{
		buffer->ChangedID_Index = mb->getChangedID_Index();
		const bool wide = mb->getIndexType() == EIT_32BIT;
		if (!uploadBuffer(buffer, buffer->Indices, buffer->IndexSize, prisma::BufferUsage::Index,
				wide ? prisma::IndexFormat::UInt32 : prisma::IndexFormat::UInt16, buffer->Mapped_Index,
				mb->getIndices(), mb->getIndexCount() * (wide ? 4 : 2)))
			return false;
	}
	return true;
}


void CPrismaDriver::drawHardwareBuffer(SHWBufferLink* link)
{
	if (!link)
		return;

	if (!updateHardwareBuffer(link))
		return;
	link->LastUsed = 0;

	SPrismaHWBuffer* buffer = static_cast<SPrismaHWBuffer*>(link);
	const scene::IMeshBuffer* mb = buffer->MeshBuffer;
	const u32 primitiveCount = mb->getIndexCount() / 3;
	const u32 vertexCount = mb->getVertexCount();
	if (!primitiveCount || !vertexCount || !checkPrimitiveCount(primitiveCount))
		return;

	CNullDriver::drawVertexPrimitiveList(0, vertexCount, 0, primitiveCount, mb->getVertexType(),
		scene::EPT_TRIANGLES, mb->getIndexType());

	SCommand command;
	SUniforms3D uniforms;
	if (!prepare3D(command, uniforms, mb->getVertexType(), prisma::Topology::Triangles, false, false))
		return;

	command.IndexCount = primitiveCount * 3;
	if (buffer->Mapped_Vertex != scene::EHM_NEVER)
		command.VertexBuffer = buffer->Vertices;
	else
	{
		const u32 bytes = vertexCount * command.Stride;
		memcpy(append(Vertices, bytes, 4, command.VertexOffset), mb->getVertices(), bytes);
	}
	if (buffer->Mapped_Index != scene::EHM_NEVER)
		command.IndexBuffer = buffer->Indices;
	else
	{
		prisma::Topology topology;
		convertIndices(vertexCount, mb->getIndices(), primitiveCount, scene::EPT_TRIANGLES, mb->getIndexType(), topology);
		u32 offset;
		memcpy(append(Indices, command.IndexCount*sizeof(u32), sizeof(u32), offset),
			IndexScratch.const_pointer(), command.IndexCount*sizeof(u32));
		command.FirstIndex = offset / sizeof(u32);
	}
	buffer->RecordedSerial = PassSerial;
	submit(command, &uniforms, sizeof(uniforms), 0, 0, 0, 0);
}


void CPrismaDriver::deleteHardwareBuffer(SHWBufferLink* link)
{
	if (!link)
		return;

	SPrismaHWBuffer* buffer = static_cast<SPrismaHWBuffer*>(link);
	if (buffer->RecordedSerial == PassSerial && Commands.size())
		flush();
	if (buffer->Vertices.valid())
		Prisma->destroy(buffer->Vertices);
	if (buffer->Indices.valid())
		Prisma->destroy(buffer->Indices);
	CNullDriver::deleteHardwareBuffer(link);
}


s32 CPrismaDriver::addHighLevelShaderMaterial(
	const c8* vertexShaderProgram, const c8* vertexShaderEntryPointName,
	E_VERTEX_SHADER_TYPE vsCompileTarget,
	const c8* pixelShaderProgram, const c8* pixelShaderEntryPointName,
	E_PIXEL_SHADER_TYPE psCompileTarget,
	const c8* geometryShaderProgram, const c8* geometryShaderEntryPointName,
	E_GEOMETRY_SHADER_TYPE gsCompileTarget,
	scene::E_PRIMITIVE_TYPE inType, scene::E_PRIMITIVE_TYPE outType,
	u32 verticesOut, IShaderConstantSetCallBack* callback,
	E_MATERIAL_TYPE baseMaterial, s32 userData, E_GPU_SHADING_LANGUAGE shadingLang)
{
	if (shadingLang == EGSL_CG)
	{
		os::Printer::log("Cg shaders are not supported, only GLSL", ELL_ERROR);
		return -1;
	}
	if (geometryShaderProgram && *geometryShaderProgram)
	{
		os::Printer::log("Geometry shaders are not supported", ELL_ERROR);
		return -1;
	}
	// an empty source, as of an empty file name, is no shader
	const c8* vertex = vertexShaderProgram && *vertexShaderProgram ? vertexShaderProgram : 0;
	const c8* fragment = pixelShaderProgram && *pixelShaderProgram ? pixelShaderProgram : 0;
	if ((!vertex && !fragment) || ShaderMaterials.size() >= 0xfffe)
	{
		os::Printer::log("GLSL shader program failed to link: no shader", ELL_ERROR);
		return -1;
	}

	// a base which has shaders itself gives its own base
	u32 base = (u32)baseMaterial;
	for (u32 i=0; i<ShaderMaterials.size(); ++i)
		if (getMaterialRenderer(base) == ShaderMaterials[i])
			base = ShaderMaterials[i]->BaseType;
	if (base > EMT_ONETEXTURE_BLEND)
		base = EMT_SOLID;
	IMaterialRenderer* baseRenderer = getMaterialRenderer((u32)baseMaterial);

	CPrismaShaderMaterial* material = new CPrismaShaderMaterial(this, callback, (E_MATERIAL_TYPE)base,
		baseRenderer && baseRenderer->isTransparent(), userData);
	material->Id = (u16)(ShaderMaterials.size() + 1);
	if (!material->compile(vertex, fragment))
	{
		material->release();
		material->drop();
		return -1;
	}
	ShaderMaterials.push_back(material);

	// what does not link shows with a pipeline
	SPipelineKey key;
	memset(&key, 0, sizeof(key));
	key.Shader = ES_USER;
	key.User = material->Id;
	key.ColorCount = 1;
	key.ColorFormat[0] = (u8)prisma::TextureFormat::RGBA8;
	key.ColorMask = prisma::kColorAll;
	key.DepthTest = key.DepthWrite = 1;
	key.DepthFunc = ECFN_LESSEQUAL;
	key.SrcBlend = EBF_ONE;
	if (!getPipeline(key).valid())
	{
		os::Printer::log("GLSL shader program failed to link", ELL_ERROR);
		Pipelines.remove(key);
		ShaderMaterials.erase(ShaderMaterials.size()-1);
		material->release();
		material->drop();
		return -1;
	}

	return addMaterialRenderer(material);
}


s32 CPrismaDriver::addShaderMaterial(const c8* vertexShaderProgram, const c8* pixelShaderProgram,
	IShaderConstantSetCallBack* callback, E_MATERIAL_TYPE baseMaterial, s32 userData)
{
	os::Printer::log("Assembly shaders (ARB, Direct3D) are not supported, use GLSL with addHighLevelShaderMaterial", ELL_ERROR);
	return -1;
}


CPrismaShaderMaterial* CPrismaDriver::applyMaterialRenderer()
{
	const u32 type = (u32)Material.MaterialType;
	if (type <= EMT_ONETEXTURE_BLEND || type >= getMaterialRendererCount())
	{
		unsetMaterialRenderer();
		return 0;
	}

	if (ResetMaterial || LastMaterial != Material)
	{
		if (!ResetMaterial && LastMaterial.MaterialType != Material.MaterialType)
			getMaterialRenderer(LastMaterial.MaterialType)->OnUnsetMaterial();
		getMaterialRenderer(type)->OnSetMaterial(Material, LastMaterial, ResetMaterial, this);
		LastMaterial = Material;
		ResetMaterial = false;
	}

	ActiveShader = 0;
	getMaterialRenderer(type)->OnRender(this, EVT_STANDARD);
	CPrismaShaderMaterial* shader = ActiveShader;
	ActiveShader = 0;
	return shader;
}


void CPrismaDriver::unsetMaterialRenderer()
{
	if (ResetMaterial)
		return;
	ResetMaterial = true;
	getMaterialRenderer(LastMaterial.MaterialType)->OnUnsetMaterial();
}


u32 CPrismaDriver::recordBlock(const void* data, u32 size, const u32* lastOffset)
{
	if (lastOffset && memcmp(Uniforms.const_pointer() + *lastOffset, data, size) == 0)
		return *lastOffset;
	u32 offset;
	const u32 alignment = core::max_(Prisma->caps().uniformBufferOffsetAlignment, 16u);
	memcpy(append(Uniforms, size, alignment, offset), data, size);
	return offset;
}


void CPrismaDriver::prepareShader(SCommand& command, CPrismaShaderMaterial& shader, const SPrismaShaderState& state)
{
	const bool fixedVertex = !shader.Stages[0].Shader.valid();
	const bool fixedFragment = !shader.Stages[1].Shader.valid();
	command.User = shader.Id;
	command.BlockMask = (fixedVertex || fixedFragment ? 1 : 0) | (fixedVertex ? 2 : 0);

	// the textures of the fixed function stage are already in the command
	command.TextureMask = fixedFragment ? (1u << Units) - 1 : 0;
	for (u32 i=0; i<shader.Samplers.size(); ++i)
	{
		const u32 slot = shader.FirstSampler + i;
		const s32 layer = shader.SamplerLayers[i];
		const bool valid = layer >= 0 && layer < (s32)MATERIAL_MAX_TEXTURES;
		const CPrismaTexture* texture = valid ? ownTexture(Material.getTexture(layer)) : 0;
		if (texture && isTarget(texture))
			texture = 0;
		command.Textures[slot] = texture ? texture->getHandle() : Black;
		command.Samplers[slot] = getLayerSampler(valid ? layer : 0, texture);
		command.TextureMask |= 1u << slot;
		if (texture)
			texture->RecordedSerial = PassSerial;
	}

	const SCommand* last = Commands.size() && Commands.getLast().User == shader.Id ? &Commands.getLast() : 0;
	command.StateOffset = recordBlock(&state, sizeof(state), last ? &last->StateOffset : 0);
	for (u32 i=0; i<2; ++i)
	{
		command.BlockSize[i] = shader.Stages[i].Data.size();
		if (!command.BlockSize[i])
			continue;
		// the offset is read before the data is appended, which may move the array
		const u32 previous = last ? last->BlockOffset[i] : 0;
		command.BlockOffset[i] = recordBlock(shader.Stages[i].Data.const_pointer(), command.BlockSize[i],
			last ? &previous : 0);
		last = Commands.size() && Commands.getLast().User == shader.Id ? &Commands.getLast() : 0;
	}
}


bool CPrismaDriver::sameShaderState(const SCommand& a, const SCommand& b)
{
	if (a.User != b.User)
		return false;
	if (!a.User)
		return true;
	if (a.TextureMask != b.TextureMask || a.StateOffset != b.StateOffset ||
			a.BlockOffset[0] != b.BlockOffset[0] || a.BlockOffset[1] != b.BlockOffset[1])
		return false;
	for (u32 i=0; i<MaxSamplers; ++i)
		if ((a.TextureMask & (1u << i)) && (a.Textures[i] != b.Textures[i] || a.Samplers[i] != b.Samplers[i]))
			return false;
	return true;
}


void CPrismaDriver::setBasicRenderStates(const SMaterial& material, const SMaterial& lastMaterial,
		bool resetAllRenderstates)
{
}


void CPrismaDriver::setVertexShaderConstant(const f32* data, s32 startRegister, s32 constantAmount)
{
	os::Printer::log("Cannot set constant, please use high level shader call instead.", ELL_WARNING);
}


void CPrismaDriver::setPixelShaderConstant(const f32* data, s32 startRegister, s32 constantAmount)
{
	os::Printer::log("Cannot set constant, use high level shader call.", ELL_WARNING);
}


bool CPrismaDriver::setVertexShaderConstant(const c8* name, const f32* floats, int count)
{
	return setPixelShaderConstant(name, floats, count);
}


bool CPrismaDriver::setVertexShaderConstant(const c8* name, const bool* bools, int count)
{
	return setPixelShaderConstant(name, bools, count);
}


bool CPrismaDriver::setVertexShaderConstant(const c8* name, const s32* ints, int count)
{
	return setPixelShaderConstant(name, ints, count);
}


bool CPrismaDriver::setPixelShaderConstant(const c8* name, const f32* floats, int count)
{
	os::Printer::log("Error: Please call services->setPixelShaderConstant(), not VideoDriver->setPixelShaderConstant().");
	return false;
}


bool CPrismaDriver::setPixelShaderConstant(const c8* name, const bool* bools, int count)
{
	return setPixelShaderConstant(name, (const f32*)0, count);
}


bool CPrismaDriver::setPixelShaderConstant(const c8* name, const s32* ints, int count)
{
	return setPixelShaderConstant(name, (const f32*)0, count);
}


CPrismaDriver* createPrismaDriver(const SIrrlichtCreationParameters& params, io::IFileSystem* io,
	const core::dimension2d<u32>& screenSize, const prisma::DriverDesc& desc)
{
	CPrismaDriver* driver = new CPrismaDriver(params, io, screenSize);
	if (!driver->initDriver(desc))
	{
		driver->drop();
		driver = 0;
	}
	return driver;
}

} // end namespace video
} // end namespace irr

#endif // _IRR_COMPILE_WITH_PRISMA_
