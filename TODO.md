# Steps

- [x] 1. CMake build of the engine as a static library with only the null driver, on Linux
- [x] 2. Device on zen_plataform: window, events, cursor, timer; headless mode that saves a PNG
- [x] 3. prisma driver, 2D: images, text, rectangles, lines; example 05 (GUI) and 06
- [ ] 4. prisma driver, 3D: mesh buffers, every built-in material, lights, fog; examples 01, 02, 04, 07, 12
- [ ] 5. Render targets, stencil shadows, occlusion queries; examples 08, 13, 26
- [ ] 6. Shaders of the application; examples 10, 11, 16
- [x] 7. Remove the old devices and drivers
- [ ] 8. Same pictures on Vulkan and OpenGL for every example

## Found in prisma

The paths below are under `external/prisma`.

- `libprisma/src/prisma/rhi/vulkan/VulkanDriver.cpp:6953`, Vulkan: `VK_EXT_swapchain_colorspace` is
  enabled whenever the loader has it, also when the platform asks for no `VK_KHR_surface`. Expected:
  only together with the surface extension. Happens: validation error
  `VUID-vkCreateInstance-ppEnabledExtensionNames-01388` (the driver still works). Case: a
  `VulkanPlatform` whose `instanceExtensions` returns none and with no `createSurface` (off screen),
  `DriverDesc::debug` on. Every headless Vulkan run of this repository shows it.
- `libprisma/include/prisma/rhi/Types.h:353` (`AddressMode`), all backends: no clamp to border and no
  mirror once. `ETC_CLAMP_TO_BORDER` and `ETC_MIRROR_CLAMP*` repeat the texture instead.
- `libprisma/include/prisma/rhi/Types.h:360` (`SamplerDesc`), all backends: no LOD bias, so
  `SMaterialLayer::LODBias` does nothing.
- `libprisma/include/prisma/rhi/Types.h` (pipeline state), all backends: no line width, so
  `SMaterial::Thickness` does nothing for lines.

## Missing in zen_plataform

- No list of video modes, only the current one of each monitor: `getVideoModeList` has one entry per
  monitor.
- A window cannot be made inside an existing one: `SIrrlichtCreationParameters::WindowId` is ignored.
- The X11 window has no `_NET_WM_PID`.

## Left out so far

- Anti-aliasing, point sprite texture coordinates, joysticks, gamma, `sourceRect` and `videoData` of
  `beginScene`.
