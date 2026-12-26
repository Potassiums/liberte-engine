# Liberté Engine

A small game engine with an editor, for 3D and 2D, on Windows, Linux and macOS.

It is at its beginning: [docs/STATUS.md](docs/STATUS.md) says what works.

## Build

You need git, [CMake](https://cmake.org) 3.28 or newer and a C++20 compiler. The first configure downloads the libraries
(about 40 MB) into `.deps/`; after that no network is needed.

**Windows 10/11**: Tested with MSVC 14.51 and VS2026, choosing "Desktop development with C++" when using a Visual Studio Installer works.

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

## Use it

Start `build/windows/bin/Debug/editor.exe`, or the faster one in `Release` if you built that. It shows the projects that
were open here last and can make a new one, flat or as a play area to walk around in. F1 shows all keys; the right mouse
button in the picture looks around, and W A S D fly while it is held. What you set is kept in `Editor.json` in
`%LOCALAPPDATA%/liberte-engine`.

## Use it from an agent or a program

Everything the editor can do, other programs can have it do, with its window or without one. It is an MCP server when it is
started with `--mcp`. For Claude Code, put this into a file `.mcp.json` in the folder you work in; other MCP clients take the
same command and arguments:

```json
{
  "mcpServers": {
    "liberte-engine": {
      "command": "<this folder>/build/windows/bin/Debug/editor.exe",
      "args": ["--mcp"]
    }
  }
}
```

Then ask, for example: "Make a project in C:/Games/Hall, import this glTF model, light it with a sun and show me a picture of
it."

`"--project", "<folder>"` opens a project at once, `"--plugins", "<folder>"` finds plugins there. `"--attach"` uses an editor
that is running already, so that you see in its window what the agent does. An editor without a window makes no sound, unless
`"--sound"` allows it.

Without MCP, `editor --headless` prints one line with its address and the token of this run, and answers JSON-RPC 2.0:

```
curl http://127.0.0.1:<port>/rpc -H "Authorization: Bearer <token>" \
    -d '{"jsonrpc": "2.0", "id": 1, "method": "Entity.Create", "params": {"Name": "Tree"}}'
```

`Editor.Commands` lists all there is, with the arguments of each. Only programs on this computer that know the token are
answered. `Editor.Quit` ends it.

## Tests

- `ctest --preset windows-debug -LE gpu` leaves out what needs a graphics card.
- The rendering tests check with Vulkan's validation layers where they are found. Without the Vulkan SDK, build them once
  with `cmake -P tools/BuildValidationLayers.cmake` (a few minutes, into `.deps/`, nothing is installed) and configure again.
- `ENGINE_ADAPTER=nvidia` picks a graphics card by part of its name.
- `TestStarter RenderTests --test-case="*1920*" --no-skip` in `build/windows/bin/Release` measures the renderer.
- A rendering test that fails leaves its picture and the differences in `tests/Output/`.

## More

- [docs/SPEC.md](docs/SPEC.md): what is to be built
- [docs/STATUS.md](docs/STATUS.md): how far it is
- [docs/DECISIONS.md](docs/DECISIONS.md): why it is as it is
- [docs/RENDERER.md](docs/RENDERER.md): how it draws, what its limits are, how fast it is
- [docs/ATMOSPHERE.md](docs/ATMOSPHERE.md): sun, moon and sky
- [docs/ANIMATION.md](docs/ANIMATION.md): how characters move
- [docs/LUA.md](docs/LUA.md): how scripts say what happens in a game, and [docs/LUA_API.md](docs/LUA_API.md): what they can call
- [docs/PREFABS.md](docs/PREFABS.md): things that are built once and placed many times
- [docs/PHYSICS.md](docs/PHYSICS.md): what is solid, what falls and what holds together
- [docs/PARTICLES.md](docs/PARTICLES.md): fire, smoke and sparks
- [docs/AUDIO.md](docs/AUDIO.md): sounds and music
- [docs/2D.md](docs/2D.md): flat games
- [docs/INTERFACE.md](docs/INTERFACE.md): menus, health bars and texts in a game
- [docs/WINDOW.md](docs/WINDOW.md): the editor's window
- [docs/MODELLING.md](docs/MODELLING.md): making shapes in the editor
- [docs/PLUGIN.md](docs/PLUGIN.md): how plugins work
- [AGENTS.md](AGENTS.md): rules for working on the code
- [THIRD_PARTY.md](THIRD_PARTY.md): libraries and their licences

No licence has been chosen for this project yet, so all rights are reserved.
