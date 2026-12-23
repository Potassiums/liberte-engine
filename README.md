# Liberté Engine

A small 3D game engine with an editor, for Windows, Linux and macOS.

It is at its beginning: [docs/STATUS.md](docs/STATUS.md) says what works.

## Build

You need git, [CMake](https://cmake.org) 3.28 or newer and a C++20 compiler. The first configure downloads the libraries
(about 40 MB) into `.deps/`; after that no network is needed.

**Windows 11**: Visual Studio 2022 or newer with "Desktop development with C++".

```
cmake --preset windows
cmake --build --preset windows-debug
ctest --preset windows-debug
```

**Ubuntu 24.04**

```
sudo apt install build-essential ninja-build xorg-dev libwayland-dev wayland-protocols libxkbcommon-dev \
    libvulkan1 mesa-vulkan-drivers vulkan-validationlayers
cmake --preset linux
cmake --build --preset linux-debug
ctest --preset linux-debug
```

**macOS 26 on Apple silicon**: not proven yet. It needs Ninja, and `dxc` and KosmicKrisp from the Vulkan SDK.

```
cmake --preset macos
cmake --build --preset macos-debug
ctest --preset macos-debug
```

Put `release` in place of `debug` for the optimized build. The programs are in `build/<preset>/bin/`.

## Tests

- `ctest --preset windows-debug -LE gpu` leaves out what needs a graphics card.
- The rendering tests check with Vulkan's validation layers where they are found. Without the Vulkan SDK, build them once
  with `cmake -P tools/BuildValidationLayers.cmake` (a few minutes, into `.deps/`, nothing is installed) and configure again.
- `ENGINE_ADAPTER=nvidia` picks a graphics card by part of its name.
- A rendering test that fails leaves its picture and the differences in `tests/Output/`.

## More

- [docs/SPEC.md](docs/SPEC.md): what is to be built
- [docs/STATUS.md](docs/STATUS.md): how far it is
- [docs/DECISIONS.md](docs/DECISIONS.md): why it is as it is
- [docs/PLUGIN.md](docs/PLUGIN.md): how plugins work
- [AGENTS.md](AGENTS.md): rules for working on the code
- [THIRD_PARTY.md](THIRD_PARTY.md): libraries and their licences

No licence has been chosen for this project yet, so all rights are reserved.
