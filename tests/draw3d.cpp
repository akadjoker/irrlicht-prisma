// Draws with the 3d functions of the video driver and reads the picture back. Every case
// has its own cell of the window, with the same geometry in clip space: view and
// projection are the identity, so eye space is clip space. Runs headless, the backend
// comes from IRR_BACKEND.

#include <irrlicht.h>
#include <stdio.h>
#include <stdlib.h>

using namespace irr;
using core::rect;
using core::vector3df;
using video::SColor;
using video::S3DVertex;

namespace
{
	int Failures = 0;
	const SColor Background(255, 100, 100, 100);
	const SColor Red(255, 200, 0, 0);
	const SColor Green(255, 0, 200, 0);
	const SColor White(255, 255, 255, 255);
	const s32 CellSize = 40;
	const s32 Columns = 12;

	video::IVideoDriver* Driver = 0;

	struct SCheck
	{
		s32 X;
		s32 Y;
		SColor Color;
		const char* What;
	};
	core::array<SCheck> Checks;
	s32 Cell = 0;

	void expect(bool ok, const char* what)
	{
		if (ok)
			return;
		printf("FAIL %s\n", what);
		++Failures;
	}

	//! makes the next cell the viewport
	void nextCell()
	{
		const s32 x = (Cell % Columns) * CellSize;
		const s32 y = (Cell / Columns) * CellSize;
		Driver->setViewPort(rect<s32>(x, y, x+CellSize, y+CellSize));
		++Cell;
	}

	//! expects a colour in the current cell, at a place relative to its centre
	void want(SColor color, const char* what, s32 dx=2, s32 dy=-2)
	{
		const s32 cell = Cell - 1;
		SCheck check = { (cell % Columns) * CellSize + CellSize/2 + dx, (cell / Columns) * CellSize + CellSize/2 + dy, color, what };
		Checks.push_back(check);
	}

	//! the corners clockwise on screen from the upper left one, a quarter of the cell
	void corners(S3DVertex* v, SColor color, f32 z=0.5f, f32 half=0.25f)
	{
		v[0] = S3DVertex(-half,  half, z, 0,0,-1, color, 0, 0);
		v[1] = S3DVertex( half,  half, z, 0,0,-1, color, 1, 0);
		v[2] = S3DVertex( half, -half, z, 0,0,-1, color, 1, 1);
		v[3] = S3DVertex(-half, -half, z, 0,0,-1, color, 0, 1);
	}

	const u16 Indices[6] = { 0,1,2, 0,2,3 };

	void quad(SColor color, f32 z=0.5f, f32 half=0.25f)
	{
		S3DVertex v[4];
		corners(v, color, z, half);
		Driver->drawIndexedTriangleList(v, 4, Indices, 2);
	}

	//! texture coordinates of the first two units
	void quad2(SColor color)
	{
		S3DVertex v[4];
		corners(v, color);
		video::S3DVertex2TCoords w[4];
		for (u32 i=0; i<4; ++i)
			w[i] = video::S3DVertex2TCoords(v[i].Pos, v[i].Normal, v[i].Color, v[i].TCoords, v[i].TCoords);
		Driver->drawIndexedTriangleList(w, 4, Indices, 2);
	}

	video::SMaterial plain()
	{
		video::SMaterial m;
		m.Lighting = false;
		return m;
	}

	video::ITexture* solidTexture(const char* name, SColor color)
	{
		video::IImage* image = Driver->createImage(video::ECF_A8R8G8B8, core::dimension2du(4, 4));
		image->fill(color);
		video::ITexture* texture = Driver->addTexture(name, image);
		image->drop();
		return texture;
	}
}

int main()
{
	IrrlichtDevice* device = createDevice(video::EDT_PRISMA_VULKAN, core::dimension2du(480, 360));
	if (!device)
	{
		printf("FAIL no device\n");
		return 1;
	}
	Driver = device->getVideoDriver();
	printf("driver: %ls\n", Driver->getName());

	video::ITexture* grey = solidTexture("grey", SColor(255, 100, 100, 100));
	video::ITexture* light = solidTexture("light", SColor(255, 80, 60, 200));
	video::ITexture* faint = solidTexture("faint", SColor(64, 0, 200, 0));
	video::ITexture* strong = solidTexture("strong", SColor(192, 0, 200, 0));
	video::ITexture* dim = solidTexture("dim", SColor(255, 0, 60, 0));
	video::ITexture* base = solidTexture("base", SColor(255, 200, 100, 0));
	// a normal along z, height at the middle
	video::ITexture* flatNormal = solidTexture("normal", SColor(128, 128, 128, 255));

	// red, green on top, blue, white below
	video::IImage* image = Driver->createImage(video::ECF_A8R8G8B8, core::dimension2du(16, 16));
	for (u32 y=0; y<16; ++y)
		for (u32 x=0; x<16; ++x)
			image->setPixel(x, y, y < 8 ? (x < 8 ? Red : Green) : (x < 8 ? SColor(255,0,0,200) : White));
	video::ITexture* pattern = Driver->addTexture("pattern", image);
	image->drop();

	expect(Driver->getMaterialRendererCount() == video::EMT_ONETEXTURE_BLEND + 1, "one renderer per built in material");
	for (u32 i=0; i<Driver->getMaterialRendererCount(); ++i)
	{
		const bool transparent = i == 12 || i == 13 || i == 15 || i == 16 || i == 18 || i == 19 || i == 21 || i == 22 || i == 23;
		expect(Driver->getMaterialRenderer(i)->isTransparent() == transparent, "isTransparent of a material renderer");
	}
	expect(Driver->getMaximalDynamicLightAmount() == 8, "eight lights");

	device->run();
	Driver->beginScene(true, true, Background);
	Driver->setTransform(video::ETS_PROJECTION, core::IdentityMatrix);
	Driver->setTransform(video::ETS_VIEW, core::IdentityMatrix);
	Driver->setTransform(video::ETS_WORLD, core::IdentityMatrix);

	// depth
	nextCell();
	Driver->setMaterial(plain());
	quad(Red, 0.2f);
	quad(Green, 0.8f);
	want(Red, "the nearer quad stays");

	nextCell();
	quad(Red, 0.8f);
	quad(Green, 0.2f);
	want(Green, "the nearer quad wins");

	nextCell();
	{
		video::SMaterial m = plain();
		Driver->setMaterial(m);
		quad(Red, 0.2f);
		m.ZBuffer = video::ECFN_NEVER;
		Driver->setMaterial(m);
		quad(Green, 0.8f);
		want(Green, "ECFN_NEVER turns the depth test off");
	}

	nextCell();
	{
		video::SMaterial m = plain();
		m.ZWriteEnable = false;
		Driver->setMaterial(m);
		quad(Red, 0.2f);
		Driver->setMaterial(plain());
		quad(Green, 0.8f);
		want(Green, "without depth write");
	}

	nextCell();
	{
		video::SMaterial m = plain();
		Driver->setMaterial(m);
		quad(Red);
		m.ZBuffer = video::ECFN_LESS;
		Driver->setMaterial(m);
		quad(Green);
		want(Red, "ECFN_LESS rejects the same depth");
		m.PolygonOffsetDirection = video::EPO_FRONT;
		m.PolygonOffsetFactor = 4;
		nextCell();
		Driver->setMaterial(plain());
		quad(Red);
		Driver->setMaterial(m);
		quad(Green);
		want(Green, "polygon offset to the front");
	}

	nextCell();
	{
		Driver->setMaterial(plain());
		quad(Red, 0.2f);
		video::SOverrideMaterial& over = Driver->getOverrideMaterial();
		over.Material.ZBuffer = video::ECFN_NEVER;
		over.EnableFlags = video::EMF_ZBUFFER;
		over.EnablePasses = scene::ESNRP_SOLID;
		over.Enabled = true;
		Driver->setMaterial(plain());
		quad(Green, 0.8f);
		over.EnableFlags = 0;
		over.Enabled = false;
		want(Green, "override material");
	}

	// culling: the quad is clockwise on screen, which is the front
	for (u32 i=0; i<6; ++i)
	{
		nextCell();
		video::SMaterial m = plain();
		m.BackfaceCulling = i == 0 || i == 1 || i == 4;
		m.FrontfaceCulling = i == 2 || i == 3 || i == 4;
		Driver->setMaterial(m);
		S3DVertex v[4];
		corners(v, Red);
		const u16 reversed[6] = { 0,2,1, 0,3,2 };
		const bool back = i == 1 || i == 3 || i == 5;
		Driver->drawIndexedTriangleList(v, 4, back ? reversed : Indices, 2);
		static const bool visible[6] = { true, false, false, true, false, true };
		static const char* const names[6] = { "front, back face culling", "back, back face culling",
			"front, front face culling", "back, front face culling", "both culled", "back, no culling" };
		want(visible[i] ? Red : Background, names[i]);
	}

	// primitive types and index sizes
	nextCell();
	{
		Driver->setMaterial(plain());
		S3DVertex v[4];
		corners(v, Red);
		const u32 wide[6] = { 0,1,2, 0,2,3 };
		Driver->drawVertexPrimitiveList(v, 4, wide, 2, video::EVT_STANDARD, scene::EPT_TRIANGLES, video::EIT_32BIT);
		want(Red, "32 bit indices");
		want(Red, "32 bit indices, second triangle", -2, 2);
		nextCell();
		const u16 strip[4] = { 0,1,3,2 };
		Driver->drawVertexPrimitiveList(v, 4, strip, 2, video::EVT_STANDARD, scene::EPT_TRIANGLE_STRIP);
		want(Red, "triangle strip");
		want(Red, "triangle strip, second triangle", -2, 2);
		nextCell();
		const u16 fan[4] = { 0,1,2,3 };
		Driver->drawVertexPrimitiveList(v, 4, fan, 2, video::EVT_STANDARD, scene::EPT_TRIANGLE_FAN);
		want(Red, "triangle fan");
		want(Red, "triangle fan, second triangle", -2, 2);
		nextCell();
		Driver->drawVertexPrimitiveList(v, 4, fan, 1, video::EVT_STANDARD, scene::EPT_QUADS);
		want(Red, "quads");
		want(Red, "quads, second triangle", -2, 2);
	}

	nextCell();
	Driver->setMaterial(plain());
	Driver->draw3DLine(vector3df(-0.5f, 0.0f, 0.5f), vector3df(0.5f, 0.0f, 0.5f), Green);
	want(Green, "draw3DLine", 0, 0);
	want(Background, "a line is thin", 0, -3);

	nextCell();
	{
		video::SMaterial m = plain();
		m.Wireframe = true;
		Driver->setMaterial(m);
		// the edges run through pixel centres
		quad(Red, 0.5f, 0.475f);
		want(Background, "wireframe is empty", 5, 2);
		want(Red, "wireframe edge", -10, 2);
	}

	// flat shading takes the first vertex of each triangle
	nextCell();
	{
		video::SMaterial m = plain();
		m.GouraudShading = false;
		Driver->setMaterial(m);
		S3DVertex v[4];
		corners(v, Green);
		v[0].Color = Red;
		Driver->drawIndexedTriangleList(v, 4, Indices, 2);
		want(Red, "flat shading, first vertex");
	}

	nextCell();
	{
		video::SMaterial m = plain();
		m.ColorMask = video::ECP_RED;
		Driver->setMaterial(m);
		quad(White);
		want(SColor(255, 255, 100, 100), "colour mask");
	}

	// blending over the grey background
	nextCell();
	{
		video::SMaterial m = plain();
		m.MaterialType = video::EMT_TRANSPARENT_ADD_COLOR;
		Driver->setMaterial(m);
		quad(SColor(255, 100, 50, 200));
		want(SColor(255, 161, 130, 222), "transparent add colour");

		nextCell();
		m.MaterialType = video::EMT_TRANSPARENT_VERTEX_ALPHA;
		Driver->setMaterial(m);
		quad(SColor(128, 200, 0, 0));
		want(SColor(255, 150, 50, 50), "transparent vertex alpha");

		nextCell();
		m.MaterialType = video::EMT_TRANSPARENT_ALPHA_CHANNEL;
		m.setTexture(0, faint);
		Driver->setMaterial(m);
		quad(White);
		want(SColor(255, 75, 125, 75), "transparent alpha channel");

		nextCell();
		m.MaterialTypeParam = 0.5f;
		Driver->setMaterial(m);
		quad(White);
		want(Background, "transparent alpha channel under its reference");

		nextCell();
		m.MaterialTypeParam = 0.f;
		m.MaterialType = video::EMT_TRANSPARENT_ALPHA_CHANNEL_REF;
		Driver->setMaterial(m);
		quad(White);
		want(Background, "alpha channel ref, discarded");

		nextCell();
		m.setTexture(0, strong);
		Driver->setMaterial(m);
		quad(White);
		want(SColor(255, 0, 200, 0), "alpha channel ref, opaque");

		nextCell();
		m.setTexture(0, dim);
		m.MaterialType = video::EMT_ONETEXTURE_BLEND;
		m.MaterialTypeParam = video::pack_textureBlendFunc(video::EBF_ONE, video::EBF_ONE);
		Driver->setMaterial(m);
		quad(White);
		want(SColor(255, 100, 160, 100), "onetexture blend, additive");

		nextCell();
		m.MaterialTypeParam = video::pack_textureBlendFunc(video::EBF_ONE, video::EBF_ONE, video::EMFN_MODULATE_2X);
		Driver->setMaterial(m);
		quad(White);
		want(SColor(255, 100, 220, 100), "onetexture blend, modulate x2");

		nextCell();
		m.MaterialTypeParam = video::pack_textureBlendFunc(video::EBF_ONE, video::EBF_ONE);
		m.BlendOperation = video::EBO_REVSUBTRACT;
		Driver->setMaterial(m);
		quad(White);
		want(SColor(255, 100, 40, 100), "blend operation reverse subtract");

		nextCell();
		m.setTexture(0, faint);
		m.BlendOperation = video::EBO_NONE;
		m.MaterialTypeParam = video::pack_textureBlendFunc(video::EBF_SRC_ALPHA, video::EBF_ONE_MINUS_SRC_ALPHA,
			video::EMFN_MODULATE_1X, video::EAS_VERTEX_COLOR);
		Driver->setMaterial(m);
		quad(SColor(128, 255, 255, 255));
		want(SColor(255, 50, 150, 50), "onetexture blend, alpha of the vertex");
	}

	// two textures, solid materials
	{
		struct SCase
		{
			video::E_MATERIAL_TYPE Type;
			SColor Result;
			u32 Alpha;
			const char* Name;
		};
		const SCase cases[] =
		{
			{ video::EMT_SOLID, SColor(255, 100, 100, 100), 255, "solid with a second texture" },
			{ video::EMT_SOLID_2_LAYER, SColor(255, 95, 90, 125), 64, "solid 2 layer" },
			{ video::EMT_LIGHTMAP, SColor(255, 31, 24, 78), 255, "lightmap" },
			{ video::EMT_LIGHTMAP_ADD, SColor(255, 180, 160, 255), 255, "lightmap add" },
			{ video::EMT_LIGHTMAP_M2, SColor(255, 63, 47, 157), 255, "lightmap x2" },
			{ video::EMT_LIGHTMAP_M4, SColor(255, 125, 94, 255), 255, "lightmap x4" },
			{ video::EMT_DETAIL_MAP, SColor(255, 52, 32, 172), 255, "detail map" }
		};
		for (u32 i=0; i<sizeof(cases)/sizeof(cases[0]); ++i)
		{
			nextCell();
			video::SMaterial m = plain();
			m.MaterialType = cases[i].Type;
			m.setTexture(0, grey);
			m.setTexture(1, light);
			Driver->setMaterial(m);
			quad2(SColor(cases[i].Alpha, 255, 255, 255));
			want(cases[i].Result, cases[i].Name);
		}
	}

	// texture matrix and wrap modes
	nextCell();
	{
		video::SMaterial m = plain();
		m.setTexture(0, pattern);
		m.setFlag(video::EMF_BILINEAR_FILTER, false);
		Driver->setMaterial(m);
		quad(White, 0.5f, 0.5f);
		want(Red, "texture, upper left", -5, -5);
		want(White, "texture, lower right", 5, 5);
		nextCell();
		m.getTextureMatrix(0).setTextureTranslate(0.5f, 0.f);
		Driver->setMaterial(m);
		quad(White, 0.5f, 0.5f);
		want(Green, "texture matrix", -5, -5);
		nextCell();
		m.TextureLayer[0].TextureWrapU = video::ETC_CLAMP_TO_EDGE;
		Driver->setMaterial(m);
		quad(White, 0.5f, 0.5f);
		want(Green, "clamped texture", 5, -5);
	}

	// fog, the quad is at a depth of one half
	{
		struct SCase
		{
			video::E_FOG_TYPE Type;
			bool Pixel;
			bool Range;
			SColor Result;
			const char* Name;
		};
		const SCase cases[] =
		{
			{ video::EFT_FOG_LINEAR, false, false, SColor(255, 100, 0, 100), "linear fog" },
			{ video::EFT_FOG_LINEAR, true, false, SColor(255, 100, 0, 100), "linear pixel fog" },
			{ video::EFT_FOG_LINEAR, false, true, SColor(255, 78, 0, 122), "linear range fog" },
			{ video::EFT_FOG_EXP, false, false, SColor(255, 121, 0, 79), "exp fog" },
			{ video::EFT_FOG_EXP2, true, false, SColor(255, 156, 0, 44), "exp2 pixel fog" }
		};
		for (u32 i=0; i<sizeof(cases)/sizeof(cases[0]); ++i)
		{
			nextCell();
			Driver->setFog(SColor(255, 0, 0, 200), cases[i].Type, 0.f, 1.f, 1.f, cases[i].Pixel, cases[i].Range);
			video::SMaterial m = plain();
			m.FogEnable = true;
			Driver->setMaterial(m);
			quad(Red);
			want(cases[i].Result, cases[i].Name);
		}
	}

	// lighting
	{
		video::SMaterial lit;
		nextCell();
		Driver->setMaterial(lit);
		quad(White);
		want(SColor(255, 0, 0, 0), "no light, no ambient");

		nextCell();
		Driver->setAmbientLight(video::SColorf(0.2f, 0.4f, 0.6f));
		Driver->setMaterial(lit);
		quad(White);
		want(SColor(255, 51, 102, 153), "ambient light");
		Driver->setAmbientLight(video::SColorf(0.f, 0.f, 0.f));

		nextCell();
		video::SMaterial m;
		m.EmissiveColor = SColor(255, 30, 60, 90);
		Driver->setMaterial(m);
		quad(White);
		want(SColor(255, 30, 60, 90), "emissive colour");

		// direction (0.6, 0, 0.8): the cosine to the normal is 0.8
		video::SLight directional;
		directional.Type = video::ELT_DIRECTIONAL;
		directional.Direction.set(0.6f, 0.f, 0.8f);
		directional.DiffuseColor = video::SColorf(1.f, 0.5f, 0.f);
		nextCell();
		Driver->addDynamicLight(directional);
		Driver->setMaterial(lit);
		quad(White);
		want(SColor(255, 204, 102, 0), "directional light");

		nextCell();
		m = video::SMaterial();
		m.ColorMaterial = video::ECM_NONE;
		m.DiffuseColor = SColor(255, 128, 255, 255);
		Driver->setMaterial(m);
		quad(Red);
		want(SColor(255, 102, 102, 0), "material colours instead of the vertex colour");

		// specular: half vector of (-0.6, 0, -0.8) and the direction to the viewer (0, 0, -1)
		nextCell();
		m = video::SMaterial();
		m.Shininess = 1.f;
		m.SpecularColor = SColor(255, 255, 255, 255);
		directional.SpecularColor = video::SColorf(0.f, 0.f, 1.f);
		directional.DiffuseColor = video::SColorf(0.f, 0.f, 0.f);
		Driver->deleteAllDynamicLights();
		Driver->addDynamicLight(directional);
		Driver->setMaterial(m);
		{
			// a small quad at the middle, where the viewer is straight ahead
			S3DVertex v[4];
			corners(v, White, 0.5f, 0.05f);
			Driver->drawIndexedTriangleList(v, 4, Indices, 2);
		}
		want(SColor(255, 0, 0, 241), "specular highlight", 0, 0);

		// a point light at the origin, all four corners at sqrt(0.375) with a cosine of 0.8165
		video::SLight point;
		point.Position.set(0.f, 0.f, 0.f);
		point.Attenuation.set(1.f, 1.f, 0.f);
		point.SpecularColor = video::SColorf(0.f, 0.f, 0.f);
		nextCell();
		Driver->deleteAllDynamicLights();
		Driver->addDynamicLight(point);
		Driver->setMaterial(lit);
		quad(White);
		want(SColor(255, 129, 129, 129), "point light");

		// the same as a spot light looking along z, with the corners inside and outside its cone
		video::SLight spot = point;
		spot.Type = video::ELT_SPOT;
		spot.Direction.set(0.f, 0.f, 1.f);
		spot.OuterCone = 45.f;
		spot.Falloff = 2.f;
		nextCell();
		Driver->deleteAllDynamicLights();
		Driver->addDynamicLight(spot);
		Driver->setMaterial(lit);
		quad(White);
		want(SColor(255, 86, 86, 86), "spot light");

		nextCell();
		spot.OuterCone = 30.f;
		Driver->deleteAllDynamicLights();
		Driver->addDynamicLight(spot);
		Driver->setMaterial(lit);
		quad(White);
		want(SColor(255, 0, 0, 0), "outside the cone of a spot light");

		// nine lights for eight slots
		Driver->deleteAllDynamicLights();
		directional = video::SLight();
		directional.Type = video::ELT_DIRECTIONAL;
		directional.DiffuseColor = video::SColorf(0.f, 0.f, 0.f);
		for (u32 i=0; i<8; ++i)
			Driver->addDynamicLight(directional);
		directional.DiffuseColor = video::SColorf(1.f, 1.f, 1.f);
		const s32 ninth = Driver->addDynamicLight(directional);
		expect(ninth == 8 && Driver->getDynamicLightCount() == 9, "nine lights");
		nextCell();
		Driver->setMaterial(lit);
		quad(White);
		want(SColor(255, 0, 0, 0), "the ninth light has no slot");
		nextCell();
		Driver->turnLightOn(0, false);
		Driver->setMaterial(lit);
		quad(White);
		want(White, "the ninth light takes a free slot");
		nextCell();
		Driver->turnLightOn(ninth, false);
		Driver->setMaterial(lit);
		quad(White);
		want(SColor(255, 0, 0, 0), "the light turned off");
		Driver->deleteAllDynamicLights();
	}

	// normal and parallax maps with a light half as strong as at its radius
	{
		video::SLight point;
		point.Position.set(0.f, 0.f, 0.f);
		point.Radius = 0.306186f;
		Driver->addDynamicLight(point);
		S3DVertex v[4];
		corners(v, White);
		video::S3DVertexTangents t[4];
		for (u32 i=0; i<4; ++i)
			t[i] = video::S3DVertexTangents(v[i].Pos, v[i].Normal, v[i].Color, v[i].TCoords,
				vector3df(1,0,0), vector3df(0,1,0));
		const video::E_MATERIAL_TYPE types[2] = { video::EMT_NORMAL_MAP_SOLID, video::EMT_PARALLAX_MAP_SOLID };
		for (u32 i=0; i<2; ++i)
		{
			nextCell();
			video::SMaterial m;
			m.MaterialType = types[i];
			m.setTexture(0, base);
			m.setTexture(1, flatNormal);
			Driver->setMaterial(m);
			Driver->drawIndexedTriangleList(t, 4, Indices, 2);
			want(SColor(255, 82, 41, 0), i ? "parallax map" : "normal map");
		}
		Driver->deleteAllDynamicLights();
	}

	// points and point sprites, not attenuated at the origin of eye space
	nextCell();
	{
		video::SMaterial m = plain();
		m.Thickness = 10.f;
		Driver->setMaterial(m);
		const S3DVertex point(0,0,0, 0,0,-1, Red, 0,0);
		const u16 index = 0;
		Driver->drawVertexPrimitiveList(&point, 1, &index, 1, video::EVT_STANDARD, scene::EPT_POINTS);
		want(Red, "point size", 3, 3);
		want(Background, "point ends", 7, 0);
		nextCell();
		m.setTexture(0, pattern);
		m.setFlag(video::EMF_BILINEAR_FILTER, false);
		Driver->setMaterial(m);
		const S3DVertex sprite(0,0,0, 0,0,-1, White, 0,0);
		Driver->drawVertexPrimitiveList(&sprite, 1, &index, 1, video::EVT_STANDARD, scene::EPT_POINT_SPRITES);
		want(Red, "point sprite, upper left", -3, -3);
		want(White, "point sprite, lower right", 3, 3);
	}

	// hardware buffers: drawn, changed and drawn again in one frame
	Driver->setMinHardwareBufferVertexCount(0);
	{
		scene::SMeshBuffer* buffer = new scene::SMeshBuffer();
		S3DVertex v[4];
		corners(v, Red);
		for (u32 i=0; i<4; ++i)
			buffer->Vertices.push_back(v[i]);
		// three triangles, an odd number of 16 bit indices
		const u16 indices[9] = { 0,1,2, 0,2,3, 0,1,2 };
		for (u32 i=0; i<9; ++i)
			buffer->Indices.push_back(indices[i]);
		buffer->setHardwareMappingHint(scene::EHM_STATIC);
		Driver->setMaterial(plain());

		nextCell();
		Driver->drawMeshBuffer(buffer);
		want(Red, "hardware buffer");

		for (u32 i=0; i<4; ++i)
			buffer->Vertices[i].Color = Green;
		buffer->setDirty(scene::EBT_VERTEX);
		nextCell();
		Driver->drawMeshBuffer(buffer);
		want(Green, "changed hardware buffer");

		// grown: a fifth vertex and other indices
		S3DVertex extra(-0.75f, 0.f, 0.5f, 0,0,-1, Green, 0, 0);
		buffer->Vertices.push_back(extra);
		const u16 more[3] = { 4,0,3 };
		for (u32 i=0; i<3; ++i)
			buffer->Indices.push_back(more[i]);
		buffer->setDirty();
		nextCell();
		Driver->drawMeshBuffer(buffer);
		want(Green, "grown hardware buffer", -10, 0);

		Driver->removeHardwareBuffer(buffer);
		buffer->drop();
	}
	{
		scene::CDynamicMeshBuffer* buffer = new scene::CDynamicMeshBuffer(video::EVT_STANDARD, video::EIT_32BIT);
		S3DVertex v[4];
		corners(v, Red);
		for (u32 i=0; i<4; ++i)
			buffer->getVertexBuffer().push_back(v[i]);
		for (u32 i=0; i<6; ++i)
			buffer->getIndexBuffer().push_back(Indices[i]);
		buffer->setHardwareMappingHint(scene::EHM_DYNAMIC, scene::EBT_VERTEX);
		nextCell();
		Driver->setMaterial(plain());
		Driver->drawMeshBuffer(buffer);
		want(Red, "hardware vertices with 32 bit indices from memory");
		Driver->removeHardwareBuffer(buffer);
		buffer->drop();
	}

	// 3d, 2d and 3d again
	nextCell();
	{
		Driver->setMaterial(plain());
		quad(Red, 0.2f);
		const s32 x = ((Cell-1) % Columns) * CellSize;
		const s32 y = ((Cell-1) / Columns) * CellSize;
		// 2d coordinates are of the window, squeezed into the view port as with OpenGL
		Driver->setViewPort(rect<s32>(0, 0, 480, 360));
		Driver->draw2DRectangle(Green, rect<s32>(x, y, x+CellSize, y+CellSize));
		want(Green, "2d over 3d");
		nextCell();
		Driver->setViewPort(rect<s32>(0, 0, 480, 360));
		Driver->draw2DRectangle(Green, rect<s32>(x+CellSize, y, x+2*CellSize, y+CellSize));
		--Cell;
		nextCell();
		Driver->setMaterial(plain());
		quad(Red, 0.9f);
		want(Red, "3d over 2d");
	}

	Driver->setViewPort(rect<s32>(0, 0, 480, 360));
	expect(Driver->endScene(), "endScene");

	video::IImage* shot = Driver->createScreenShot();
	if (!shot)
	{
		printf("FAIL createScreenShot\n");
		return 1;
	}
	for (u32 i=0; i<Checks.size(); ++i)
	{
		const SCheck& check = Checks[i];
		const SColor got = shot->getPixel(check.X, check.Y);
		if (abs((s32)got.getRed() - (s32)check.Color.getRed()) <= 2 &&
			abs((s32)got.getGreen() - (s32)check.Color.getGreen()) <= 2 &&
			abs((s32)got.getBlue() - (s32)check.Color.getBlue()) <= 2)
			continue;
		printf("FAIL %s: pixel %d,%d is %u %u %u, expected %u %u %u\n", check.What, check.X, check.Y,
			got.getRed(), got.getGreen(), got.getBlue(), check.Color.getRed(), check.Color.getGreen(), check.Color.getBlue());
		++Failures;
	}
	if (getenv("IRR_SHOT"))
		Driver->writeImageToFile(shot, getenv("IRR_SHOT"));
	shot->drop();
	device->drop();

	printf("%u checks in %d cells\n", Checks.size(), Cell);
	printf(Failures ? "%d failed\n" : "all passed\n", Failures);
	return Failures ? 1 : 0;
}
