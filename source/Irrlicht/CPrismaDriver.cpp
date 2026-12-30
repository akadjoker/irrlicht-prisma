// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "CPrismaDriver.h"
#include "CPrismaTexture.h"
#include "CColorConverter.h"
#include "os.h"
#include "prisma/rhi/ShaderBlob.h"

#include "irr2d.vert.h"
#include "irr2d.frag.h"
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

	S3DVertex vertex2D(s32 x, s32 y, SColor color, f32 u=0.f, f32 v=0.f)
	{
		return S3DVertex((f32)x, (f32)y, 0.f, 0.f, 0.f, 0.f, color, u, v);
	}
}


CPrismaDriver::CPrismaDriver(const SIrrlichtCreationParameters& params, io::IFileSystem* io,
		const core::dimension2d<u32>& screenSize)
	: CNullDriver(io, screenSize), Params(params), Prisma(0),
	VertexCapacity(0), IndexCapacity(0), UniformCapacity(0),
	PendingClearColor(true), PendingClearDepth(true), PendingClearStencil(true),
	ClearColor(255,0,0,0), FrameOpen(false), PassSerial(1), FrameCount(0)
{
	#ifdef _DEBUG
	setDebugName("CPrismaDriver");
	#endif
}


CPrismaDriver::~CPrismaDriver()
{
	Commands.clear();
	deleteAllTextures();

	if (!Prisma)
		return;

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
	const prisma::ShaderHandle shaders[] = { VertexShader2D, FragmentShader2D, PresentVertexShader, PresentFragmentShader };
	for (u32 i=0; i<4; ++i)
		if (shaders[i].valid())
			Prisma->destroy(shaders[i]);
	const prisma::BufferHandle buffers[] = { VertexBuffer, IndexBuffer, UniformBuffer };
	for (u32 i=0; i<3; ++i)
		if (buffers[i].valid())
			Prisma->destroy(buffers[i]);
	if (White.valid())
		Prisma->destroy(White);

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

	Name = desc.type == prisma::DriverType::OpenGL ? L"prisma OpenGL" : L"prisma Vulkan";
	printVersion();
	os::Printer::log(Prisma->caps().deviceName, ELL_INFORMATION);

	DriverAttributes->setAttribute("MaxTextureSize", (s32)Prisma->caps().maxTextureSize);

	return createResources();
}


bool CPrismaDriver::createResources()
{
	const prisma::Caps& caps = Prisma->caps();
	VertexShader2D = Prisma->createShader(prisma::shaderDesc(irr2d_vert, caps));
	FragmentShader2D = Prisma->createShader(prisma::shaderDesc(irr2d_frag, caps));
	PresentVertexShader = Prisma->createShader(prisma::shaderDesc(present_vert, caps));
	PresentFragmentShader = Prisma->createShader(prisma::shaderDesc(present_frag, caps));
	if (!VertexShader2D.valid() || !FragmentShader2D.valid() ||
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

	return PresentPipeline.valid() && White.valid();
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
	CNullDriver::endScene();

	flush();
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
	return true;
}


void CPrismaDriver::flush()
{
	if (!Commands.size() && !PendingClearColor && !PendingClearDepth)
		return;

	ensureFrame();
	bool ready = ensureBackBuffer();
	if (ready && Commands.size())
		ready = updateStream(VertexBuffer, VertexCapacity, prisma::BufferUsage::Vertex, Vertices.const_pointer(), Vertices.size()) &&
			updateStream(IndexBuffer, IndexCapacity, prisma::BufferUsage::Index, Indices.const_pointer(), Indices.size()) &&
			updateStream(UniformBuffer, UniformCapacity, prisma::BufferUsage::Uniform, Uniforms.const_pointer(), Uniforms.size());

	if (ready)
	{
		prisma::RenderPassDesc pass;
		pass.colorCount = 1;
		pass.colors[0].texture = BackBuffer;
		pass.depth.texture = DepthBuffer;
		pass.colorLoad = PendingClearColor ? prisma::LoadOp::Clear : prisma::LoadOp::Load;
		pass.depthLoad = PendingClearDepth ? prisma::LoadOp::Clear : prisma::LoadOp::Load;
		pass.stencilLoad = PendingClearStencil ? prisma::LoadOp::Clear : prisma::LoadOp::Load;
		pass.clearColor[0] = ClearColor.getRed() / 255.f;
		pass.clearColor[1] = ClearColor.getGreen() / 255.f;
		pass.clearColor[2] = ClearColor.getBlue() / 255.f;
		pass.clearColor[3] = ClearColor.getAlpha() / 255.f;
		Prisma->beginRenderPass(pass);
		for (u32 i=0; i<Commands.size(); ++i)
		{
			const SCommand& command = Commands[i];
			Prisma->setViewport(command.Viewport);
			Prisma->setScissor(command.Scissor);
			Prisma->bindPipeline(command.Pipeline);
			Prisma->bindVertexBuffer(0, VertexBuffer, command.VertexOffset);
			Prisma->bindIndexBuffer(IndexBuffer);
			Prisma->bindUniformBuffer(0, UniformBuffer, command.UniformOffset, sizeof(SDrawUniforms));
			Prisma->bindTexture(0, command.Texture, command.Sampler);
			Prisma->drawIndexed(command.IndexCount, command.FirstIndex);
		}
		Prisma->endRenderPass();
		PendingClearColor = PendingClearDepth = PendingClearStencil = false;
	}

	Commands.set_used(0);
	Vertices.set_used(0);
	Indices.set_used(0);
	Uniforms.set_used(0);
	++PassSerial;
}


void CPrismaDriver::flushIfRecorded(const CPrismaTexture* texture)
{
	if (texture->RecordedSerial == PassSerial && Commands.size())
		flush();
}


void CPrismaDriver::releaseTexture(CPrismaTexture* texture)
{
	flushIfRecorded(texture);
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

	prisma::PipelineDesc desc;
	desc.vertexShader = VertexShader2D;
	desc.fragmentShader = FragmentShader2D;
	desc.topology = (prisma::Topology)key.Topology;

	// the three vertex types begin like S3DVertex
	desc.attributes[0].location = 0;
	desc.attributes[0].format = prisma::VertexFormat::Float3;
	desc.attributes[0].offset = 0;
	desc.attributes[1].location = 2;
	desc.attributes[1].format = prisma::VertexFormat::UByte4Norm;
	desc.attributes[1].offset = 24;
	desc.attributes[2].location = 3;
	desc.attributes[2].format = prisma::VertexFormat::Float2;
	desc.attributes[2].offset = 28;
	desc.attributeCount = 3;
	desc.vertexBuffers[0].stride = getVertexPitchFromType((E_VERTEX_TYPE)key.VertexType);
	desc.vertexBufferCount = 1;

	desc.targets.window = false;
	desc.targets.colors[0] = prisma::TextureFormat::RGBA8;
	desc.targets.colorCount = 1;
	desc.targets.depth = prisma::TextureFormat::Depth24Stencil8;

	desc.uniformBlocks[0] = { "Draw", 0 };
	desc.uniformBlockCount = 1;
	desc.textures[0] = { "uTexture", 0 };
	desc.textureCount = 1;

	desc.depthTest = false;
	desc.depthWrite = false;
	desc.blend = key.Blend != 0;
	desc.srcColor = prisma::BlendFactor::SrcAlpha;
	desc.dstColor = prisma::BlendFactor::OneMinusSrcAlpha;
	desc.srcAlpha = prisma::BlendFactor::SrcAlpha;
	desc.dstAlpha = prisma::BlendFactor::OneMinusSrcAlpha;
	desc.colorMask = key.ColorMask;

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

	const bool textureAlpha = state.TextureAlpha && state.Texture;
	E_ALPHA_SOURCE source = EAS_MODULATE_BOTH;
	if (state.Texture && textureAlpha != state.ColorAlpha)
		source = textureAlpha ? EAS_TEXTURE_ONLY : (state.ColorAlpha ? EAS_COLOR_ONLY : EAS_MODULATE_BOTH);
	const bool blend = textureAlpha || state.ColorAlpha;

	SPipelineKey key;
	memset(&key, 0, sizeof(key));
	key.VertexType = (u8)vType;
	key.Topology = (u8)topology;
	key.Blend = blend ? 1 : 0;
	const u8 mask = OverrideMaterial2DEnabled ? OverrideMaterial2D.ColorMask : (u8)ECP_ALL;
	key.ColorMask = ((mask & ECP_RED) ? prisma::kColorRed : 0) | ((mask & ECP_GREEN) ? prisma::kColorGreen : 0) |
		((mask & ECP_BLUE) ? prisma::kColorBlue : 0) | ((mask & ECP_ALPHA) ? prisma::kColorAlpha : 0);

	// pixels from the top left to clip space, moved by 0.375 as the OpenGL driver does
	SDrawUniforms uniforms;
	core::matrix4 projection(core::matrix4::EM4CONST_NOTHING);
	projection.buildProjectionMatrixOrthoLH(f32(size.Width), f32(-(s32)size.Height), -1.0f, 1.0f);
	projection.setTranslation(core::vector3df(-1,1,0));
	core::matrix4 shift;
	shift.setTranslation(core::vector3df(0.375f, 0.375f, 0.f));
	const core::matrix4 transform = projection * shift;
	memcpy(uniforms.Transform, transform.pointer(), sizeof(uniforms.Transform));
	uniforms.Params[0] = (f32)source;
	uniforms.Params[1] = blend ? 1.f : 0.f;
	uniforms.Params[2] = core::max_(1.f, OverrideMaterial2DEnabled ? OverrideMaterial2D.Thickness : 1.f);
	uniforms.Params[3] = 0.f;

	SCommand command;
	command.Pipeline = getPipeline(key);
	command.Texture = state.Texture ? state.Texture->getHandle() : White;
	command.Sampler = getSampler(state.Texture);
	command.Topology = topology;
	command.Viewport.x = (f32)ViewPort.UpperLeftCorner.X;
	command.Viewport.y = (f32)ViewPort.UpperLeftCorner.Y;
	command.Viewport.width = (f32)ViewPort.getWidth();
	command.Viewport.height = (f32)ViewPort.getHeight();
	command.Scissor.width = size.Width;
	command.Scissor.height = size.Height;
	if (state.Scissor)
	{
		command.Scissor.x = state.Scissor->UpperLeftCorner.X;
		command.Scissor.y = state.Scissor->UpperLeftCorner.Y;
		command.Scissor.width = (u32)core::max_(0, state.Scissor->getWidth());
		command.Scissor.height = (u32)core::max_(0, state.Scissor->getHeight());
	}
	command.Stride = getVertexPitchFromType(vType);

	if (state.Texture)
		state.Texture->RecordedSerial = PassSerial;

	const u32 alignment = core::max_(Prisma->caps().uniformBufferOffsetAlignment, 16u);
	SCommand* last = Commands.size() ? &Commands[Commands.size()-1] : 0;
	if (last && memcmp(Uniforms.const_pointer() + last->UniformOffset, &uniforms, sizeof(uniforms)) == 0)
		command.UniformOffset = last->UniformOffset;
	else
		memcpy(append(Uniforms, sizeof(uniforms), alignment, command.UniformOffset), &uniforms, sizeof(uniforms));

	const u32 vertexBytes = vertexCount * command.Stride;
	memcpy(append(Vertices, vertexBytes, 4, command.VertexOffset), vertices, vertexBytes);

	// draws with the same state become one
	const bool list = topology == prisma::Topology::Triangles || topology == prisma::Topology::Lines ||
		topology == prisma::Topology::Points;
	const bool merge = list && last && last->Pipeline == command.Pipeline && last->Texture == command.Texture &&
		last->Sampler == command.Sampler && last->UniformOffset == command.UniformOffset &&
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

	const u16* indices16 = static_cast<const u16*>(indexList);
	const u32* indices32 = static_cast<const u32*>(indexList);
	#define IRR_INDEX(i) (iType == EIT_16BIT ? (u32)indices16[i] : indices32[i])

	core::array<u32>& out = IndexScratch;
	out.set_used(0);
	prisma::Topology topology = prisma::Topology::Triangles;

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
				out.push_back(IRR_INDEX(0));
				out.push_back(IRR_INDEX(i-1));
				out.push_back(IRR_INDEX(i));
			}
		}
		break;
	}
	#undef IRR_INDEX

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

	record(vertices, vertexCount, vType, out.const_pointer(), out.size(), topology, state);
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
	case EVDF_ALPHA_TO_COVERAGE:
		return true;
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
}


void CPrismaDriver::removeTexture(ITexture* texture)
{
	for (u32 i=0; i<MATERIAL_MAX_TEXTURES; ++i)
		if (Material.getTexture(i) == texture)
			Material.setTexture(i, 0);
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
