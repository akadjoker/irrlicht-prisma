// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#ifndef __C_PRISMA_TEXTURE_H_INCLUDED__
#define __C_PRISMA_TEXTURE_H_INCLUDED__

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "ITexture.h"
#include "IImage.h"
#include "prisma/rhi/Types.h"

namespace irr
{
namespace video
{

class CPrismaDriver;

//! A texture of the prisma driver, with the behaviour of COpenGLTexture.
/** Row 0 of the data is at v = 0: an image is uploaded and read back with its
top row first, on every backend. That holds for a render target too: the driver
draws into one upside down in clip space, so it needs no flipping anywhere else. */
class CPrismaTexture : public ITexture
{
public:

	CPrismaTexture(IImage* surface, const io::path& name, void* mipmapData, CPrismaDriver* driver);

	//! a texture to draw into, made by addRenderTargetTexture
	CPrismaTexture(const core::dimension2d<u32>& size, const io::path& name, ECOLOR_FORMAT format,
		CPrismaDriver* driver);

	virtual ~CPrismaTexture();

	virtual void* lock(E_TEXTURE_LOCK_MODE mode=ETLM_READ_WRITE, u32 mipmapLevel=0);

	virtual void unlock();

	virtual const core::dimension2d<u32>& getOriginalSize() const;

	virtual const core::dimension2d<u32>& getSize() const;

	virtual E_DRIVER_TYPE getDriverType() const;

	virtual ECOLOR_FORMAT getColorFormat() const;

	virtual u32 getPitch() const;

	virtual bool hasMipMaps() const;

	virtual void regenerateMipMapLevels(void* mipmapData=0);

	virtual bool isRenderTarget() const { return IsRenderTarget; }

	prisma::TextureHandle getHandle() const { return Handle; }

	prisma::TextureFormat getFormat() const;

	//! the depth and stencil buffer of a render target
	prisma::TextureHandle getDepthBuffer() const { return DepthBuffer; }

	//! the last pass which recorded a draw with this texture
	mutable u32 RecordedSerial;

private:

	ECOLOR_FORMAT getBestColorFormat(ECOLOR_FORMAT format);
	void createHandle();
	void readRenderTarget();
	void uploadTexture(bool newTexture, void* mipmapData, u32 level=0);
	void uploadLevel(u32 level, const void* data, const core::dimension2d<u32>& size);
	core::dimension2d<u32> getLevelSize(u32 level) const;

	core::dimension2d<u32> ImageSize;
	core::dimension2d<u32> TextureSize;
	ECOLOR_FORMAT ColorFormat;
	CPrismaDriver* Driver;
	IImage* Image;
	IImage* MipImage;
	prisma::TextureHandle Handle;

	u32 MipLevelCount;
	u8 MipLevelStored;
	bool HasMipMaps;
	bool AutomaticMipmapUpdate;
	bool ReadOnlyLock;
	bool IsRenderTarget;
	prisma::TextureHandle DepthBuffer;
};

} // end namespace video
} // end namespace irr

#endif // _IRR_COMPILE_WITH_PRISMA_
#endif
