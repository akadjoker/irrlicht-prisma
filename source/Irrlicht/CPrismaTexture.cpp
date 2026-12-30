// This file is part of the "Irrlicht Engine".
// For conditions of distribution and use, see copyright notice in irrlicht.h

#include "IrrCompileConfig.h"

#ifdef _IRR_COMPILE_WITH_PRISMA_

#include "CPrismaTexture.h"
#include "CPrismaDriver.h"
#include "CColorConverter.h"
#include "os.h"

namespace irr
{
namespace video
{

namespace
{
	prisma::TextureFormat toPrismaFormat(ECOLOR_FORMAT format)
	{
		switch (format)
		{
		case ECF_R16F: return prisma::TextureFormat::R16F;
		case ECF_G16R16F: return prisma::TextureFormat::RG16F;
		case ECF_A16B16G16R16F: return prisma::TextureFormat::RGBA16F;
		case ECF_R32F: return prisma::TextureFormat::R32F;
		case ECF_G32R32F: return prisma::TextureFormat::RG32F;
		case ECF_A32B32G32R32F: return prisma::TextureFormat::RGBA32F;
		default: return prisma::TextureFormat::RGBA8;
		}
	}
}


CPrismaTexture::CPrismaTexture(IImage* origImage, const io::path& name, void* mipmapData, CPrismaDriver* driver)
	: ITexture(name), RecordedSerial(0), ColorFormat(ECF_A8R8G8B8), Driver(driver), Image(0), MipImage(0),
	MipLevelCount(1), MipLevelStored(0), HasMipMaps(true), AutomaticMipmapUpdate(false), ReadOnlyLock(false),
	IsRenderTarget(false)
{
	#ifdef _DEBUG
	setDebugName("CPrismaTexture");
	#endif

	HasMipMaps = Driver->getTextureCreationFlag(ETCF_CREATE_MIP_MAPS);

	ImageSize = origImage->getDimension();
	if (!ImageSize.Width || !ImageSize.Height)
	{
		os::Printer::log("Invalid size of image for texture.", ELL_ERROR);
		return;
	}

	const u32 maxSize = Driver->getMaxTextureSize().Width;
	const f32 ratio = (f32)ImageSize.Width/(f32)ImageSize.Height;
	if ((ImageSize.Width>maxSize) && (ratio >= 1.0f))
	{
		ImageSize.Width = maxSize;
		ImageSize.Height = (u32)(maxSize/ratio);
	}
	else if (ImageSize.Height>maxSize)
	{
		ImageSize.Height = maxSize;
		ImageSize.Width = (u32)(maxSize*ratio);
	}
	TextureSize = ImageSize;
	ColorFormat = getBestColorFormat(origImage->getColorFormat());

	Image = Driver->createImage(ColorFormat, TextureSize);
	if (origImage->getDimension() == TextureSize)
		origImage->copyTo(Image);
	else
		origImage->copyToScaling(Image);

	createHandle();
	uploadTexture(true, mipmapData);
}


CPrismaTexture::CPrismaTexture(const core::dimension2d<u32>& size, const io::path& name,
		ECOLOR_FORMAT format, CPrismaDriver* driver)
	: ITexture(name), RecordedSerial(0), ImageSize(size), TextureSize(size), ColorFormat(format), Driver(driver),
	Image(0), MipImage(0), MipLevelCount(1), MipLevelStored(0), HasMipMaps(false), AutomaticMipmapUpdate(false),
	ReadOnlyLock(false), IsRenderTarget(true)
{
	#ifdef _DEBUG
	setDebugName("CPrismaTexture");
	#endif

	if (ECF_UNKNOWN == ColorFormat)
		ColorFormat = getBestColorFormat(Driver->getColorFormat());

	createHandle();
	if (Handle.valid())
		DepthBuffer = Driver->grabDepthBuffer(TextureSize);
}


CPrismaTexture::~CPrismaTexture()
{
	if (DepthBuffer.valid())
		Driver->dropDepthBuffer(DepthBuffer);
	if (Handle.valid())
		Driver->releaseTexture(this);
	if (Image)
		Image->drop();
	if (MipImage)
		MipImage->drop();
}


ECOLOR_FORMAT CPrismaTexture::getBestColorFormat(ECOLOR_FORMAT format)
{
	ECOLOR_FORMAT destFormat = ECF_A8R8G8B8;
	switch (format)
	{
		case ECF_A1R5G5B5:
		case ECF_R5G6B5:
			if (!Driver->getTextureCreationFlag(ETCF_ALWAYS_32_BIT))
				destFormat = ECF_A1R5G5B5;
		break;
		case ECF_A8R8G8B8:
		case ECF_R8G8B8:
			if (Driver->getTextureCreationFlag(ETCF_ALWAYS_16_BIT) ||
					Driver->getTextureCreationFlag(ETCF_OPTIMIZED_FOR_SPEED))
				destFormat = ECF_A1R5G5B5;
		break;
		case ECF_R16F:
		case ECF_G16R16F:
		case ECF_A16B16G16R16F:
		case ECF_R32F:
		case ECF_G32R32F:
		case ECF_A32B32G32R32F:
			return format;
		default:
		break;
	}
	if (Driver->getTextureCreationFlag(ETCF_NO_ALPHA_CHANNEL))
	{
		switch (destFormat)
		{
			case ECF_A1R5G5B5:
				destFormat = ECF_R5G6B5;
			break;
			case ECF_A8R8G8B8:
				destFormat = ECF_R8G8B8;
			break;
			default:
			break;
		}
	}
	return destFormat;
}


prisma::TextureFormat CPrismaTexture::getFormat() const
{
	return toPrismaFormat(ColorFormat);
}


core::dimension2d<u32> CPrismaTexture::getLevelSize(u32 level) const
{
	return core::dimension2d<u32>(core::max_(TextureSize.Width >> level, 1u),
		core::max_(TextureSize.Height >> level, 1u));
}


void CPrismaTexture::createHandle()
{
	MipLevelCount = 1;
	if (HasMipMaps)
		for (u32 size=core::max_(TextureSize.Width, TextureSize.Height); size>1; size>>=1)
			++MipLevelCount;

	prisma::TextureDesc desc;
	desc.format = toPrismaFormat(ColorFormat);
	desc.width = TextureSize.Width;
	desc.height = TextureSize.Height;
	desc.mipLevels = MipLevelCount;
	if (IsRenderTarget)
		desc.usage = prisma::kTextureRenderTarget | prisma::kTextureSampled;
	Handle = Driver->getPrisma()->createTexture(desc);
	if (!Handle.valid())
		os::Printer::log("Could not create texture", ELL_ERROR);
}


//! uploads data in ColorFormat to one level
void CPrismaTexture::uploadLevel(u32 level, const void* data, const core::dimension2d<u32>& size)
{
	const u32 pixels = size.Width * size.Height;
	if (toPrismaFormat(ColorFormat) != prisma::TextureFormat::RGBA8)
	{
		Driver->getPrisma()->updateTexture(Handle, level, 0, data);
		return;
	}

	core::array<u32> converted;
	converted.set_used(pixels);
	CColorConverter::convert_viaFormat(data, ColorFormat, pixels, converted.pointer(), ECF_A8R8G8B8);
	// ARGB words to the RGBA bytes of the texture
	for (u32 i=0; i<pixels; ++i)
	{
		const u32 c = converted[i];
		converted[i] = (c & 0xff00ff00) | ((c >> 16) & 0xff) | ((c & 0xff) << 16);
	}
	Driver->getPrisma()->updateTexture(Handle, level, 0, converted.const_pointer());
}


void CPrismaTexture::uploadTexture(bool newTexture, void* mipmapData, u32 level)
{
	IImage* image = level ? MipImage : Image;
	if (!image || !Handle.valid() || level >= MipLevelCount)
		return;

	Driver->syncTexture(this);

	if (!level && newTexture)
		AutomaticMipmapUpdate = HasMipMaps && !mipmapData;

	uploadLevel(level, image->lock(), image->getDimension());
	image->unlock();

	if (AutomaticMipmapUpdate && MipLevelCount > 1)
		Driver->getPrisma()->generateMipmaps(Handle);
	else if (!level && newTexture && mipmapData)
		regenerateMipMapLevels(mipmapData);
}


void* CPrismaTexture::lock(E_TEXTURE_LOCK_MODE mode, u32 mipmapLevel)
{
	if (mipmapLevel >= MipLevelCount && mipmapLevel)
		return 0;

	ReadOnlyLock |= (mode==ETLM_READ_ONLY);
	MipLevelStored = mipmapLevel;
	if (!ReadOnlyLock && mipmapLevel)
		AutomaticMipmapUpdate = false;

	// the contents of a render target are on the GPU
	if (IsRenderTarget)
	{
		if (toPrismaFormat(ColorFormat) != prisma::TextureFormat::RGBA8 || !Handle.valid())
		{
			os::Printer::log("Cannot lock a floating point render target", ELL_WARNING);
			return 0;
		}
		if (!Image)
			Image = Driver->createImage(ColorFormat, TextureSize);
		if (mode != ETLM_WRITE_ONLY)
			readRenderTarget();
		return Image->lock();
	}

	if (!mipmapLevel)
		return Image ? Image->lock() : 0;

	if (MipImage)
		MipImage->drop();
	const core::dimension2d<u32> size = getLevelSize(mipmapLevel);
	MipImage = Driver->createImage(ECF_A8R8G8B8, size);

	if (mode != ETLM_WRITE_ONLY && toPrismaFormat(ColorFormat) == prisma::TextureFormat::RGBA8)
	{
		u32* pixels = static_cast<u32*>(MipImage->lock());
		prisma::RenderTarget source;
		source.texture = Handle;
		source.mip = mipmapLevel;
		prisma::Rect rect;
		rect.width = size.Width;
		rect.height = size.Height;
		Driver->syncTexture(this);
		if (Driver->getPrisma()->readPixels(source, rect, pixels))
		{
			for (u32 i=0; i<size.Width*size.Height; ++i)
			{
				const u32 c = pixels[i];
				pixels[i] = (c & 0xff00ff00) | ((c >> 16) & 0xff) | ((c & 0xff) << 16);
			}
		}
		MipImage->unlock();
	}
	return MipImage->lock();
}


//! reads the drawn pixels of a render target into Image
void CPrismaTexture::readRenderTarget()
{
	Driver->syncTexture(this);

	const u32 pixels = TextureSize.Width * TextureSize.Height;
	core::array<u32> data;
	data.set_used(pixels);
	prisma::RenderTarget source;
	source.texture = Handle;
	prisma::Rect rect;
	rect.width = TextureSize.Width;
	rect.height = TextureSize.Height;
	if (!Driver->getPrisma()->readPixels(source, rect, data.pointer()))
		return;

	// RGBA bytes to ARGB words
	for (u32 i=0; i<pixels; ++i)
	{
		const u32 c = data[i];
		data[i] = (c & 0xff00ff00) | ((c >> 16) & 0xff) | ((c & 0xff) << 16);
	}
	CColorConverter::convert_viaFormat(data.const_pointer(), ECF_A8R8G8B8, pixels, Image->lock(), ColorFormat);
	Image->unlock();
}


void CPrismaTexture::unlock()
{
	IImage* image = MipImage ? MipImage : Image;
	if (!image)
		return;
	image->unlock();
	if (!ReadOnlyLock)
	{
		if (MipImage && MipImage->getColorFormat() != ColorFormat)
		{
			// the level was locked as A8R8G8B8, uploadLevel takes ColorFormat
			IImage* converted = Driver->createImage(ColorFormat, MipImage->getDimension());
			MipImage->copyTo(converted);
			MipImage->drop();
			MipImage = converted;
		}
		uploadTexture(false, 0, MipLevelStored);
	}
	ReadOnlyLock = false;
	if (MipImage)
	{
		MipImage->drop();
		MipImage = 0;
	}
}


const core::dimension2d<u32>& CPrismaTexture::getOriginalSize() const
{
	return ImageSize;
}


const core::dimension2d<u32>& CPrismaTexture::getSize() const
{
	return TextureSize;
}


E_DRIVER_TYPE CPrismaTexture::getDriverType() const
{
	return Driver->getDriverType();
}


ECOLOR_FORMAT CPrismaTexture::getColorFormat() const
{
	return ColorFormat;
}


u32 CPrismaTexture::getPitch() const
{
	if (Image)
		return Image->getPitch();
	if (IsRenderTarget)
		return TextureSize.Width * IImage::getBitsPerPixelFromFormat(ColorFormat) / 8;
	return 0;
}


bool CPrismaTexture::hasMipMaps() const
{
	return HasMipMaps;
}


void CPrismaTexture::regenerateMipMapLevels(void* mipmapData)
{
	if ((AutomaticMipmapUpdate && !mipmapData) || !HasMipMaps || !Image || !Handle.valid())
		return;
	if (MipLevelCount < 2)
		return;

	Driver->syncTexture(this);

	const u32 bpp = Image->getBytesPerPixel();
	const u8* source = static_cast<const u8*>(mipmapData);
	core::array<u8> scaled;
	for (u32 level=1; level<MipLevelCount; ++level)
	{
		const core::dimension2d<u32> size = getLevelSize(level);
		if (source)
		{
			uploadLevel(level, source, size);
			source += size.Width*size.Height*bpp;
		}
		else
		{
			scaled.set_used(size.Width*size.Height*bpp);
			Image->copyToScaling(scaled.pointer(), size.Width, size.Height, ColorFormat);
			uploadLevel(level, scaled.const_pointer(), size);
		}
	}
}


} // end namespace video
} // end namespace irr

#endif // _IRR_COMPILE_WITH_PRISMA_
