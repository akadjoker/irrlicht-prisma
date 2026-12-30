// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#ifndef __C_PRISMA_DRIVER_H_INCLUDED__
#define __C_PRISMA_DRIVER_H_INCLUDED__

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "CNullDriver.h"
#include "SIrrCreationParameters.h"
#include "prisma/rhi/Driver.h"

namespace irr
{
namespace video
{

class CPrismaTexture;

//! Video driver on prisma.
/** Irrlicht changes state and draws from CPU memory at any moment, while prisma
takes no uploads inside a render pass and keeps state in pipelines. So a draw is
only recorded, with its vertices, indices and uniforms, and flush() uploads all
of it and replays it in one pass. The frame is drawn into a texture which
endScene copies to the window, so it can be read back at any time. prisma keeps
the bottom row first in a texture that was drawn to, createScreenShot turns it. */
class CPrismaDriver : public CNullDriver
{
public:

	CPrismaDriver(const SIrrlichtCreationParameters& params, io::IFileSystem* io,
		const core::dimension2d<u32>& screenSize);

	virtual ~CPrismaDriver();

	bool initDriver(const prisma::DriverDesc& desc);

	virtual bool beginScene(bool backBuffer=true, bool zBuffer=true,
			SColor color=SColor(255,0,0,0),
			const SExposedVideoData& videoData=SExposedVideoData(),
			core::rect<s32>* sourceRect=0);

	virtual bool endScene();

	virtual bool queryFeature(E_VIDEO_DRIVER_FEATURE feature) const;

	virtual void setTransform(E_TRANSFORMATION_STATE state, const core::matrix4& mat);

	virtual const core::matrix4& getTransform(E_TRANSFORMATION_STATE state) const;

	virtual void setMaterial(const SMaterial& material);

	virtual void setViewPort(const core::rect<s32>& area);

	virtual void removeTexture(ITexture* texture);

	virtual void draw2DVertexPrimitiveList(const void* vertices, u32 vertexCount,
			const void* indexList, u32 primitiveCount,
			E_VERTEX_TYPE vType, scene::E_PRIMITIVE_TYPE pType, E_INDEX_TYPE iType);

	using CNullDriver::draw2DImage;

	virtual void draw2DImage(const video::ITexture* texture, const core::position2d<s32>& destPos,
		const core::rect<s32>& sourceRect, const core::rect<s32>* clipRect = 0,
		SColor color=SColor(255,255,255,255), bool useAlphaChannelOfTexture=false);

	virtual void draw2DImage(const video::ITexture* texture, const core::rect<s32>& destRect,
		const core::rect<s32>& sourceRect, const core::rect<s32>* clipRect = 0,
		const video::SColor* const colors=0, bool useAlphaChannelOfTexture=false);

	virtual void draw2DRectangle(SColor color, const core::rect<s32>& pos, const core::rect<s32>* clip = 0);

	virtual void draw2DRectangle(const core::rect<s32>& pos,
		SColor colorLeftUp, SColor colorRightUp, SColor colorLeftDown, SColor colorRightDown,
		const core::rect<s32>* clip = 0);

	virtual void draw2DLine(const core::position2d<s32>& start,
				const core::position2d<s32>& end,
				SColor color=SColor(255,255,255,255));

	virtual void drawPixel(u32 x, u32 y, const SColor & color);

	virtual void clearZBuffer();

	virtual IImage* createScreenShot(video::ECOLOR_FORMAT format=video::ECF_UNKNOWN, video::E_RENDER_TARGET target=video::ERT_FRAME_BUFFER);

	virtual void OnResize(const core::dimension2d<u32>& size);

	virtual const wchar_t* getName() const;

	virtual E_DRIVER_TYPE getDriverType() const;

	virtual ECOLOR_FORMAT getColorFormat() const;

	virtual u32 getMaximalPrimitiveCount() const;

	virtual core::dimension2du getMaxTextureSize() const;

	prisma::Driver* getPrisma() const { return Prisma; }

	//! replays the recorded draws
	void flush();

	//! flush() when the pass being recorded samples the texture
	void flushIfRecorded(const CPrismaTexture* texture);

	void releaseTexture(CPrismaTexture* texture);

	//! frames presented so far
	u32 getFrameCount() const { return FrameCount; }

	void setVSync(bool enabled);

protected:

	virtual video::ITexture* createDeviceDependentTexture(IImage* surface, const io::path& name, void* mipmapData=0);

private:

	//! uniform block of the shaders
	struct SDrawUniforms
	{
		f32 Transform[16];
		//! alpha source, alpha test, point size, unused
		f32 Params[4];
	};

	//! everything that is part of a pipeline; bytes, so that two keys compare
	struct SPipelineKey
	{
		u8 VertexType;
		u8 Topology;
		u8 Blend;
		u8 ColorMask;

		bool operator<(const SPipelineKey& other) const
		{
			return memcmp(this, &other, sizeof(SPipelineKey)) < 0;
		}
		bool operator==(const SPipelineKey& other) const
		{
			return memcmp(this, &other, sizeof(SPipelineKey)) == 0;
		}
	};

	struct SCommand
	{
		prisma::PipelineHandle Pipeline;
		prisma::TextureHandle Texture;
		prisma::SamplerHandle Sampler;
		prisma::Viewport Viewport;
		prisma::Rect Scissor;
		prisma::Topology Topology;
		u32 Stride;
		u32 VertexOffset;
		u32 UniformOffset;
		u32 FirstIndex;
		u32 IndexCount;
	};

	struct SState2D
	{
		SState2D() : Texture(0), Scissor(0), ColorAlpha(false), TextureAlpha(false) {}

		const CPrismaTexture* Texture;
		const core::rect<s32>* Scissor;
		bool ColorAlpha;
		bool TextureAlpha;
	};

	enum E_ALPHA_SOURCE
	{
		EAS_MODULATE_BOTH = 0,
		EAS_TEXTURE_ONLY,
		EAS_COLOR_ONLY
	};

	bool createResources();
	void destroyBackBuffer();
	bool ensureBackBuffer();
	void ensureFrame();

	const CPrismaTexture* ownTexture(const video::ITexture* texture) const;

	//! records one draw, vertices are copied
	void record(const void* vertices, u32 vertexCount, E_VERTEX_TYPE vType,
		const u32* indices, u32 indexCount, prisma::Topology topology, const SState2D& state);

	void recordQuad(const S3DVertex* corners, const SState2D& state);

	prisma::PipelineHandle getPipeline(const SPipelineKey& key);
	prisma::SamplerHandle getSampler(const CPrismaTexture* texture);
	bool updateStream(prisma::BufferHandle& buffer, u32& capacity, prisma::BufferUsage usage, const void* data, u32 size);

	static u8* append(core::array<u8>& array, u32 size, u32 alignment, u32& offset);

	SIrrlichtCreationParameters Params;
	core::stringw Name;
	prisma::Driver* Prisma;

	core::matrix4 Matrices[ETS_COUNT];
	SMaterial Material;

	core::array<SCommand> Commands;
	core::array<u8> Vertices;
	core::array<u8> Indices;
	core::array<u8> Uniforms;
	core::array<u32> IndexScratch;

	prisma::BufferHandle VertexBuffer;
	prisma::BufferHandle IndexBuffer;
	prisma::BufferHandle UniformBuffer;
	u32 VertexCapacity;
	u32 IndexCapacity;
	u32 UniformCapacity;

	prisma::ShaderHandle VertexShader2D;
	prisma::ShaderHandle FragmentShader2D;
	prisma::ShaderHandle PresentVertexShader;
	prisma::ShaderHandle PresentFragmentShader;
	prisma::PipelineHandle PresentPipeline;
	core::map<SPipelineKey, prisma::PipelineHandle> Pipelines;
	core::map<u32, prisma::SamplerHandle> Samplers;
	prisma::TextureHandle White;

	prisma::TextureHandle BackBuffer;
	prisma::TextureHandle DepthBuffer;
	core::dimension2d<u32> BackBufferSize;

	bool PendingClearColor;
	bool PendingClearDepth;
	bool PendingClearStencil;
	SColor ClearColor;
	bool FrameOpen;
	u32 PassSerial;
	u32 FrameCount;
};

//! returns 0 when the backend cannot be created
CPrismaDriver* createPrismaDriver(const SIrrlichtCreationParameters& params, io::IFileSystem* io,
	const core::dimension2d<u32>& screenSize, const prisma::DriverDesc& desc);

} // end namespace video
} // end namespace irr

#endif // _IRR_COMPILE_WITH_PRISMA_
#endif
