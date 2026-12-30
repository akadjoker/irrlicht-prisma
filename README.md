# Irrlicht on prisma

The [Irrlicht Engine](https://irrlicht.sourceforge.io) 1.8.5 with two parts replaced:

- **Platform**: one device on [zen_plataform](https://github.com/akadjoker/zen_plataform) (window,
  input, time) in place of the Win32, X11, SDL, macOS and other devices.
- **Renderer**: one video driver on [prisma](https://github.com/akadjoker/prisma) (Vulkan, OpenGL 4.6,
  OpenGL ES 3, Direct3D 12) in place of the Direct3D 8/9, OpenGL and software drivers.

Everything else is Irrlicht as it was released: `irr::core`, its strings and containers, the scene
manager, the mesh loaders, the GUI and the public API. A program written for Irrlicht 1.8 should
compile without changes.

This is a hobby project. It is also a real test for prisma: an old engine that changes state between
draws, sends vertices from the CPU and expects a fixed function pipeline. What it finds missing or
wrong in prisma is fixed in prisma.

This is an altered version, not the original Irrlicht Engine. The first commit is the untouched
1.8.5 release, so `git diff` against it shows every change.

## Status

Work in progress; `TODO.md` has the steps. The 2D and the fixed function 3D side work: every built-in
material, lights, fog, hardware buffers, render targets (also several at once), stencil shadows and
occlusion queries, and the GLSL shaders of an application, which are translated and compiled at run
time with [glslang](https://github.com/KhronosGroup/glslang). Assembly, HLSL, Cg and geometry shaders
are not supported.

## Source

```sh
git clone https://github.com/akadjoker/irrlicht-prisma.git
cd irrlicht-prisma
git submodule update --init
git -C external/prisma submodule update --init
```

The first `submodule update` fetches prisma and glslang. An older clone needs it again for glslang.

## Build

Needs CMake 3.21, a C++17 compiler, `glslangValidator`, the Vulkan and OpenGL headers and what
zen_plataform needs for a window. mold is used when it is installed.

```sh
cmake -S . -B build -G Ninja
cmake --build build -j12
ctest --test-dir build
```

`IRRLICHT_BUILD_EXAMPLES` and `IRRLICHT_BUILD_TESTS` are on by default. All examples but
14 (Win32 only) are built. The tests draw headless and read pixels back: `draw2d`, `draw3d`,
`targets` (render targets, stencil shadows, occlusion queries) and `shaders`, each on Vulkan and
OpenGL. `draw3d_gl` fails on flat shading, a fault in prisma
listed in `TODO.md`. The examples load `../../media`, so run them from their own folder:

```sh
cd examples/05.UserInterface
../../build/bin/05.UserInterface
```

Environment variables read by the device:

| Variable | Effect |
|---|---|
| `IRR_BACKEND` | `vulkan` (default) or `gl`; with it or `IRR_HEADLESS` the examples do not ask for a driver |
| `IRR_HEADLESS=1` | no window; the timer advances 1/60 s per frame |
| `IRR_FRAMES=n` | `run()` returns false after n frames (1 when headless and not set) |
| `IRR_SAVE=file.png` | writes the last frame |
| `IRR_GPU_DEBUG=1` | validation layers and debug messages of the graphics API |
| `IRR_STATS=1` | logs the average frame time, draws, flushes and uploaded bytes at exit |

```sh
IRR_HEADLESS=1 IRR_FRAMES=60 IRR_SAVE=/path/shot.png ../../build/bin/05.UserInterface
```

## Layout

```text
include/           the public API
source/Irrlicht/   the engine
examples/          the Irrlicht examples
media/             their models, textures and maps
external/prisma    the rendering backend, which brings zen_plataform
external/glslang   the GLSL compiler, tag 16.7.0
```

## Licence

The Irrlicht Engine is Copyright (C) 2002-2012 Nikolaus Gebhardt; see `doc/irrlicht-license.txt`.
