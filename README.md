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

Work in progress; `TODO.md` has the steps.

## Source

```sh
git clone https://github.com/akadjoker/irrlicht-prisma.git
cd irrlicht-prisma
git submodule update --init
git -C external/prisma submodule update --init
```

## Layout

```text
include/           the public API
source/Irrlicht/   the engine
examples/          the Irrlicht examples
media/             their models, textures and maps
external/prisma    the rendering backend, which brings zen_plataform
```

## Licence

The Irrlicht Engine is Copyright (C) 2002-2012 Nikolaus Gebhardt; see `doc/irrlicht-license.txt`.
