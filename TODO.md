# Steps

- [x] 1. CMake build of the engine as a static library with only the null driver, on Linux
- [x] 2. Device on zen_plataform: window, events, cursor, timer; headless mode that saves a PNG
- [x] 3. prisma driver, 2D: images, text, rectangles, lines; example 05 (GUI) and 06
- [x] 4. prisma driver, 3D: mesh buffers, every built-in material, lights, fog; examples 01, 02, 04, 07, 12
- [x] 5. Render targets, stencil shadows, occlusion queries; examples 08, 13, 26
- [x] 6. Shaders of the application; examples 10, 11, 16
- [x] 7. Remove the old devices and drivers
- [ ] 8. Same pictures on Vulkan and OpenGL for every example

## Found in prisma

The paths below are under `external/prisma`.

- `libprisma/include/prisma/rhi/Types.h:353` (`AddressMode`), all backends: no clamp to border and no
  mirror once. `ETC_CLAMP_TO_BORDER` and `ETC_MIRROR_CLAMP*` repeat the texture instead.
- `libprisma/include/prisma/rhi/Types.h:360` (`SamplerDesc`), all backends: no LOD bias, so
  `SMaterialLayer::LODBias` does nothing.
- `libprisma/include/prisma/rhi/Types.h` (pipeline state), all backends: no line width, so
  `SMaterial::Thickness` does nothing for lines.
- `libprisma/include/prisma/rhi/Types.h` (`PipelineDesc`), all backends: a `wireframe` flag only, no
  point polygon mode, so `SMaterial::PointCloud` draws filled triangles.
- `libprisma/src/prisma/rhi/vulkan/VulkanDriver.cpp:4518` and `gl/GLDriver.cpp:3546`, all
  backends: `readPixels` takes RGBA8 textures only, so a floating point render target cannot be
  read. Expected: the texels in the format of the texture. Happens: `ITexture::lock` returns 0 for
  `ECF_R16F` to `ECF_A32B32G32R32F` targets. Case: `addRenderTargetTexture` with `ECF_A32B32G32R32F`,
  then `lock`.
- `libprisma/include/prisma/rhi/Driver.h` (`queryResult`), Vulkan `VulkanDriver.cpp:3049` and OpenGL
  `GLDriver.cpp:2727`: a query begun again before its result was read gives no way to tell which
  run a result is of, and after the newest one was read an older one comes back (read in the
  code, not run). Irrlicht wants the result of the last run, so the driver makes one prisma query
  per run.
- `libprisma/src/prisma/rhi/gl/GLDriver.cpp` (`mapBuffer`, then `updateBuffer`), OpenGL on NVIDIA
  580.196.11: a partial `updateBuffer` after a `mapBuffer` of the same buffer can be lost, with no
  GL error. Always for `Static` and `Dynamic` buffers, for `Stream` when it was already written in
  that frame. Mesa keeps the write. Irrlicht does not map buffers, so it does not meet this.

## Missing in zen_plataform

- No list of video modes, only the current one of each monitor: `getVideoModeList` has one entry per
  monitor.
- A window cannot be made inside an existing one: `SIrrlichtCreationParameters::WindowId` is ignored.
- The X11 window has no `_NET_WM_PID`.

## Left out so far

- Anti-aliasing (multisampling, line and point smoothing, alpha to coverage), joysticks, gamma,
  `sourceRect` and `videoData` of `beginScene`.
- Texture layers 2 and 3: no built-in material samples them, only the shaders of an application do.
- `EBO_MIN_ALPHA`, `EBO_MAX_ALPHA` and the `_FACTOR` operations are plain minimum and maximum.
- Shaders other than GLSL: assembly (`addShaderMaterial`), HLSL, Cg and geometry shaders. The
  calls return -1 with a log and `queryFeature` says false for them.
- The colour mask and blend settings of `IRenderTarget`: every target of an MRT takes those of the
  material (`EVDF_MRT_BLEND`, `EVDF_MRT_COLOR_MASK` and `EVDF_MRT_BLEND_FUNC` are false). The
  frame buffer cannot be one of several targets.
- Only textures of `addRenderTargetTexture` can be a render target.

## Render targets

- A target is drawn upside down in clip space, so its texture has the top row first like an image.
- Targets of one size share a depth and stencil buffer, as in the OpenGL driver. It always has a
  stencil, which the one of the OpenGL driver lacks, so shadows also work in a target.
- Changing from the frame buffer right after `beginScene` costs a pass which only clears it.

## Shaders of the application

The driver translates the old GLSL of an application and compiles it at run time with glslang.
`#version 330` shaders with `in` and `out` between the stages also work. Not covered:

- `gl_LightSource`, `gl_FrontMaterial`, `gl_Fog` and the inverse and transpose matrices:
  such a shader does not compile. `gl_ClipVertex` is ignored.
- Samplers other than a single `sampler2D` (no cube, shadow, 3D or array samplers).
- Uniform blocks of the shader, and initial values of uniforms (dropped with a warning).
- Vertex attributes of the application, also `in` inputs of a vertex shader: they read zero.
- Non square matrices and `uint` cannot be set, as in the OpenGL driver of 1.8.5.
- A shader which reads a render target with coordinates of its own sees the top row first; in the
  OpenGL driver of 1.8.5 the bottom row was first (not compared).
- `setBasicRenderStates` of a material renderer of the application does nothing.
- `dFdy` in a render target and `gl_PointCoord` are not tested.
