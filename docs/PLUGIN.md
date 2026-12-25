# Plugins

How a plugin joins the engine. `tests/Plugins/Example` is a small one that adds one of everything.

## What a plugin is

A folder with a manifest and up to two native modules:

```
MyPlugin/
  Plugin.json
  bin/<platform>/MyPlugin.Runtime.dll   what a game needs while it runs
  bin/<platform>/MyPlugin.Editor.dll    what only the editor needs
```

```json
{
  "format": 1, "kind": "Plugin", "version": 1,
  "plugin": {
    "Id": "example.terrain-tools",
    "Name": "Terrain tools",
    "Note": "What it is for, in a sentence.",
    "Version": "1.2.0",
    "EngineApi": "1.0",
    "Runtime": "MyPlugin.Runtime",
    "Editor": "MyPlugin.Editor",
    "Requires": [{ "Id": "example.other", "Version": "1.0" }]
  }
}
```

- `Id` never changes; it is the prefix of everything the plugin registers: component `example.terrain-tools/Brush`, command
  `example.terrain-tools/Raise`. Two plugins can therefore not collide, and a name says whose it is.
- `<platform>` is `windows-x64`, with `-debug` and `-asan` after it for builds of that kind. `AddEnginePlugin` finds the name.
- The runtime module never links or loads the editor module. An exported game gets the manifest and the runtime module only, so
  the rule "no plugin's editor part in a game" is kept by what is copied, not by care.
- A project names the plugins it uses in its project file, each with the version it was last used with and what the plugin has
  set for this project. Plugins are loaded when a project opens, not when the editor starts.
- **A plugin is a program.** Opening a project runs its plugins, also those in its own `Plugins/` folder. Open only projects
  whose plugins you trust.

## How to make one

In a repository of its own:

```cmake
cmake_minimum_required(VERSION 3.28...4.4)
project(TerrainTools LANGUAGES C CXX)
include(${ENGINE_FOLDER}/cmake/EnginePlugin.cmake)   # the engine's source folder; the engine itself is not built
AddEnginePlugin(TerrainTools FOLDER ${CMAKE_BINARY_DIR}/TerrainTools MANIFEST Plugin.json
	RUNTIME Runtime.cpp EDITOR Editor.cpp)
```

```cpp
#include "Engine/PluginApi/PluginExport.h"

class TerrainPlugin final : public Engine::Plugin
{
	Engine::Result<void> Register(Engine::PluginRegistrar& registrar) override { return registrar.AddComponent<Brush>(); }
};
ENGINE_PLUGIN(TerrainPlugin)
```

The editor finds it with `--plugins <folder>`, or in the project's `Plugins/`, or in `Plugins/` of the user's folder.
`Plugin.List` tells what was found, `Plugin.Use` adds one to the project, `Plugin.Reload` loads it anew after a build.

What it may use: the headers listed in `cmake/PluginApi.cmake`, nothing else. `Engine/PluginApi/Plugin.h` and
`Editor/PluginApi/EditorPlugin.h` are where to begin.

## Why native modules behind an interface

The engine is a static library (`SPEC.md`, section 4), so a plugin cannot link it: it would carry a second copy of the log, the
device and the type registry. It links `engine_base` instead, the part of the engine that keeps no state (values, files, JSON,
pictures, described types), of which two copies do no harm. Everything else it reaches through the interfaces it is handed. The
log is not in `engine_base`, so a plugin that uses it by mistake does not link.

Rejected: the engine as a shared library, which breaks a fixed choice; plugins compiled into the editor, which makes users of a
plugin build the engine; Lua plugins, which cannot read binary formats fast enough. A Lua kind may still come later for editor
tools; the interface has nothing against it.

Plugins are built from source for the engine they are for, with the same compiler, as in Unreal. C++ types of the standard
library cross the border, so this is checked before any of them does.

## Versions

Each module exports a C function that gives out plain data only and is safe to call whatever built it (`PluginStamp.h`):

| Checked | Rule |
|---|---|
| `StructSize`, `Magic` | not a module of a plugin otherwise |
| `ApiMajor` | equal. It goes up when something that exists changes its meaning or goes away |
| `ApiMinor` | not newer than the engine's. It goes up when something is added |
| `Build` | equal: compiler and its version, C++ runtime (debug or release), platform |
| `Key` | equal: a checksum over all headers a plugin may use, made while building |
| `Requires` in the manifest | those plugins are used by the project, with the same first number and at least this version, and load first |
| `Version` in the project | the plugin is not older than the one the project was used with, because it may not know the data |

A header for plugins that includes one that is not for them stops the build: the key would say nothing about it.

Data has versions of its own, independent of the plugin's: each described type has a number, and an `Upgrade` brings older data
to the present one, as for the engine's own components.

## What a plugin can register

All through `PluginRegistrar`, inside `Plugin::Register`. Each call returns an error that says what is wrong and what would be
valid, and what was registered is remembered as the plugin's, so that it can all be taken out again.

| What | Module | How it behaves |
|---|---|---|
| **Component types** | both | The same registration the engine's own components use. Serialization, inspector, Lua and automation follow from it |
| **Systems** | both | Called in every step of a game, after or before named ones. `PluginStep::Physics` tells what touches what, which joints broke and what a ray hits (`PHYSICS.md`); bodies are moved through their components. `PluginStep::Audio` plays sounds (`AUDIO.md`); one that uses it and names no other says `.Before = "Sound"`, or it is heard a step late |
| **Importers** | both | Files of the project to assets, of the engine's kinds or its own. With `Content` they are made and changed in the editor like materials |
| **Asset providers** | both | Assets that lie outside the project, read-only, listed at once and loaded on demand: another program's files, an archive. Each has a stable id made from the plugin, the provider and its key there, so references survive. A provider says whether its assets may be copied into an export; if not, the export names them and leaves them out. One of the kind `Prefab` can be a whole level of a foreign format: what is changed on a copy is saved with the scene, and everything else comes from the provider each time (`PREFABS.md`; "Ring" in the example) |
| **Functions for scripts** | both | `AddFunction<Gust, Damage>("Blow", note, run)`: a described struct for what it takes, one for what it gives back, `void` for neither. Scripts write `Plugins["<plugin>"].Blow{ Strength = 3 }`; checks, `Script.Api` and the text editors' hints follow. It gets what a system gets, and may change the world (`LUA.md`) |
| **Settings** | both | A described struct for each user, one for each project. What a project has set is undone like everything in it |
| **Commands** | editor | See below |
| **Queries** | editor | Commands that only tell something. They have no menu entry and no undo step |

To come, each with what it is about:

| What | With |
|---|---|
| Panels, pages of the bottom bar, asset views and thumbnails, inspector parts, viewport parts (icons, lines, handles, overlays), shader nodes, project types | the editor window (milestone 4) |
| Material kinds: parameters, and an HLSL function that fills the engine's surface structure. The structure is there (`Surface.hlsli`), and so is what compiles such a function, keeps it for games and gives it its numbers (`SHADERS.md`); what a plugin registers is not | plugins in the window (4) |

Not offered: Vulkan, NVRHI, EnTT, ImGui or files of the editor. What proves missing is added to the interface, not worked
around.

## Commands: one layer, no private path

- A command is registered once: name, label, note, **arguments as a described struct**, and a function. From that come the menu
  entry, the automation method with its schema, the MCP tool and the undo step. None of these can be registered alone.
- The function of an edit gets an `EditAccess`. All that it does with it in one call is one undo step, and is taken back as a
  whole when it fails. A plugin never writes undo code, and the history never holds a plugin's code, only records of values
  before and after. A plugin can thus go without breaking the history.
- `EditorHost::Run` runs any other command, also several between `Edit.BeginGroup` and `Edit.EndGroup`. Only not in the middle
  of an edit.
- What is written outside of the project (a mod's files, for example) is an action, not an edit: it cannot be undone, and its
  note has to say so.

## Life

```
found -> checked -> loaded -> registered -> started -> stopped -> taken out -> unloaded
```

| Step | What happens |
|---|---|
| found | Folders are searched: the project's `Plugins/`, those given to the program, the user's. Manifests are read; nothing is run |
| checked | Manifest, versions, requirements. A circle is an error that names its members |
| loaded | A copy of the module is opened, so that a compiler can replace the file meanwhile. Its stamp is compared, its `Plugin` made |
| registered | `Register` is called. If it fails halfway, all of it is taken out again: a plugin is there whole or not at all |
| started | `Start(host)`: may begin work on other threads, through `RunTask` only |
| stopped | `Stop()`. Tasks still running are asked to end and waited for, and named in the log if that takes longer than a second |
| taken out | Its commands, systems, importers and providers go. Its components on entities become *kept* components (below) |
| unloaded | The object is destroyed, then the module closed. If somebody still holds one of its assets, the module stays in memory until that is let go: whatever a plugin gave out holds the module that made it |

The editor's module comes after the one for games and goes before it. A plugin is not loaded or taken out while a game is
played or while a plugin's own code is running; it happens right after.

## When it fails

- **It cannot be loaded**: the project opens without it. Its components are *kept*: shown as raw data with the plugin's name,
  and written back when saving, byte for byte the same. Opening a project without a plugin never loses work. The same holds for
  settings that cannot be read.
- **It throws**: every call into a plugin goes through one guard (`PluginGuard.h`) that catches exceptions and logs plugin, part
  and message. An edit is rolled back as a whole; a function that a script called stops that script; a system stops for that game, because nobody knows what it would do without
  the step that failed; a file is an asset with a problem; a check or an upgrade that throws is data that cannot be read.
  `Plugin.List` shows the last message of each part.
- **It uses an entity that is gone**: an exception too, not a crash.
- **It crashes or hangs**: native code in the same process takes the editor with it, and only a second process would change
  that. While a plugin is loaded, a file says so (`PluginsBeingLoaded/`). One that ended the program is left out the next time,
  until `Plugin.Reload` asks for it.
- **In an exported game** a runtime module that cannot be loaded ends the game with a message (milestone 6).

## Tests

`tests/Editor/TestPlugins.cpp` with three plugins: one that adds one of everything, one that throws in each of its functions in
turn, one from "another compiler". Among them: loading and taking out in a loop, also under AddressSanitizer and with assets
still held; a scene saved without its plugin, compared byte for byte; the history across the coming and going of a plugin. A
fourth builds the example outside of the engine's build, as somebody else would.
