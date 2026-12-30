// GLSL materials of an application, drawn and read back. Every case has its own cell of
// the window; view and projection are the identity, so eye space is clip space. Runs
// headless, the backend comes from IRR_BACKEND.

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
	u32 CheckCount = 0;
	const SColor Background(255, 100, 100, 100);
	const SColor Black(255, 0, 0, 0);
	const SColor Red(255, 200, 0, 0);
	const SColor Green(255, 0, 200, 0);
	const SColor Blue(255, 0, 0, 200);
	const SColor White(255, 255, 255, 255);
	const s32 CellSize = 40;
	const s32 Columns = 12;

	video::IVideoDriver* Driver = 0;
	video::IGPUProgrammingServices* Gpu = 0;
	const u16 Indices[6] = { 0,1,2, 0,2,3 };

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

	void quad(SColor color, f32 half=0.5f, f32 z=0.5f)
	{
		const S3DVertex v[4] =
		{
			S3DVertex(-half,  half, z, 0,0,-1, color, 0, 0),
			S3DVertex( half,  half, z, 0,0,-1, color, 1, 0),
			S3DVertex( half, -half, z, 0,0,-1, color, 1, 1),
			S3DVertex(-half, -half, z, 0,0,-1, color, 0, 1)
		};
		Driver->drawIndexedTriangleList(v, 4, Indices, 2);
	}

	video::SMaterial material(s32 type)
	{
		video::SMaterial m;
		m.Lighting = false;
		m.MaterialType = (video::E_MATERIAL_TYPE)type;
		return m;
	}

	void use(s32 type)
	{
		Driver->setMaterial(material(type));
	}

	video::ITexture* solid(const char* name, SColor color)
	{
		video::IImage* image = Driver->createImage(video::ECF_A8R8G8B8, core::dimension2du(4, 4));
		image->fill(color);
		video::ITexture* texture = Driver->addTexture(name, image);
		image->drop();
		return texture;
	}

	// the colour of the next draws, and what the calls answered
	f32 Tint[4] = { 0, 0, 0, 1 };
	s32 LayerA = 0;
	s32 LayerB = 1;

	class CCallBack : public video::IShaderConstantSetCallBack
	{
	public:
		CCallBack() : Materials(0), Draws(0), LastUserData(-1) {}

		virtual void OnSetMaterial(const video::SMaterial& material) { ++Materials; }

		virtual void OnSetConstants(video::IMaterialRendererServices* services, s32 userData)
		{
			++Draws;
			LastUserData = userData;
			const core::matrix4 matrix = services->getVideoDriver()->getTransform(video::ETS_PROJECTION)
				* services->getVideoDriver()->getTransform(video::ETS_VIEW)
				* services->getVideoDriver()->getTransform(video::ETS_WORLD);
			services->setVertexShaderConstant("uMatrix", matrix.pointer(), 16);
			services->setPixelShaderConstant("uTint", Tint, 4);
			services->setPixelShaderConstant("uFirst", &LayerA, 1);
			const f32 second = (f32)LayerB;
			services->setPixelShaderConstant("uSecond", &second, 1);
		}

		u32 Materials;
		u32 Draws;
		s32 LastUserData;
	};

	//! sets one constant of every type and array
	class CTypesCallBack : public video::IShaderConstantSetCallBack
	{
	public:
		virtual void OnSetConstants(video::IMaterialRendererServices* services, s32 userData)
		{
			f32 f[32];
			for (u32 i=0; i<32; ++i)
				f[i] = (f32)(i+1);
			const s32 n[4] = { -5, 6, -7, 8 };
			const bool b[4] = { true, false, true, true };
			bool ok = services->setPixelShaderConstant("f1", f, 1);
			ok &= services->setPixelShaderConstant("f2", f, 2);
			ok &= services->setPixelShaderConstant("f3", f, 3);
			ok &= services->setVertexShaderConstant("f4", f, 4);
			ok &= services->setPixelShaderConstant("m2", f, 4);
			ok &= services->setPixelShaderConstant("m3", f, 9);
			ok &= services->setPixelShaderConstant("m4", f, 16);
			ok &= services->setPixelShaderConstant("i1", n, 1);
			ok &= services->setPixelShaderConstant("i2", n, 2);
			ok &= services->setPixelShaderConstant("i3", n, 3);
			ok &= services->setPixelShaderConstant("i4", n, 4);
			ok &= services->setPixelShaderConstant("b1", b, 1);
			ok &= services->setPixelShaderConstant("b2", b, 2);
			ok &= services->setPixelShaderConstant("b3", b, 3);
			ok &= services->setPixelShaderConstant("b4", b, 4);
			// the name glGetActiveUniform gives an array, and the plain one
			ok &= services->setPixelShaderConstant("fa[0]", f, 3);
			ok &= services->setPixelShaderConstant("va", f, 6);
			ok &= services->setPixelShaderConstant("ma[0]", f, 18);
			ok &= services->setPixelShaderConstant("ia[0]", n, 2);
			ok &= services->setPixelShaderConstant("s.colour", f, 3);
			ok &= services->setPixelShaderConstant("s.weight", f+4, 1);
			ok &= services->setPixelShaderConstant("both", f+8, 1);
			Set = ok;

			Refused = !services->setPixelShaderConstant("nothing", f, 1) &&
				!services->setPixelShaderConstant("unused", f, 1) &&
				!services->setPixelShaderConstant("i1", f, 1) &&
				!services->setPixelShaderConstant("f1", n, 1) &&
				!services->setPixelShaderConstant("f1", b, 1) &&
				!services->setPixelShaderConstant("f1[0]", f, 1);
			// several values for what is no array change nothing
			const f32 wrong[2] = { 99.f, 98.f };
			services->setPixelShaderConstant("f1", wrong, 2);
		}

		bool Set;
		bool Refused;
	};

	const c8* const VertexSource =
		"uniform mat4 uMatrix;\n"
		"void main()\n"
		"{\n"
		"	gl_Position = uMatrix * gl_Vertex;\n"
		"	gl_FrontColor = gl_Color;\n"
		"	gl_TexCoord[0] = gl_MultiTexCoord0;\n"
		"}\n";

	const c8* const TintSource =
		"uniform vec4 uTint;\n"
		"void main() { gl_FragColor = uTint; }\n";

	s32 add(const c8* vertex, const c8* fragment, video::IShaderConstantSetCallBack* callback=0,
		video::E_MATERIAL_TYPE base=video::EMT_SOLID, s32 userData=0)
	{
		return Gpu->addHighLevelShaderMaterial(vertex, "main", video::EVST_VS_1_1,
			fragment, "main", video::EPST_PS_1_1, callback, base, userData);
	}

	void setTint(f32 r, f32 g, f32 b, f32 a=1.f)
	{
		Tint[0] = r;
		Tint[1] = g;
		Tint[2] = b;
		Tint[3] = a;
	}

	const f32 Full = 200.f/255.f;
}


int main()
{
	irr::IrrlichtDevice* device = createDevice(video::EDT_PRISMA_VULKAN, core::dimension2du(480, 360));
	if (!device)
		return 1;
	Driver = device->getVideoDriver();
	Gpu = Driver->getGPUProgrammingServices();

	expect(Driver->queryFeature(video::EVDF_ARB_GLSL) && Driver->queryFeature(video::EVDF_PIXEL_SHADER_1_1) &&
		Driver->queryFeature(video::EVDF_VERTEX_SHADER_2_0), "features of GLSL");
	expect(!Driver->queryFeature(video::EVDF_ARB_FRAGMENT_PROGRAM_1) && !Driver->queryFeature(video::EVDF_CG) &&
		!Driver->queryFeature(video::EVDF_GEOMETRY_SHADER), "features which are not there");

	video::ITexture* red = solid("red", Red);
	video::ITexture* green = solid("green", Green);
	video::ITexture* target = Driver->addRenderTargetTexture(core::dimension2du(64, 64), "first");
	video::ITexture* other = Driver->addRenderTargetTexture(core::dimension2du(64, 64), "second");

	CCallBack* callback = new CCallBack();

	const s32 plain = add(VertexSource,
		"// gl_FragColor stays in this comment\n"
		"void main() { gl_FragColor = gl_Color; }\n", callback, video::EMT_SOLID, 7);
	const s32 tinted = add(VertexSource, TintSource, callback);

	// every type the services set
	const s32 types = [&]() {
		CTypesCallBack* check = new CTypesCallBack();
		const s32 type = add("void main() { gl_Position = ftransform(); }\n",
			"#version 120\n"
			"struct SThing { vec3 colour; float weight; };\n"
			"uniform float f1, both; uniform vec2 f2; uniform vec3 f3; uniform vec4 f4;\n"
			"uniform mat2 m2; uniform mat3 m3; uniform mat4 m4;\n"
			"uniform int i1; uniform ivec2 i2; uniform ivec3 i3; uniform ivec4 i4;\n"
			"uniform bool b1; uniform bvec2 b2; uniform bvec3 b3; uniform bvec4 b4;\n"
			"uniform float fa[3]; uniform vec3 va[2]; uniform mat3 ma[2]; uniform int ia[2];\n"
			"uniform SThing s; uniform float unused;\n"
			"void main()\n"
			"{\n"
			"	float bad = 0.0;\n"
			"	if (f1 != 1.0 || both != 9.0) bad = 1.0;\n"
			"	if (f2 != vec2(1,2) || f3 != vec3(1,2,3) || f4 != vec4(1,2,3,4)) bad = 2.0;\n"
			"	if (m2[0] != vec2(1,2) || m2[1] != vec2(3,4)) bad = 3.0;\n"
			"	if (m3[0] != vec3(1,2,3) || m3[2] != vec3(7,8,9)) bad = 4.0;\n"
			"	if (m4[1] != vec4(5,6,7,8) || m4[3] != vec4(13,14,15,16)) bad = 5.0;\n"
			"	if (i1 != -5 || i2 != ivec2(-5,6) || i3 != ivec3(-5,6,-7) || i4 != ivec4(-5,6,-7,8)) bad = 6.0;\n"
			"	if (!b1 || b2 != bvec2(true,false) || b3 != bvec3(true,false,true) || b4 != bvec4(true,false,true,true)) bad = 7.0;\n"
			"	if (fa[0] != 1.0 || fa[2] != 3.0 || va[1] != vec3(4,5,6)) bad = 8.0;\n"
			"	if (ma[0][2] != vec3(7,8,9) || ma[1][0] != vec3(10,11,12) || ma[1][2] != vec3(16,17,18)) bad = 9.0;\n"
			"	if (ia[0] != -5 || ia[1] != 6) bad = 10.0;\n"
			"	if (s.colour != vec3(1,2,3) || s.weight != 5.0) bad = 11.0;\n"
			"	gl_FragColor = bad == 0.0 ? vec4(0.0, 200.0/255.0, 0.0, 1.0) : vec4(1.0, 0.0, bad/255.0, 1.0);\n"
			"}\n", check);
		expect(type != -1, "a shader with every type compiles");

		Driver->beginScene(true, true, Background);
		Driver->setTransform(video::ETS_PROJECTION, core::IdentityMatrix);
		Driver->setTransform(video::ETS_VIEW, core::IdentityMatrix);
		Driver->setTransform(video::ETS_WORLD, core::IdentityMatrix);
		nextCell();
		use(type);
		quad(White);
		want(Green, "every constant type and array");
		expect(check->Set, "the constants are taken");
		expect(check->Refused, "unknown names and wrong types are refused");
		check->drop();
		return type;
	}();

	expect(plain != -1 && tinted == plain+1 && types == tinted+1, "material types are new ones");
	expect(Driver->getMaterialRenderer(plain) && !Driver->getMaterialRenderer(plain)->isTransparent(), "solid base");

	// the vertex colour, the callback and its user data
	nextCell();
	use(plain);
	quad(Red);
	want(Red, "a plain shader");
	want(Background, "outside the quad", 14, -14);
	expect(callback->Draws == 1 && callback->LastUserData == 7 && callback->Materials == 1, "the callback of a draw");

	// two draws of one material with other constants, which would merge if they were the same
	{
		const s32 x = (Cell % Columns) * CellSize;
		const s32 y = (Cell / Columns) * CellSize;
		nextCell();
		use(tinted);
		core::matrix4 left, right;
		left.setTranslation(vector3df(-0.5f, 0, 0));
		right.setTranslation(vector3df(0.5f, 0, 0));
		setTint(Full, 0, 0);
		Driver->setTransform(video::ETS_WORLD, left);
		quad(White, 0.4f);
		setTint(0, Full, 0);
		Driver->setTransform(video::ETS_WORLD, right);
		quad(White, 0.4f);
		setTint(0, 0, Full);
		quad(White, 0.1f);
		Driver->setTransform(video::ETS_WORLD, core::IdentityMatrix);
		SCheck a = { x+10, y+20, Red, "constants of the first draw" };
		SCheck b = { x+25, y+14, Green, "constants of the second draw" };
		SCheck c = { x+30, y+20, Blue, "constants of the third draw" };
		Checks.push_back(a);
		Checks.push_back(b);
		Checks.push_back(c);
	}

	// two samplers, the layer they read given by their values
	const s32 samplers = add(VertexSource,
		"uniform sampler2D uFirst;\n"
		"uniform sampler2D uSecond;\n"
		"void main()\n"
		"{\n"
		"	vec2 uv = gl_TexCoord[0].st;\n"
		"	gl_FragColor = uv.x < 0.5 ? texture2D(uFirst, uv) : texture2D(uSecond, uv);\n"
		"}\n", callback);
	{
		video::SMaterial m = material(samplers);
		m.setTexture(0, red);
		m.setTexture(1, green);
		Driver->setMaterial(m);
		nextCell();
		LayerA = 0;
		LayerB = 1;
		quad(White);
		want(Red, "first sampler", -5, 0);
		want(Green, "second sampler", 5, 0);
		nextCell();
		LayerA = 1;
		LayerB = 0;
		quad(White);
		want(Green, "samplers turned round, first", -5, 0);
		want(Red, "samplers turned round, second", 5, 0);
		nextCell();
		LayerA = 2;
		LayerB = 1;
		quad(White);
		want(Black, "a layer without a texture is black", -5, 0);
	}

	// an old name which is a function now
	const s32 named = add(VertexSource,
		"uniform sampler2D texture;\n"
		"void main() { vec4 sample = texture2D(texture, gl_TexCoord[0].st); gl_FragColor = sample; }\n", callback);
	{
		video::SMaterial m = material(named);
		m.setTexture(0, green);
		Driver->setMaterial(m);
		nextCell();
		quad(White);
		want(Green, "a sampler called texture");
	}

	// text the translation must not trip over
	const s32 awkward = add(
		"#version 110\n"
		"#define SCALE(x) ((x) * 1.0)\n"
		"const int count = 2;\n"
		"attribute float weight;\n"
		"varying vec4 parts[count], last; /* gl_Color, uniform vec4 no; */\n"
		"float twice(in float v);\n"
		"uniform mat4 uMatrix;\n"
		"void main()\n"
		"{\n"
		"	parts[0] = vec4(0.0, SCALE(100.0/255.0), 0.0, 1.0);\n"
		"	parts[1] = vec4(weight);\n"
		"	last = gl_TextureMatrix[0] * gl_MultiTexCoord0;\n"
		"	gl_Position = SCALE(ftransform());\n"
		"}\n"
		"float twice(in float v) { return v * 2.0; }\n",
		"varying vec4 parts[2], last;\n"
		"float scaled(float sample);\n"
		"uniform struct SAmount { float value; } amount;\n"
		"const int size = 3;\n"
		"uniform float colorLike, list[size], unused[2] ;\n"
		"#ifdef GL_ES\n"
		"precision mediump float;\n"
		"#endif\n"
		"void main() {\n"
		"	float flat = scaled(parts[0].g) + amount.value + colorLike + list[2] + parts[1].x;\n"
		"	gl_FragColor = vec4(0.0, flat, 0.0, 1.0);\n"
		"}\n"
		"float scaled(float sample) { return sample * 2.0; }\n");
	expect(awkward != -1, "awkward source");
	nextCell();
	use(awkward);
	quad(White);
	want(Green, "awkward source drawn");

	// base materials
	const s32 adding = add(VertexSource, TintSource, callback, video::EMT_TRANSPARENT_ADD_COLOR);
	expect(Driver->getMaterialRenderer(adding)->isTransparent(), "transparent base");
	nextCell();
	use(adding);
	setTint(Full, 0, 0);
	quad(White);
	// source + destination * (1 - source)
	want(SColor(255, 222, 100, 100), "added to what is there");

	const s32 tested = add(VertexSource,
		"void main() { gl_FragColor = vec4(gl_TexCoord[0].x < 0.5 ? 0.0 : 200.0/255.0, 0.0, 0.0, gl_TexCoord[0].x); }\n",
		callback, video::EMT_TRANSPARENT_ALPHA_CHANNEL_REF);
	nextCell();
	use(tested);
	quad(White);
	want(Background, "alpha test drops below one half", -5, 0);
	want(Red, "alpha test keeps above one half", 5, 0);

	// tangents and binormals are the second and third texture coordinates
	const s32 tangents = add(
		"void main()\n"
		"{\n"
		"	gl_Position = ftransform();\n"
		"	gl_FrontColor = vec4(gl_MultiTexCoord1.xy, gl_MultiTexCoord2.z, 1.0);\n"
		"}\n",
		"void main() { gl_FragColor = gl_Color; }\n");
	nextCell();
	use(tangents);
	{
		video::S3DVertexTangents v[4];
		const f32 x[4] = { -0.5f, 0.5f, 0.5f, -0.5f };
		const f32 y[4] = { 0.5f, 0.5f, -0.5f, -0.5f };
		for (u32 i=0; i<4; ++i)
		{
			v[i].Pos.set(x[i], y[i], 0.5f);
			v[i].Color = White;
			v[i].Tangent.set(Full, 0.f, 0.f);
			v[i].Binormal.set(0.f, 0.f, Full);
		}
		Driver->drawVertexPrimitiveList(v, 4, Indices, 2, video::EVT_TANGENTS, scene::EPT_TRIANGLES, video::EIT_16BIT);
	}
	want(SColor(255, 200, 0, 200), "tangent and binormal");

	// gl_NormalMatrix, gl_Normal and the modelview and projection matrices
	const s32 matrices = add(
		"varying vec3 normal;\n"
		"void main()\n"
		"{\n"
		"	gl_Position = gl_ProjectionMatrix * (gl_ModelViewMatrix * gl_Vertex);\n"
		"	normal = gl_NormalMatrix * gl_Normal;\n"
		"}\n",
		"varying vec3 normal;\n"
		"void main() { gl_FragColor = vec4(-normal.z * 200.0/255.0, 0.0, 0.0, 1.0); }\n");
	nextCell();
	use(matrices);
	quad(White);
	want(Red, "normal matrix and a varying");

	// only one stage of the application, the other the fixed function one
	const s32 vertexOnly = add(
		"void main()\n"
		"{\n"
		"	gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n"
		"	gl_FrontColor = vec4(1.0, 1.0, 1.0, 1.0);\n"
		"	gl_TexCoord[0] = gl_MultiTexCoord0;\n"
		"}\n", 0);
	const s32 pixelOnly = add(0,
		"uniform sampler2D uFirst;\n"
		"void main() { gl_FragColor = gl_Color * texture2D(uFirst, gl_TexCoord[0].st); }\n");
	expect(vertexOnly != -1 && pixelOnly != -1, "materials with one shader");
	{
		video::SMaterial m = material(vertexOnly);
		m.setTexture(0, green);
		Driver->setMaterial(m);
		nextCell();
		quad(Red);
		want(Green, "vertex shader with the fixed fragment stage");

		m.MaterialType = (video::E_MATERIAL_TYPE)pixelOnly;
		Driver->setMaterial(m);
		nextCell();
		quad(White);
		want(Green, "fragment shader with the fixed vertex stage");
	}

	// a newer GLSL with its own output
	const s32 modern = add(
		"#version 330 compatibility\n"
		"out vec3 colour;\n"
		"void main() { colour = gl_Color.rgb; gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex; }\n",
		"#version 330\n"
		"in vec3 colour;\n"
		"out vec4 result;\n"
		"void main() { result = vec4(colour, 1.0); }\n");
	nextCell();
	use(modern);
	quad(Red);
	want(Red, "GLSL 3.30");

	// gl_FragCoord counts from the bottom, on the screen and in a target
	class CHalf : public video::IShaderConstantSetCallBack
	{
	public:
		virtual void OnSetConstants(video::IMaterialRendererServices* services, s32)
		{
			const video::IVideoDriver* driver = services->getVideoDriver();
			const core::dimension2du size = driver->getCurrentRenderTargetSize();
			// the middle of the view port, counted from the bottom
			const f32 half = (f32)size.Height - (f32)driver->getViewPort().getCenter().Y;
			services->setPixelShaderConstant("uHalf", &half, 1);
			services->setVertexShaderConstant("uMatrix", core::IdentityMatrix.pointer(), 16);
		}
	};
	CHalf* half = new CHalf();
	const s32 coordHalf = add(VertexSource,
		"uniform float uHalf;\n"
		"void main() { gl_FragColor = gl_FragCoord.y < uHalf ? vec4(200.0/255.0,0,0,1) : vec4(0,200.0/255.0,0,1); }\n",
		half);
	half->drop();
	expect(coordHalf != -1, "a shader with gl_FragCoord");
	nextCell();
	use(coordHalf);
	quad(White);
	want(Green, "gl_FragCoord above the middle", 0, -5);
	want(Red, "gl_FragCoord below the middle", 0, 5);

	// hardware buffers and wireframe
	{
		scene::SMeshBuffer* buffer = new scene::SMeshBuffer();
		buffer->Vertices.push_back(S3DVertex(-0.5f, 0.5f,0.5f, 0,0,-1, Red, 0,0));
		buffer->Vertices.push_back(S3DVertex( 0.5f, 0.5f,0.5f, 0,0,-1, Red, 1,0));
		buffer->Vertices.push_back(S3DVertex( 0.5f,-0.5f,0.5f, 0,0,-1, Red, 1,1));
		buffer->Vertices.push_back(S3DVertex(-0.5f,-0.5f,0.5f, 0,0,-1, Red, 0,1));
		for (u32 i=0; i<6; ++i)
			buffer->Indices.push_back(Indices[i]);
		buffer->setHardwareMappingHint(scene::EHM_STATIC);
		// enough vertices for the driver to make buffers
		Driver->setMinHardwareBufferVertexCount(1);
		nextCell();
		use(plain);
		Driver->drawMeshBuffer(buffer);
		want(Red, "a hardware buffer");

		nextCell();
		video::SMaterial m = material(plain);
		m.Wireframe = true;
		Driver->setMaterial(m);
		Driver->drawMeshBuffer(buffer);
		want(Background, "wireframe is hollow", 4, -2);
		want(Red, "wireframe edge", 0, 0);
		buffer->drop();
	}

	// a built in material and a 2d draw between those of shaders
	nextCell();
	{
		video::SMaterial m = material(video::EMT_SOLID);
		Driver->setMaterial(m);
		quad(Green, 0.8f, 0.6f);
		const u32 before = callback->Materials;
		use(plain);
		quad(Red, 0.3f);
		want(Red, "shader after a built in material");
		want(Green, "built in material before a shader", 12, 0);
		expect(callback->Materials == before+1, "OnSetMaterial again after another material");
	}

	// shader errors
	expect(add(VertexSource, "void main() { gl_FragColor = nothing; }\n") == -1, "a shader with an error");
	expect(add("void main() { gl_Position = ; }\n", 0) == -1, "a vertex shader with an error");
	expect(add(VertexSource, "#if 1\nvoid main() {}\n") == -1, "an unfinished directive");
	expect(add("varying vec3 v; void main() { v = gl_Vertex.xyz; gl_Position = gl_Vertex; }\n",
		"varying vec2 v; void main() { gl_FragColor = vec4(v, 0, 1); }\n") == -1, "varyings which do not match");
	expect(add(0, 0) == -1, "no shader at all");
	expect(Gpu->addShaderMaterial("!!ARBvp1.0\nEND\n", "!!ARBfp1.0\nEND\n") == -1, "assembly shaders");

	// into a target, the picture the same way up as on the screen
	Driver->setRenderTarget(target, true, true, Black);
	{
		core::matrix4 up;
		up.setTranslation(vector3df(0, 0.5f, 0));
		use(tinted);
		setTint(Full, 0, 0);
		Driver->setTransform(video::ETS_WORLD, up);
		quad(White, 0.25f);
		Driver->setTransform(video::ETS_WORLD, core::IdentityMatrix);
		Driver->setRenderTarget(0, false, false);
		pixel(target, 32, 16, Red, "a shader in a target, upper quad");
		pixel(target, 32, 48, Black, "a shader in a target, nothing below");

		Driver->setRenderTarget(target, true, true, Black);
		use(coordHalf);
		quad(White, 1.f);
		Driver->setRenderTarget(0, false, false);
		pixel(target, 32, 10, Green, "gl_FragCoord in a target, top");
		pixel(target, 32, 54, Red, "gl_FragCoord in a target, bottom");
	}

	// two targets at once
	const s32 multiple = add(VertexSource,
		"void main()\n"
		"{\n"
		"	gl_FragData[0] = vec4(200.0/255.0, 0.0, 0.0, 1.0);\n"
		"	gl_FragData[1] = vec4(0.0, 200.0/255.0, 0.0, 1.0);\n"
		"}\n", callback);
	{
		core::array<video::IRenderTarget> targets;
		targets.push_back(video::IRenderTarget(target));
		targets.push_back(video::IRenderTarget(other));
		Driver->setRenderTarget(targets, true, true, Black);
		use(multiple);
		quad(White);
		Driver->setRenderTarget(0, false, false);
		pixel(target, 32, 32, Red, "gl_FragData 0");
		pixel(other, 32, 32, Green, "gl_FragData 1");

		// gl_FragColor goes to every target
		setTint(0, 0, Full);
		Driver->setRenderTarget(targets, true, true, Black);
		use(tinted);
		quad(White);
		Driver->setRenderTarget(0, false, false);
		pixel(target, 32, 32, Blue, "gl_FragColor in the first target");
		pixel(other, 32, 32, Blue, "gl_FragColor in the second target");
	}

	Driver->endScene();

	video::IImage* shot = Driver->createScreenShot();
	expect(shot != 0, "createScreenShot");
	if (shot)
	{
		for (u32 i=0; i<Checks.size(); ++i)
			compare(shot->getPixel(Checks[i].X, Checks[i].Y), Checks[i].Color, Checks[i].What, Checks[i].X, Checks[i].Y);
		if (const char* file = getenv("IRR_SAVE"))
			Driver->writeImageToFile(shot, file);
		shot->drop();
	}

	callback->drop();
	device->drop();

	printf("%u checks, %d failures\n", CheckCount, Failures);
	return Failures ? 1 : 0;
}
