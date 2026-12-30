// Render targets, stencil shadows and occlusion queries, checked by reading pixels back.
// Runs headless, the backend comes from IRR_BACKEND.

#include <irrlicht.h>
#include <stdio.h>
#include <stdlib.h>

using namespace irr;
using core::rect;
using core::position2di;
using core::dimension2du;
using core::vector3df;
using video::SColor;
using video::S3DVertex;

namespace
{
	int Failures = 0;
	u32 CheckCount = 0;
	const SColor Background(255, 100, 100, 100);
	const SColor Black(255, 0, 0, 0);
	const SColor Red(255, 200, 0, 0);
	const SColor Green(255, 0, 200, 0);
	const SColor Blue(255, 0, 0, 200);
	const SColor White(255, 255, 255, 255);
	const s32 Cell = 40;

	video::IVideoDriver* Driver = 0;
	const u16 Indices[6] = { 0,1,2, 0,2,3 };

	//! a pixel of the frame, checked after the last one
	struct SCheck
	{
		s32 X;
		s32 Y;
		SColor Color;
		const char* What;
	};
	core::array<SCheck> Checks;

	void expect(bool ok, const char* what)
	{
		++CheckCount;
		if (ok)
			return;
		printf("FAIL %s\n", what);
		++Failures;
	}

	void compare(SColor got, SColor wanted, const char* what, s32 x, s32 y)
	{
		++CheckCount;
		if (abs((s32)got.getRed() - (s32)wanted.getRed()) <= 2 &&
			abs((s32)got.getGreen() - (s32)wanted.getGreen()) <= 2 &&
			abs((s32)got.getBlue() - (s32)wanted.getBlue()) <= 2)
			return;
		printf("FAIL %s: pixel %d,%d is %u %u %u, expected %u %u %u\n", what, x, y,
			got.getRed(), got.getGreen(), got.getBlue(), wanted.getRed(), wanted.getGreen(), wanted.getBlue());
		++Failures;
	}

	//! a pixel of a render target
	void pixel(video::ITexture* texture, s32 x, s32 y, SColor wanted, const char* what)
	{
		const u8* data = static_cast<const u8*>(texture->lock(video::ETLM_READ_ONLY));
		if (!data)
		{
			expect(false, what);
			return;
		}
		compare(SColor(reinterpret_cast<const u32*>(data + y*texture->getPitch())[x]), wanted, what, x, y);
		texture->unlock();
	}

	void screen(s32 x, s32 y, SColor color, const char* what)
	{
		SCheck check = { x, y, color, what };
		Checks.push_back(check);
	}

	//! a rectangle in clip space, corners clockwise on screen from the upper left one
	void quad(SColor color, f32 z=0.5f, f32 left=-1.f, f32 top=1.f, f32 right=1.f, f32 bottom=-1.f)
	{
		S3DVertex v[4] =
		{
			S3DVertex(left, top, z, 0,0,-1, color, 0, 0),
			S3DVertex(right, top, z, 0,0,-1, color, 1, 0),
			S3DVertex(right, bottom, z, 0,0,-1, color, 1, 1),
			S3DVertex(left, bottom, z, 0,0,-1, color, 0, 1)
		};
		Driver->drawIndexedTriangleList(v, 4, Indices, 2);
	}

	video::SMaterial plain()
	{
		video::SMaterial m;
		m.Lighting = false;
		return m;
	}

	void identityTransforms()
	{
		Driver->setTransform(video::ETS_PROJECTION, core::IdentityMatrix);
		Driver->setTransform(video::ETS_VIEW, core::IdentityMatrix);
		Driver->setTransform(video::ETS_WORLD, core::IdentityMatrix);
	}

	rect<s32> cellRect(s32 cell)
	{
		const s32 x = (cell % 12) * Cell;
		const s32 y = (cell / 12) * Cell;
		return rect<s32>(x, y, x+Cell, y+Cell);
	}

	//! a red half in the top left drawn in 2d, a green one at the bottom drawn in 3d
	void orientationPattern()
	{
		Driver->draw2DRectangle(Red, rect<s32>(0, 0, 32, 16));
		Driver->setMaterial(plain());
		identityTransforms();
		quad(Green, 0.5f, -1.f, -0.5f, 0.f, -1.f);
	}

	void targetColourAndOrientation(video::ITexture* rt)
	{
		expect(rt->isRenderTarget() && rt->getSize() == dimension2du(64, 64) && !rt->hasMipMaps(), "the render target texture");

		expect(Driver->setRenderTarget(rt, true, true, Blue), "setRenderTarget");
		expect(Driver->getCurrentRenderTargetSize() == dimension2du(64, 64), "size of the current target");
		expect(Driver->getViewPort() == rect<s32>(0, 0, 64, 64), "view port of the target");
		orientationPattern();
		Driver->setRenderTarget(0, false, false);
		expect(Driver->getCurrentRenderTargetSize() == dimension2du(480, 360), "size of the frame buffer");

		pixel(rt, 8, 8, Red, "2d in a target, top left");
		pixel(rt, 48, 8, Blue, "clear colour of a target");
		pixel(rt, 8, 56, Green, "3d in a target, bottom left");
		pixel(rt, 8, 40, Blue, "between the two");

		// drawn in 2d and in 3d it is the same way up
		const rect<s32> where = cellRect(0);
		Driver->draw2DImage(rt, where, rect<s32>(0, 0, 64, 64));
		screen(where.UpperLeftCorner.X+5, where.UpperLeftCorner.Y+5, Red, "target drawn in 2d, top");
		screen(where.UpperLeftCorner.X+5, where.UpperLeftCorner.Y+35, Green, "target drawn in 2d, bottom");

		video::SMaterial m = plain();
		m.setTexture(0, rt);
		Driver->setViewPort(cellRect(1));
		identityTransforms();
		Driver->setMaterial(m);
		quad(White);
		screen(Cell+5, 5, Red, "target on a 3d quad, top");
		screen(Cell+5, 35, Green, "target on a 3d quad, bottom");
		Driver->setViewPort(rect<s32>(0, 0, 480, 360));
	}

	//! gl_PointCoord has to follow the target too
	void pointSprite(video::ITexture* target, video::ITexture* pattern)
	{
		Driver->setRenderTarget(target, true, true, Black);
		identityTransforms();
		video::SMaterial m = plain();
		m.Thickness = 16.f;
		m.setTexture(0, pattern);
		m.setFlag(video::EMF_BILINEAR_FILTER, false);
		Driver->setMaterial(m);
		const S3DVertex sprite(0,0,0, 0,0,-1, White, 0,0);
		const u16 index = 0;
		Driver->drawVertexPrimitiveList(&sprite, 1, &index, 1, video::EVT_STANDARD, scene::EPT_POINT_SPRITES);
		Driver->setRenderTarget(0, false, false);
		pixel(target, 16, 12, Red, "point sprite in a target, top");
		pixel(target, 16, 20, Green, "point sprite in a target, bottom");
	}

	//! the clip rectangle of a 2d image is a scissor, which turns with the target
	void clipInTarget(video::ITexture* target, video::ITexture* pattern)
	{
		Driver->setRenderTarget(target, true, true, Black);
		const rect<s32> clip(0, 0, 32, 8);
		Driver->draw2DImage(pattern, rect<s32>(0, 0, 32, 32), rect<s32>(0, 0, 16, 16), &clip);
		Driver->setRenderTarget(0, false, false);
		pixel(target, 16, 4, Red, "inside the clip rectangle of a target");
		pixel(target, 16, 12, Black, "outside the clip rectangle of a target");
	}

	void keptContentsAndViewPort(video::ITexture* rt)
	{
		Driver->setRenderTarget(rt, true, true, Black);
		Driver->draw2DRectangle(Red, rect<s32>(0, 0, 32, 64));
		Driver->setRenderTarget(0, false, false);
		Driver->draw2DRectangle(White, cellRect(2));
		Driver->setRenderTarget(rt, false, false);
		Driver->draw2DRectangle(Green, rect<s32>(32, 0, 64, 32));
		// clearing the same target again, without a change of target
		Driver->setRenderTarget(rt, false, false);
		Driver->setViewPort(rect<s32>(32, 32, 64, 48));
		identityTransforms();
		Driver->setMaterial(plain());
		quad(Blue);
		Driver->setRenderTarget(0, false, false);

		pixel(rt, 8, 8, Red, "kept without clear");
		pixel(rt, 40, 8, Green, "drawn after coming back");
		pixel(rt, 40, 40, Blue, "view port in a target");
		pixel(rt, 40, 56, Black, "outside the view port of a target");
		screen(2*Cell+5, 5, White, "frame buffer kept without clear");
	}

	void depthPerTarget(video::ITexture* other)
	{
		Driver->setViewPort(cellRect(3));
		identityTransforms();
		Driver->setMaterial(plain());
		quad(Red, 0.2f);

		Driver->setRenderTarget(other, true, true, Black);
		quad(Green, 0.8f);
		pixel(other, 16, 16, Green, "depth of the target is its own");

		Driver->setRenderTarget(0, false, false);
		Driver->setViewPort(cellRect(3));
		quad(Blue, 0.8f);
		screen(3*Cell+20, 20, Red, "depth of the frame buffer survives a target");

		// and the other way round: the depth of the target is still there
		Driver->setRenderTarget(other, false, false);
		quad(Blue, 0.9f);
		Driver->setRenderTarget(0, false, false);
		pixel(other, 16, 16, Green, "depth of a target kept without clear");

		Driver->setViewPort(cellRect(4));
		quad(Red, 0.2f);
		Driver->clearZBuffer();
		quad(Green, 0.8f);
		screen(4*Cell+20, 20, Green, "clearZBuffer in the middle of a frame");
		Driver->setViewPort(rect<s32>(0, 0, 480, 360));
	}

	void multipleTargets(video::ITexture* a, video::ITexture* b)
	{
		core::array<video::IRenderTarget> targets;
		targets.push_back(video::IRenderTarget(a));
		targets.push_back(video::IRenderTarget(b));
		expect(Driver->setRenderTarget(targets, true, true, Blue), "setRenderTarget with two textures");
		identityTransforms();
		Driver->setMaterial(plain());
		quad(Red, 0.5f, -1.f, 1.f, 0.f, -1.f);
		Driver->draw2DRectangle(Green, rect<s32>(32, 0, 64, 32));
		Driver->setRenderTarget(core::array<video::IRenderTarget>(), false, false);

		pixel(a, 8, 8, Red, "first target, 3d");
		pixel(b, 8, 8, Red, "second target, 3d");
		pixel(a, 48, 8, Green, "first target, 2d");
		pixel(b, 48, 8, Green, "second target, 2d");
		pixel(a, 48, 48, Blue, "first target, clear");
		pixel(b, 48, 48, Blue, "second target, clear");
	}

	void lockWriteAndFeedback(video::ITexture* rt)
	{
		Driver->setRenderTarget(rt, true, true, Black);
		identityTransforms();
		video::SMaterial m = plain();
		m.setTexture(0, rt);
		Driver->setMaterial(m);
		// the target cannot be its own texture: the quad comes out untextured
		quad(Green, 0.5f, -1.f, 1.f, 0.f, -1.f);
		Driver->draw2DImage(rt, position2di(32, 32));
		// locked while it is the target, with draws still recorded
		u32* data = static_cast<u32*>(rt->lock());
		expect(data != 0, "lock of the current target");
		if (data)
		{
			compare(SColor(data[8*64 + 8]), Green, "no feedback loop in 3d", 8, 8);
			compare(SColor(data[48*64 + 48]), Black, "no feedback loop in 2d", 48, 48);
			for (u32 y=0; y<32; ++y)
				for (u32 x=32; x<64; ++x)
					data[y*64 + x] = White.color;
			rt->unlock();
		}
		Driver->draw2DRectangle(Red, rect<s32>(32, 32, 64, 64));
		Driver->setRenderTarget(0, false, false);

		pixel(rt, 48, 8, White, "written through lock");
		pixel(rt, 8, 8, Green, "kept beside the written part");
		pixel(rt, 48, 48, Red, "drawn after unlock");
	}

	void removal()
	{
		video::ITexture* rt = Driver->addRenderTargetTexture(dimension2du(32, 32), "gone");
		Driver->setRenderTarget(rt, true, true, Red);
		identityTransforms();
		Driver->setMaterial(plain());
		quad(Green);
		Driver->removeTexture(rt);
		quad(Blue);
		expect(Driver->setRenderTarget(0, false, false), "after removing the current target");

		// removed while draws which sample it are recorded
		rt = Driver->addRenderTargetTexture(dimension2du(32, 32), "sampled");
		Driver->setRenderTarget(rt, true, true, Red);
		Driver->setRenderTarget(0, false, false);
		const rect<s32> where = cellRect(5);
		Driver->draw2DImage(rt, position2di(where.UpperLeftCorner.X, where.UpperLeftCorner.Y));
		Driver->removeTexture(rt);
		screen(where.UpperLeftCorner.X+5, 5, Red, "texture removed after it was drawn");
	}

	//! the faces of a box, all wound the same way
	core::array<vector3df> box(f32 half, f32 nearZ, f32 farZ)
	{
		vector3df c[8];
		for (u32 i=0; i<8; ++i)
			c[i].set((i & 1) ? half : -half, (i & 2) ? half : -half, (i & 4) ? farZ : nearZ);
		static const u32 faces[6][4] =
		{
			{ 2,3,1,0 }, { 7,6,4,5 }, { 6,2,0,4 }, { 3,7,5,1 }, { 6,7,3,2 }, { 0,1,5,4 }
		};
		core::array<vector3df> out;
		for (u32 f=0; f<6; ++f)
			for (u32 i=0; i<6; ++i)
				out.push_back(c[faces[f][Indices[i]]]);
		return out;
	}

	//! a wall at z = 10 seen by a perspective camera at the origin, and the shadow of a volume on it
	void shadowScene(const core::array<vector3df>& volume, bool zfail)
	{
		core::matrix4 projection;
		projection.buildProjectionMatrixPerspectiveFovLH(core::HALF_PI, 1.f, 1.f, 100.f);
		Driver->setTransform(video::ETS_PROJECTION, projection);
		Driver->setTransform(video::ETS_VIEW, core::IdentityMatrix);
		Driver->setTransform(video::ETS_WORLD, core::IdentityMatrix);
		Driver->setMaterial(plain());
		quad(Red, 10.f, -10.f, 10.f, 10.f, -10.f);
		Driver->drawStencilShadowVolume(volume, zfail);
		const SColor half(128, 0, 0, 0);
		Driver->drawStencilShadow(true, half, half, half, half);
	}

	void shadows()
	{
		const SColor Shadowed(255, 100, 0, 0);
		struct SCase
		{
			f32 NearZ;
			f32 FarZ;
			bool ZFail;
			bool Dark;
			const char* What;
		};
		const SCase cases[] =
		{
			{ 4.f, 12.f, false, true, "zpass, camera outside the volume" },
			{ 4.f, 12.f, true, true, "zfail, camera outside the volume" },
			// zpass misses the face behind the camera, which is what zfail is for
			{ -5.f, 12.f, false, false, "zpass, camera inside the volume" },
			{ -5.f, 12.f, true, true, "zfail, camera inside the volume" },
			{ 4.f, 6.f, false, false, "zpass, volume in front of the wall" },
			{ 4.f, 6.f, true, false, "zfail, volume in front of the wall" }
		};
		for (u32 i=0; i<6; ++i)
		{
			const s32 cell = 12 + i;
			Driver->setViewPort(cellRect(cell));
			// half as wide as the view where it meets the wall
			shadowScene(box(cases[i].NearZ < 0 ? 5.f : 2.f, cases[i].NearZ, cases[i].FarZ), cases[i].ZFail);
			const rect<s32> r = cellRect(cell);
			screen(r.UpperLeftCorner.X+20, r.UpperLeftCorner.Y+20, cases[i].Dark ? Shadowed : Red, cases[i].What);
			// from inside, the corner looks out through a side of the volume, which zpass counts
			const bool inverted = cases[i].NearZ < 0 && !cases[i].ZFail;
			screen(r.UpperLeftCorner.X+3, r.UpperLeftCorner.Y+3, inverted ? Shadowed : Red, "outside the volume");
		}

		// without the clear the stencil stays, with it nothing is left
		Driver->setViewPort(cellRect(18));
		shadowScene(core::array<vector3df>(), true);
		Driver->drawStencilShadowVolume(box(2.f, 4.f, 12.f), true);
		const SColor half(128, 0, 0, 0);
		Driver->drawStencilShadow(false, half, half, half, half);
		Driver->drawStencilShadow(true, half, half, half, half);
		Driver->drawStencilShadow(true, half, half, half, half);
		screen((18%12)*Cell+20, Cell+20, SColor(255, 50, 0, 0), "stencil kept, then cleared");
		Driver->setViewPort(rect<s32>(0, 0, 480, 360));
	}

	void shadowInTarget(video::ITexture* rt)
	{
		Driver->setRenderTarget(rt, true, true, Black);
		shadowScene(box(2.f, -5.f, 12.f), true);
		Driver->setRenderTarget(0, false, false);
		pixel(rt, 32, 32, SColor(255, 100, 0, 0), "shadow in a render target");
		pixel(rt, 4, 4, Red, "lit part of a render target");
	}

	//! a quad of a quarter of the view as an occluded mesh
	scene::SMesh* queryMesh()
	{
		scene::SMeshBuffer* buffer = new scene::SMeshBuffer();
		const vector3df corner[4] = { vector3df(-0.5f, 0.5f, 0.5f), vector3df(0.5f, 0.5f, 0.5f),
			vector3df(0.5f, -0.5f, 0.5f), vector3df(-0.5f, -0.5f, 0.5f) };
		for (u32 i=0; i<4; ++i)
			buffer->Vertices.push_back(S3DVertex(corner[i], vector3df(0,0,-1), White, core::vector2df()));
		for (u32 i=0; i<6; ++i)
			buffer->Indices.push_back(Indices[i]);
		buffer->Material.Lighting = false;
		buffer->recalculateBoundingBox();
		scene::SMesh* mesh = new scene::SMesh();
		mesh->addMeshBuffer(buffer);
		buffer->drop();
		return mesh;
	}

	//! a frame whose 40x40 view port gives the mesh 20x20 pixels
	void queryFrame(f32 occluderZ)
	{
		Driver->beginScene(true, true, Background);
		Driver->setViewPort(cellRect(0));
		identityTransforms();
		Driver->setMaterial(plain());
		quad(Red, occluderZ);
	}

	void queries(scene::ISceneManager* smgr)
	{
		scene::ISceneNode* node = smgr->addEmptySceneNode();
		node->updateAbsolutePosition();
		scene::SMesh* mesh = queryMesh();
		Driver->addOcclusionQuery(node, mesh);
		mesh->drop();
		expect(Driver->getOcclusionQueryResult(node) == u32(~0), "no result before the first run");

		queryFrame(0.2f);
		Driver->updateOcclusionQuery(node, true);
		expect(Driver->getOcclusionQueryResult(node) == u32(~0), "update before the first run");
		Driver->runOcclusionQuery(node, false);
		Driver->updateOcclusionQuery(node, true);
		expect(Driver->getOcclusionQueryResult(node) == 0, "hidden, blocking");
		Driver->endScene();

		queryFrame(0.8f);
		Driver->runOcclusionQuery(node, false);
		// not submitted yet, so the previous result stays
		Driver->updateOcclusionQuery(node, false);
		expect(Driver->getOcclusionQueryResult(node) == 0, "non blocking keeps the previous result");
		Driver->updateOcclusionQuery(node, true);
		const u32 seen = Driver->getOcclusionQueryResult(node);
		printf("samples of the visible mesh: %u\n", seen);
		expect(seen == 400 || seen == 1, "visible, blocking");
		// the invisible run wrote neither colour nor depth
		video::IImage* shot = Driver->createScreenShot();
		compare(shot->getPixel(20, 20), Red, "a run that is not visible draws nothing", 20, 20);
		shot->drop();
		Driver->endScene();

		// endScene reads what was run, as CNullDriver does
		queryFrame(0.2f);
		Driver->runOcclusionQuery(node, false);
		Driver->endScene();
		expect(Driver->getOcclusionQueryResult(node) == 0, "hidden, read by endScene");

		// without a wait the result arrives in a later frame
		queryFrame(0.8f);
		Driver->runAllOcclusionQueries(true);
		Driver->updateAllOcclusionQueries(false);
		Driver->endScene();
		expect(Driver->getOcclusionQueryResult(node) == seen, "a visible run");
		shot = Driver->createScreenShot();
		compare(shot->getPixel(20, 20), White, "a visible run draws the mesh", 20, 20);
		shot->drop();

		// many runs in one frame, each with its own result
		queryFrame(0.2f);
		bool all = true;
		for (u32 i=0; i<12; ++i)
		{
			const bool hidden = i & 1;
			Driver->clearZBuffer();
			Driver->setViewPort(cellRect(0));
			identityTransforms();
			Driver->setMaterial(plain());
			quad(Red, hidden ? 0.2f : 0.8f);
			Driver->runOcclusionQuery(node, false);
			Driver->updateOcclusionQuery(node, true);
			all &= Driver->getOcclusionQueryResult(node) == (hidden ? 0 : seen);
		}
		expect(all, "twelve runs in a frame");

		// run twice before reading: the last one counts, over hardware buffers too
		Driver->setMinHardwareBufferVertexCount(0);
		mesh->setHardwareMappingHint(scene::EHM_STATIC);
		Driver->clearZBuffer();
		Driver->setViewPort(cellRect(0));
		identityTransforms();
		Driver->setMaterial(plain());
		quad(Red, 0.8f);
		Driver->runOcclusionQuery(node, false);
		Driver->runOcclusionQuery(node, false);
		Driver->updateOcclusionQuery(node, true);
		expect(Driver->getOcclusionQueryResult(node) == seen, "run twice");

		video::ITexture* rt = Driver->addRenderTargetTexture(dimension2du(40, 40), "query");
		Driver->setRenderTarget(rt, true, true, Black);
		Driver->runOcclusionQuery(node, false);
		Driver->updateOcclusionQuery(node, true);
		expect(Driver->getOcclusionQueryResult(node) == seen, "a query in a render target");
		Driver->setRenderTarget(0, false, false);
		Driver->removeTexture(rt);

		Driver->runOcclusionQuery(node, false);
		Driver->removeOcclusionQuery(node);
		expect(Driver->getOcclusionQueryResult(node) == u32(~0), "a removed query");
		Driver->endScene();
		node->remove();
	}
}

int main()
{
	IrrlichtDevice* device = createDevice(video::EDT_PRISMA_VULKAN, dimension2du(480, 360), 32, false, true);
	if (!device)
	{
		printf("FAIL no device\n");
		return 1;
	}
	Driver = device->getVideoDriver();
	printf("driver: %ls\n", Driver->getName());

	expect(Driver->queryFeature(video::EVDF_RENDER_TO_TARGET) && Driver->queryFeature(video::EVDF_STENCIL_BUFFER) &&
		Driver->queryFeature(video::EVDF_MULTIPLE_RENDER_TARGETS) && Driver->queryFeature(video::EVDF_OCCLUSION_QUERY),
		"features");

	video::ITexture* rt = Driver->addRenderTargetTexture(dimension2du(64, 64), "a");
	video::ITexture* second = Driver->addRenderTargetTexture(dimension2du(64, 64), "b");
	video::ITexture* other = Driver->addRenderTargetTexture(dimension2du(32, 32), "c");
	if (!rt || !second || !other)
	{
		printf("FAIL addRenderTargetTexture\n");
		return 1;
	}

	// red above green
	video::IImage* image = Driver->createImage(video::ECF_A8R8G8B8, dimension2du(16, 16));
	for (u32 y=0; y<16; ++y)
		for (u32 x=0; x<16; ++x)
			image->setPixel(x, y, y < 8 ? Red : Green);
	video::ITexture* pattern = Driver->addTexture("pattern", image);
	image->drop();

	device->run();
	Driver->beginScene(true, true, Background);
	targetColourAndOrientation(rt);
	keptContentsAndViewPort(rt);
	depthPerTarget(other);
	pointSprite(other, pattern);
	clipInTarget(other, pattern);
	multipleTargets(rt, second);
	lockWriteAndFeedback(rt);
	removal();
	shadows();
	shadowInTarget(rt);

	// the screenshot is of the frame buffer even while a target is current
	Driver->setRenderTarget(rt, false, false);
	video::IImage* shot = Driver->createScreenShot();
	Driver->setRenderTarget(0, false, false);
	expect(shot && shot->getDimension() == dimension2du(480, 360), "screenshot with a target current");
	if (shot)
	{
		for (u32 i=0; i<Checks.size(); ++i)
			compare(shot->getPixel(Checks[i].X, Checks[i].Y), Checks[i].Color, Checks[i].What, Checks[i].X, Checks[i].Y);
		if (getenv("IRR_SHOT"))
			Driver->writeImageToFile(shot, getenv("IRR_SHOT"));
		shot->drop();
	}
	Driver->endScene();

	queries(device->getSceneManager());

	// the window changes size while a target is current
	Driver->beginScene(true, true, Background);
	Driver->setRenderTarget(rt, true, true, Black);
	Driver->draw2DRectangle(Red, rect<s32>(0, 0, 32, 32));
	Driver->OnResize(dimension2du(320, 240));
	Driver->draw2DRectangle(Green, rect<s32>(32, 32, 64, 64));
	expect(Driver->getViewPort() == rect<s32>(0, 0, 64, 64), "a resize leaves the view port of the target");
	Driver->setRenderTarget(0, true, true, Background);
	expect(Driver->getViewPort() == rect<s32>(0, 0, 320, 240), "view port after the resize");
	Driver->draw2DRectangle(White, rect<s32>(300, 220, 320, 240));
	shot = Driver->createScreenShot();
	expect(shot && shot->getDimension() == dimension2du(320, 240), "screenshot after the resize");
	if (shot)
	{
		compare(shot->getPixel(310, 230), White, "drawn after the resize", 310, 230);
		shot->drop();
	}
	pixel(rt, 8, 8, Red, "target drawn before the resize");
	pixel(rt, 48, 48, Green, "target drawn after the resize");
	Driver->endScene();

	device->drop();

	printf("%u checks\n", CheckCount);
	printf(Failures ? "%d failed\n" : "all passed\n", Failures);
	return Failures ? 1 : 0;
}
