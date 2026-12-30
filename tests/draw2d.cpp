// Draws with every 2d function of the video driver in known places and reads the
// picture back. Runs headless, the backend comes from IRR_BACKEND.

#include <irrlicht.h>
#include <stdio.h>
#include <stdlib.h>

using namespace irr;
using core::rect;
using core::position2d;
using video::SColor;

namespace
{
	int Failures = 0;
	const SColor Background(255, 10, 20, 30);
	const SColor Red(255, 255, 0, 0);
	const SColor Green(255, 0, 255, 0);
	const SColor Blue(255, 0, 0, 255);
	const SColor White(255, 255, 255, 255);
	const SColor Key(255, 255, 0, 255);

	void check(video::IImage* shot, s32 x, s32 y, SColor want, const char* what, s32 tolerance=2)
	{
		const SColor got = shot->getPixel(x, y);
		if (abs((s32)got.getRed() - (s32)want.getRed()) <= tolerance &&
			abs((s32)got.getGreen() - (s32)want.getGreen()) <= tolerance &&
			abs((s32)got.getBlue() - (s32)want.getBlue()) <= tolerance)
			return;
		printf("FAIL %s: pixel %d,%d is %u %u %u, expected %u %u %u\n", what, x, y,
			got.getRed(), got.getGreen(), got.getBlue(), want.getRed(), want.getGreen(), want.getBlue());
		++Failures;
	}

	void expect(bool ok, const char* what)
	{
		if (ok)
			return;
		printf("FAIL %s\n", what);
		++Failures;
	}

	//! 16x16: red, green on top, blue, white below, one black pixel at 1,2
	video::IImage* createPattern(video::IVideoDriver* driver)
	{
		video::IImage* image = driver->createImage(video::ECF_A8R8G8B8, core::dimension2du(16, 16));
		for (u32 y=0; y<16; ++y)
			for (u32 x=0; x<16; ++x)
				image->setPixel(x, y, y < 8 ? (x < 8 ? Red : Green) : (x < 8 ? Blue : White));
		image->setPixel(1, 2, SColor(255, 0, 0, 0));
		return image;
	}
}

int main()
{
	IrrlichtDevice* device = createDevice(video::EDT_PRISMA_VULKAN, core::dimension2du(320, 240));
	if (!device)
	{
		printf("FAIL no device\n");
		return 1;
	}
	video::IVideoDriver* driver = device->getVideoDriver();
	printf("driver: %ls\n", driver->getName());

	video::IImage* pattern = createPattern(driver);
	video::ITexture* texture = driver->addTexture("pattern", pattern);

	// left half opaque green, right half the colour which becomes transparent
	video::IImage* keyed = driver->createImage(video::ECF_A8R8G8B8, core::dimension2du(16, 16));
	for (u32 y=0; y<16; ++y)
		for (u32 x=0; x<16; ++x)
			keyed->setPixel(x, y, x < 8 ? Green : Key);
	video::ITexture* keyTexture = driver->addTexture("keyed", keyed);
	driver->makeColorKeyTexture(keyTexture, Key);

	// white with an alpha of one half
	video::IImage* half = driver->createImage(video::ECF_A8R8G8B8, core::dimension2du(16, 16));
	half->fill(SColor(128, 255, 255, 255));
	video::ITexture* halfTexture = driver->addTexture("half", half);

	video::ITexture* changing = driver->addTexture("changing", pattern);
	video::ITexture* removed = driver->addTexture("removed", pattern);

	expect(texture && keyTexture && halfTexture && changing && removed, "addTexture");
	expect(texture->getOriginalSize() == core::dimension2du(16, 16), "texture size");
	expect(texture->hasMipMaps(), "texture has mipmaps");

	const rect<s32> whole(0, 0, 16, 16);

	device->run();
	expect(driver->beginScene(true, true, Background), "beginScene");

	driver->draw2DRectangle(SColor(255, 200, 100, 50), rect<s32>(10, 10, 30, 30));
	driver->draw2DRectangle(rect<s32>(40, 10, 140, 30), SColor(255,0,0,0), White,
		SColor(255,0,0,0), White);
	const rect<s32> rectClip(150, 10, 160, 30);
	driver->draw2DRectangle(Red, rect<s32>(150, 10, 180, 30), &rectClip);
	driver->draw2DRectangle(SColor(128, 255, 255, 255), rect<s32>(190, 10, 210, 30));
	driver->draw2DRectangleOutline(rect<s32>(220, 10, 250, 30), Green);

	driver->draw2DLine(position2d<s32>(10, 40), position2d<s32>(60, 40), Red);
	driver->draw2DLine(position2d<s32>(70, 35), position2d<s32>(70, 55), Green);
	driver->drawPixel(100, 45, Blue);
	driver->draw2DPolygon(position2d<s32>(130, 50), 10.f, White, 4);

	// images, 1:1 at 10,60
	driver->draw2DImage(texture, position2d<s32>(10, 60));
	driver->draw2DImage(keyTexture, position2d<s32>(30, 60), whole, 0, White, true);
	driver->draw2DImage(keyTexture, position2d<s32>(50, 60), whole, 0, White, false);
	driver->draw2DImage(halfTexture, position2d<s32>(70, 60), whole, 0, White, true);
	driver->draw2DImage(texture, position2d<s32>(90, 60), rect<s32>(8, 8, 16, 16), 0,
		SColor(255, 128, 255, 0));
	const rect<s32> imageClip(110, 60, 118, 68);
	driver->draw2DImage(texture, position2d<s32>(110, 60), whole, &imageClip);
	driver->draw2DImage(texture, position2d<s32>(-8, 200), whole);

	// scaled, and with a colour for every corner
	driver->draw2DImage(texture, rect<s32>(10, 90, 42, 122), rect<s32>(8, 0, 16, 8));
	const SColor corners[4] = { Red, Red, Red, Red };
	driver->draw2DImage(texture, rect<s32>(50, 90, 82, 122), rect<s32>(8, 8, 16, 16), 0, corners);

	core::array<position2d<s32> > positions;
	core::array<rect<s32> > sources;
	positions.push_back(position2d<s32>(10, 130));
	sources.push_back(rect<s32>(0, 0, 8, 8));
	positions.push_back(position2d<s32>(20, 130));
	sources.push_back(rect<s32>(8, 0, 16, 8));
	driver->draw2DImageBatch(texture, positions, sources);

	core::array<rect<s32> > cells;
	cells.push_back(rect<s32>(0, 8, 8, 16));
	cells.push_back(rect<s32>(8, 8, 16, 16));
	core::array<s32> indices;
	indices.push_back(1);
	indices.push_back(0);
	driver->draw2DImageBatch(texture, position2d<s32>(40, 130), cells, indices, 2);

	// triangles in pixel coordinates
	const video::S3DVertex vertices[4] =
	{
		video::S3DVertex(10, 150, 0, 0,0,1, Green, 0, 0),
		video::S3DVertex(40, 150, 0, 0,0,1, Green, 1, 0),
		video::S3DVertex(40, 180, 0, 0,0,1, Green, 1, 1),
		video::S3DVertex(10, 180, 0, 0,0,1, Green, 0, 1)
	};
	const u16 triangles[6] = { 0,1,2, 0,2,3 };
	// otherwise they take the texture of the last image, as with OpenGL
	driver->setMaterial(video::SMaterial());
	driver->draw2DVertexPrimitiveList(vertices, 4, triangles, 2);
	video::S3DVertex fan[4];
	for (u32 i=0; i<4; ++i)
	{
		fan[i] = vertices[i];
		fan[i].Pos.X += 40;
		fan[i].Color = Blue;
	}
	const u16 fanIndices[4] = { 0,1,2,3 };
	driver->draw2DVertexPrimitiveList(fan, 4, fanIndices, 2, video::EVT_STANDARD,
		scene::EPT_TRIANGLE_FAN);

	// a texture written after it was drawn: the first draw keeps the old picture
	driver->draw2DImage(changing, position2d<s32>(100, 150));
	u32* texels = (u32*)changing->lock();
	expect(texels != 0, "lock for writing");
	if (texels)
	{
		for (u32 i=0; i<16*16; ++i)
			texels[i] = Blue.color;
		changing->unlock();
	}
	driver->draw2DImage(changing, position2d<s32>(120, 150));

	// and one removed after it was drawn
	driver->draw2DImage(removed, position2d<s32>(140, 150));
	driver->removeTexture(removed);

	driver->setViewPort(rect<s32>(200, 100, 280, 160));
	driver->draw2DRectangle(Red, rect<s32>(0, 0, 320, 240));
	driver->setViewPort(rect<s32>(0, 0, 320, 240));

	expect(driver->endScene(), "endScene");

	video::IImage* shot = driver->createScreenShot();
	expect(shot != 0, "createScreenShot");
	if (!shot)
		return 1;
	expect(shot->getDimension() == core::dimension2du(320, 240), "screenshot size");

	check(shot, 0, 0, Background, "clear");
	check(shot, 319, 239, Background, "clear");

	const SColor orange(255, 200, 100, 50);
	check(shot, 10, 10, orange, "rectangle first pixel");
	check(shot, 29, 29, orange, "rectangle last pixel");
	check(shot, 30, 29, Background, "rectangle right of it");
	check(shot, 9, 10, Background, "rectangle left of it");
	check(shot, 10, 30, Background, "rectangle below it");
	check(shot, 40, 20, SColor(255,1,1,1), "gradient left", 4);
	check(shot, 90, 20, SColor(255,129,129,129), "gradient middle", 4);
	check(shot, 139, 20, SColor(255,253,253,253), "gradient right", 4);
	check(shot, 159, 20, Red, "clipped rectangle inside");
	check(shot, 160, 20, Background, "clipped rectangle outside");
	check(shot, 200, 20, SColor(255,133,138,143), "rectangle with alpha", 3);
	check(shot, 235, 10, Green, "outline top");
	check(shot, 220, 20, Green, "outline left");
	check(shot, 235, 20, Background, "outline is empty");

	check(shot, 10, 40, Red, "line start");
	check(shot, 35, 40, Red, "horizontal line");
	check(shot, 35, 39, Background, "line is thin");
	check(shot, 35, 41, Background, "line is thin");
	check(shot, 70, 45, Green, "vertical line");
	check(shot, 69, 45, Background, "line is thin");
	check(shot, 100, 45, Blue, "drawPixel");
	check(shot, 101, 45, Background, "drawPixel is one pixel");
	check(shot, 135, 45, White, "polygon edge");
	check(shot, 130, 50, Background, "polygon is empty");

	// every pixel against the source: rows and channels in the right order
	{
		int wrong = 0;
		for (u32 y=0; y<16; ++y)
			for (u32 x=0; x<16; ++x)
				if ((shot->getPixel(10+x, 60+y).color & 0xffffff) != (pattern->getPixel(x, y).color & 0xffffff))
					++wrong;
		expect(wrong == 0, "image is its source, pixel by pixel");
		if (wrong)
			check(shot, 11, 62, SColor(255,0,0,0), "black pixel of the pattern");
	}
	check(shot, 32, 68, Green, "colour key, opaque half");
	check(shot, 42, 68, Background, "colour key, transparent half");
	check(shot, 52, 68, Green, "colour key without alpha, left");
	expect((shot->getPixel(62, 68).color & 0xffffff) != (Background.color & 0xffffff),
		"colour key is ignored without the alpha flag");
	check(shot, 78, 68, SColor(255,133,138,143), "alpha channel of the texture", 3);
	check(shot, 94, 64, SColor(255,128,255,0), "image with a colour");
	check(shot, 114, 64, Red, "clipped image inside");
	check(shot, 119, 64, Background, "clipped image right of the clip");
	check(shot, 114, 69, Background, "clipped image below the clip");
	check(shot, 4, 204, Green, "image off the left edge");
	check(shot, 4, 212, White, "image off the left edge");
	check(shot, 26, 106, Green, "scaled image");
	check(shot, 10, 90, Green, "scaled image corner");
	check(shot, 41, 121, Green, "scaled image corner");
	check(shot, 42, 106, Background, "scaled image ends");
	check(shot, 66, 106, Red, "image with four colours");

	check(shot, 14, 134, Red, "batch, first");
	check(shot, 24, 134, Green, "batch, second");
	check(shot, 44, 134, White, "indexed batch, first");
	check(shot, 52, 134, Blue, "indexed batch, second");

	check(shot, 25, 165, Green, "triangle list");
	check(shot, 15, 175, Green, "triangle list");
	check(shot, 65, 165, Blue, "triangle fan");
	check(shot, 55, 175, Blue, "triangle fan");

	check(shot, 104, 154, Red, "texture before it was written");
	check(shot, 124, 154, Blue, "texture after it was written");
	check(shot, 144, 154, Red, "texture removed after the draw");

	check(shot, 201, 101, Red, "viewport inside");
	check(shot, 278, 158, Red, "viewport inside");
	check(shot, 199, 101, Background, "viewport outside");
	check(shot, 281, 158, Background, "viewport outside");
	check(shot, 240, 161, Background, "viewport outside");
	shot->drop();

	// lock reads back what is in the texture, also a mip level
	{
		const u32* level0 = (const u32*)texture->lock(video::ETLM_READ_ONLY);
		expect(level0 && level0[0] == Red.color && level0[15] == Green.color
			&& level0[15*16] == Blue.color && level0[2*16+1] == 0xff000000, "lock, level 0");
		if (level0)
			texture->unlock();
		const u32* level1 = (const u32*)texture->lock(video::ETLM_READ_ONLY, 1);
		expect(level1 != 0, "lock, level 1");
		if (level1)
		{
			const bool ok = level1[0] == Red.color && level1[7] == Green.color
				&& level1[7*8] == Blue.color && level1[63] == White.color;
			if (!ok)
				printf("level 1 corners: %08x %08x %08x %08x\n", level1[0], level1[7], level1[7*8], level1[63]);
			expect(ok, "mip level 1 has the picture");
			texture->unlock();
		}
	}

	// without clearing the picture stays
	device->run();
	driver->beginScene(false, false);
	driver->draw2DRectangle(White, rect<s32>(300, 220, 310, 230));
	driver->endScene();
	shot = driver->createScreenShot(video::ECF_A8R8G8B8);
	if (shot)
	{
		check(shot, 305, 225, White, "second frame draws");
		check(shot, 29, 29, orange, "second frame keeps the first");
		shot->drop();
	}
	else
		expect(false, "second createScreenShot");

	pattern->drop();
	keyed->drop();
	half->drop();
	device->drop();

	printf(Failures ? "%d failed\n" : "all passed\n", Failures);
	return Failures ? 1 : 0;
}
