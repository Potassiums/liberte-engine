# Plugins

How a plugin joins the engine.

State: the design. Of this the core has what the interface will rest on (described types, components stored without knowing
their C++ type, kept components, undo without plugin code, commands that become automation methods and MCP tools by
themselves, a guard around each); the interface itself comes with milestone 4.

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
  "format": 1,
  "id": "example.terrain-tools",
  "name": "Terrain tools",
  "version": "1.2.0",
  "engineApi": "1.0",
  "runtime": "MyPlugin.Runtime",
  "editor": "MyPlugin.Editor",
  "requires": { "example.other": "1.0" }
}
```

- `id` never changes; it is the prefix of everything the plugin registers: component `example.terrain-tools/Brush`,
  command `example.terrain-tools/Raise`. Two plugins can therefore not collide, and a name says whose it is.
- The runtime module never links or loads the editor module. An exported game gets the manifest and the runtime module
  only, so the rule "no plugin's editor part in a game" is kept by what is copied, not by care. The export test lists the
  folder and fails if anything else is there.
- A project names the plugins it uses, with the version it was last saved with, in its project file. Plugins are loaded
  when a project opens, not when the editor starts.

## Why native modules behind an interface

The engine is a static library (spec, section 4), so a plugin cannot link it: it would carry a second copy of every
static object, with a second log and a second type registry. A plugin therefore links only `engine_plugin_api`, a
header-only CMake target of abstract classes and plain structures. Everything else it reaches through the `PluginHost`
it is handed. (Rejected: the engine as a shared library, which breaks a fixed choice; plugins compiled into the
editor, which makes users of a plugin build the engine; Lua plugins, which cannot read binary formats fast enough. A Lua
kind may still come later for editor tools; the interface has nothing against it.)

Plugins are built from source against the engine they are for, with the same compiler, as in Unreal. C++ types of the
standard library cross the border, so this is checked before any of them does (next section).

## Versions

Each module exports two C functions. The first gives out plain data only and is safe to call whatever built it:

```cpp
extern "C" const EnginePluginStamp* EnginePluginGetStamp();   // sizes, versions, build key: no C++ types
extern "C" Engine::Plugin* EnginePluginCreate();              // only called when the stamp fits
```

| Checked | Rule |
|---|---|
| `structSize`, `magic` | not a plugin module otherwise |
| `apiMajor` | equal. It goes up when something that exists changes its meaning or goes away |
| `apiMinor` | not newer than the engine's. It goes up when something is added |
| `buildKey` | equal: compiler and its major version, C++ runtime (debug or release), platform |
| `requires` in the manifest | those plugins are there, with the same major version, and load first |

Data has versions of its own, independent of the plugin's: each component type and asset kind has a number, and the
plugin registers a function that brings older data to the present one. This is the same mechanism the engine's own
components use.

## What a plugin can register

All through `PluginRegistrar`, inside `Plugin::Register`. Each call returns an error that says what is wrong and what
would be valid, and what was registered is remembered as the plugin's, so that it can all be taken out again.

| What | Module | How it behaves |
|---|---|---|
| **Component types** | runtime | The same registration the engine's own components use: name, fields with type, range, unit and note, version. Serialization, the inspector, Lua and automation follow from it; the plugin writes none of that |
| **Systems** | runtime | Called at fixed step or at frame, after or before named engine systems |
| **Asset kinds** | runtime | A new kind of asset with its loader |
| **Asset sources** | runtime | A tree of assets that lie outside the project, read-only, listed and loaded on demand: another program's data files, an archive, a server. Each asset has a stable ID made from the source's id and its key there, so references survive restarts. A source says whether its assets may be copied into an export; if not, the export names them and leaves them out |
| **Prefab sources** | runtime | Entities made from a source's data: a whole level of a foreign format as one prefab. What the user changes on them is saved as the instance's overrides, exactly as for any other prefab, so only the differences are ever written |
| **Material kinds** | runtime | Parameters, and an HLSL function that fills the engine's surface structure. Lighting, shadows and fog stay the engine's |
| **Lua functions** | runtime | A table under the plugin's name. They appear in the generated API reference |
| **Importers** | editor | File extensions to assets, with settings described as fields |
| **Commands** | editor | See below |
| **Queries** | editor | Commands that only tell something. They have no menu entry and no undo step |
| **Settings** | editor | Fields, per user or per project; they appear in the settings window and in automation |
| **Panels** | editor | A dockable window with icon, default place, and the page of the bottom bar it belongs to |
| **Pages** | editor | A button in the bottom status bar with panels of its own |
| **Asset views** | editor | What opens when an asset is double-clicked; thumbnails; facts for the Content Browser |
| **Inspector parts** | editor | A drawer for one field type or component, in place of the plain rows |
| **Viewport parts** | editor | Icons, lines and handles for a component; an entry in the Show menu; an overlay |
| **Shader nodes** | editor | Nodes for the Shader Editor: sockets and the HLSL each writes |
| **Project types** | editor | A template for new projects, with its start scene, settings and layout |

Not offered: access to Vulkan or NVRHI, to EnTT, to ImGui's internals or to files of the editor. A panel draws with
`EditorUi`, the engine's own widgets (theme, buttons, property rows, lists, canvas), so a plugin looks like the rest and
survives a change of the UI library. What proves missing is added to the interface, not worked around.

## Commands: one layer, no private path

The spec's rule is that every edit goes through one command layer, and that a test fails if an editor command has no
automation equivalent. For plugins both hold by construction:

- A command is registered once: id, name, icon, shortcut, note, **parameters as fields**, and a function. From that come
  the menu entry, the automation method with its schema, and the undo step. There is no way to register one of these alone.
- The function gets an `EditContext` with the engine's edits: set a field, create, delete, reparent, instantiate a prefab,
  write a project file. All of them made in one call are one undo step. A plugin never writes undo code, and history
  never holds a plugin's code, only the engine's own records of values before and after. A plugin can thus be unloaded
  without breaking the history.
- A panel has no other way to change anything: it is given the scene to read as `const`, and `EditorUi`'s property rows
  and `Host().Run(command, arguments)` to change it.
- What only looks (selection, camera, open panels) is not an edit and is not undone, but it is a command too, so an agent
  can do it.

The parity test walks the registries with every known plugin loaded. Editing that writes outside the project (a mod's
overlay files, for example) is a command marked `WritesOutside`: it is logged with the paths it wrote, is not undone, and
the plugin has to declare the folders in its manifest (`"writes"`), which the user confirms the first time.

## Life

```
found -> checked -> loaded -> registered -> active -> stopped -> unregistered -> unloaded
              \________\____________\__________\-> failed (with the reason, kept until the project closes)
```

| Step | What happens |
|---|---|
| found | Folders are searched: the project's `Plugins/`, then the user's plugin folder. Manifests are read; nothing is run |
| checked | Manifest, versions and requirements. Order by requirement; a circle is an error that names its members |
| loaded | The module is opened, its stamp compared, its `Plugin` made |
| registered | `Register` is called. If it fails halfway, all of it is taken out again: a plugin is there whole or not at all |
| active | `Start(host)`: may begin background work, through the host's task runner only |
| stopped | `Stop()`: must have ended its work. Tasks still running are waited for, and named in the log if that takes long |
| unregistered | Everything it registered is taken out. Its components on entities become *kept* components (below), its panels close, its assets are let go |
| unloaded | The object is destroyed, then the module closed. If anything of it is still held (counted by the host) the module stays in memory and the log says what: never a dangling pointer |

A plugin can be reloaded while a project is open: the same path down and up again. On Windows the module is copied before
it is opened, so that a compiler can replace it meanwhile.

## When it fails

- **It cannot be loaded** (missing, other version, other compiler, its own error): the project opens without it. Its
  components are *kept*: shown in the inspector as raw read-only data with the plugin's name, and written back when saving,
  byte for byte the same JSON. Opening a project without a plugin therefore never loses work.
- **It throws**: every call from the host into a plugin goes through one guard that catches exceptions, logs plugin, call
  and message, and marks that part as failed. A panel shows the message and a button to try again; a system stops; a
  command is rolled back as a whole. After three failures of the same part it stays off until reloaded.
- **It hangs or crashes**: native code in the same process can take the editor with it, and no design short of a second
  process changes that. What is done: before a plugin is entered at load time its name is written to a marker file; when the
  editor finds the marker at the next start it asks before loading that plugin again. And unsaved work is written to a
  recovery file regularly, with or without plugins.
- **In an exported game** a runtime module that cannot be loaded ends the game with a message, since the game would not be
  itself without it.

## Tests that come with it

A small example plugin in `tests/Plugins/` that registers one of everything; one with a wrong stamp; one that throws in
every function in turn; unload and reload in a loop under AddressSanitizer; a scene with its components opened without
it, saved, and compared byte for byte; the export folder's listing.
