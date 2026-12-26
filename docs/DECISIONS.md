# Decisions

What was chosen, why, and what was rejected. Newest questions are at the end; an entry that is overturned stays and says
by which one.

## How the brief is read

**1. Where the brief contradicts itself, its three proof tests decide** (`SPEC.md`, section 1).

- *"Prefer fewer features that work completely" against section 10's six large features.* All six are in version 1, each in
  the smallest form that is complete: imported, editable, saved, scriptable, in the automation interface, tested,
  exported. Entry 12 says what that is for each. None may delay the proof tests, except skeletal animation.
- *Milestone 0 asks for CI on Windows, section 7 for three systems.* Milestone 0 needs Windows. The workflow describes all
  three from the start. Linux and macOS are postponed: the user said on 22 December 2026 that Linux is not needed for now, and
  macOS lacks a shader compiler. Their jobs are only started by hand. The code stays free of Windows outside of the few
  places that need it, so that the way back stays short; what that is worth is only known once it runs there.
- *"Finish each milestone before the next" against work that only waits for an answer.* A milestone that lacks nothing but an
  outside step (a repository, a payment) is called "done but for ..." in `STATUS.md`, and work goes on.

**2. The name** is Liberté Engine, chosen by the user on 22 December 2026, and `liberte-engine` wherever an accent would cause
trouble. It is written in one file, `cmake/Product.cmake`. The C++ namespace is `Engine` and stays so whatever the product is
called, because renaming a namespace through all code and all plugins gains nothing.

## Foundations

**3. Libraries are fetched by CMake at configure time**, each by commit and SHA-256, archives kept in `.deps/`. Rejected:
submodules (a clone without `--recursive` fails late and oddly), a package manager (another tool to install), copies in the
repository (200 MB of history). Cost: the first configure needs the network.

**4. Own code instead of a library** for what the brief's 200-line rule covers: PNG and its compression
(`Core/Deflate`, `Core/Image`), and JSON (milestone 1), where our own reader can also name line and column in every error.
JPEG, which glTF files contain, is beyond that rule: entry 22.

**5. Vulkan is called directly only to open the device and to present** (`VulkanFunctions.h`, about 40 functions found at
run time). Everything drawn goes through NVRHI. A machine without Vulkan gets a message instead of a program that won't
start. Rejected: linking the loader (needs the SDK), vk-bootstrap (not in the table, 200 lines).

**6. The adapter is chosen, not taken**: usable (Vulkan 1.3 and the listed features), then discrete before integrated before
software, then by memory. `GraphicsDeviceDesc::Adapter` or the environment variable `ENGINE_ADAPTER` picks one by part of
its name. A refusal lists every adapter found and why it won't do.

**7. Space: right-handed, +Y up, metres, forward is -Z; column vectors; reversed infinite depth.** glTF, Jolt and glm all
fit that without a conversion. The code this project takes over is left-handed with row vectors and is converted while it
is ported. A plugin for left-handed data mirrors it when reading. Rejected: left-handed throughout, which would turn every
imported glTF scene, animation and normal map around for the sake of one plugin.

**8. Validation is part of the tests.** Rendering tests open the device with Vulkan's validation layers (with
synchronization checks) and NVRHI's own, count their errors and demand zero; one test makes mistakes on purpose to show
that they are counted. Machines without the Vulkan SDK can build the layers from Khronos' sources into `.deps/` with
`tools/BuildValidationLayers.cmake`: nothing is installed. `ENGINE_REQUIRE_VALIDATION` makes their absence a failure.

**9. Visual Studio's generator on Windows, Ninja elsewhere**, both with several configurations in one build folder. It needs
no special command prompt, so the README's commands work anywhere. Rejected: Ninja on Windows, faster but only inside a
developer prompt.

**10. References for pictures are accepted by hand.** A test writes its picture to `tests/Output` and compares; nothing
copies it to `tests/References`. Whoever changes a reference looks at it first.

## Plugins

**11. Plugins are native modules in two parts, behind an interface**, declared by a manifest, loaded per project.
The design, with what was rejected, is `PLUGIN.md`. The brief has no plugin section; these follow from its rules:

- one registration of a component drives serialization, inspector, Lua and automation, for plugins as for the engine;
- a command is registered once and gets menu entry, automation method and undo together, so there is no private path;
- an exported game takes the runtime part only;
- data of a plugin that is missing is kept and written back unchanged, never dropped.

The interface was made at the beginning of milestone 4. More about it in 56 to 58.

## Section 10: features without a milestone

**12. Where they come, and what finished means.** For each also: components registered, saved, in the inspector, in Lua and
automation, in the feature test project, exported.

| When | Feature | Finished when |
|---|---|---|
| **3A**, right after the renderer | Skeletal animation | A skinned glTF character plays, loops, cross-fades and blends clips by a parameter; events fire at their time; clips are assets with keys that can be edited (the Animation page needs that); a hundred characters of 60 joints cost under 2 ms of processor time; reference pictures at fixed times. It comes this early because the editor's Animation page and the first plugin wait for it |
| **3B**, after 3A | Atmosphere | A sky from a place, a date and a time: sun, moon with its phase, stars, clouds high up and haze, which light the scene as a picture of a sky does now, change while running without a jump, and dim what is far away. Reference pictures at fixed times of a day; under 1 ms on the development machine (43) |
| **4A**, beside the editor | 2D, a wish of the user's (59) | Sprites from pictures and sheets, animated ones, tile maps and several layers are drawn in the right order, sharp to the pixel if wanted, and edited in a flat view: placing, cutting sheets, painting tiles. A new project can be a flat one. 100,000 sprites in under 2 ms on the development machine (63 says how far that was met). On the user's word it was begun before the editor's window; the tools in that window come with it. What moves and collides in it comes with gameplay (5), the proof is Tetris and a small platformer (7) |
| **5A**, after gameplay | Particles | Emitters simulated on the graphics card: bursts, rates, curves over life, forces, sprite sheets, collision with depth, soft edges. The same seed gives the same picture. 100,000 particles in under 2 ms on the development machine |
| 6, 7 | *Export and proof as in the brief* | From here on both proof games are rebuilt and replayed as tests, so nothing later can break them unnoticed |
| **8** | Terrain | A height field up to 4096 x 4096 with levels of detail without cracks, four painted layers, collision through Jolt; sculpting and painting are commands |
| **9** | Global illumination | Diffuse light that bounces, from probes updated while running by ray queries where the card has them, and baked into an asset for cards that don't. A test room with coloured walls agrees with a path-traced reference; no light leaks through a wall 20 cm thick; a moving light is followed within half a second |
| **10** | Ray tracing | Ray-traced shadows and reflections as a setting, with shadow maps and image-based light as before where it is off or missing. Needs 9's scene structures. Tested on the development machine, and on lavapipe if its ray queries hold up |
| **11** | Networking | One server decides, clients see: marked components are replicated, Lua calls across, movement is interpolated, over UDP with its own reliable channel. The physics game from the proof runs in two processes with 100 ms delay and 5 % loss made on purpose, and both agree |
| **12** | Finish | The brief's section 11 |

Global illumination and ray tracing after the proof, not with the renderer: the proof tests don't need them, and they are the
parts most likely to differ between three systems. The renderer of milestone 3 already asks for ray queries where present, so
the device needs no change then.

## The editor

**13. The gizmo and snapping of the existing editor are ported; ImGuizmo is not fetched.** ImGuizmo is in the brief's table,
but it lacks things the user approved one by one: the 3D cursor as a pivot, eight orientations (it has two), five pivots,
snapping to vertices, edges, faces and volumes, constraint to several objects each along its own axes, right-angle snapping
to edges, and the look. The user struck it from the table on 22 December 2026.

**60. What is selected and the view belong to the session, but are no steps of the history.** An agent and the user look at
the same scene, so an agent has to be able to ask what the user means by "this one", and to show them something. Each step
remembers what was selected before it, and undoing it selects that again. Rejected: selecting as a step of its own, which
would put a dozen clicks between two changes one wants to take back.

**61. Commands never act on the selection.** They are told which entities they are for. The window fills that in. So a script or an
agent does the same thing whatever the user clicks on meanwhile.

## The core

**14. A type is described by one function beside it** (`Reflect/Type.h`): names, limits, units, notes, version. JSON, checks,
paths such as `Keys[2].Time`, storage in a world, and later inspector, Lua and automation all walk that description.
Commands and the input map use the same, so there is one way to describe data. Rejected: macros around the struct, a code
generator (another tool in the build), EnTT's own reflection (its types would show everywhere, and in every plugin).

**15. Components are stored by their description, in one kind of pool.** EnTT gives out the entity handles and keeps the sparse
sets; the components lie beside them in pages. EnTT's typed storage would need each type at compile time, and a plugin's types
are not known then: there would be two kinds of storage and two paths through everything.

**16. A component is read as a whole or kept as a whole.** One of an unknown type, of a newer version or with a field that makes no
sense stays on its entity as the JSON it was, does nothing, is reported with file and line, and is saved again unchanged.
Rejected: filling in defaults for what cannot be read, which loses the user's data at the next save.

**17. Scene files are a flat list** in the outliner's order, each entity with its parent's id; components sorted by name; every
field written, also those that have their default value, so that a changed default changes no old scene; the versions of the
component types once at the top. Ids are 64 random bits. Rotations are quaternions in files, because only that is exact;
wherever one is read, three numbers in degrees are accepted as well, for people and agents.

**18. Undo is data, not code.** A command changes the scene only through `EditContext`, which notes each change with the state before
and after as JSON. So no command has an undo function that could be wrong, one that fails halfway is taken back by the same
means, and history survives a plugin being unloaded. Its price, a component's JSON for every change, is measured in
microseconds. Rejected: command objects with `Do` and `Undo` (twice the code, and the bugs are in the second half), copies of
the whole scene (too large for a level).

**19. All of the editor but its `main` is a library**, `editor_core`, so that tests and the headless mode run the same code as the
windows. The brief asks for an executable that links `engine`; it is that, with a name for its inside.

**20. Input is a stream of events, and whoever steps has a reader of its own.** Fixed steps and frames do not come in time with each
other. With one shared "was pressed" flag a press is seen twice or not at all; with a reader each it is seen exactly once by
both. Tests and automation push the same events as the window does.

## Tests

**21. No test can open a window, whatever goes wrong.** AddressSanitizer's DLL was missing once, and Windows put an error window on
the user's screen for every test. Now each program gets that DLL beside itself when it is built, from the folder of the
compiler that built it; a compiler without it is an error while configuring. On Windows `TestStarter` starts every test: it
turns off the windows for missing DLLs and crashes, which the programs it starts inherit, and it takes a program that hangs
down with it when `ctest` stops it after five minutes. Inside the programs `SendFailuresToStderr` does the same for assertions
and `abort`. Rejected: changing the system's PATH or its error reporting, which are the user's.

## Files from outside

**22. `stb_image` reads JPEG, and only JPEG** (allowed by the user on 22 December 2026). The brief names no library for it, glTF files
usually contain JPEG pictures, and a reader of our own would be about 700 lines. All its other formats are compiled out: PNG has
our reader, which checks the file's checksums, and what is not there cannot be attacked by a damaged file. Only
`ImageJpeg.cpp` includes it. JPEG has no checksum, so a damaged picture may come out wrong instead of as an error; the tests
make sure under AddressSanitizer that it does no harm.

## Automation

**23. One registry is the only door.** What the editor can do is an edit, an action or, new with milestone 2, a query, each
registered once. The JSON-RPC methods and the MCP tools are made from that list, so none can be missing; the parity test asks
for them through a real connection all the same. Arguments, components and project settings are told as JSON Schema (draft
2020-12), made from the described types, because that is what MCP wants and agents know. A test runs values through both the
schema and the reader and demands that they agree.

**24. JSON-RPC 2.0 in HTTP POST requests, on 127.0.0.1 only.** Any language can send those, `curl` too. The server is our own,
about 200 lines: messages with a Content-Length on connections that stay open, and nothing else of HTTP. The token has 128 random
bits, is new for every run, and is handed over in the program's output and in a file only the user can read. Requests that carry
an `Origin` or a foreign `Host` are refused even with the token: a page in a browser can reach 127.0.0.1 as well. Rejected: a
library (none is in the brief's table), WebSockets (nothing here needs to be told unasked), named pipes (different on every
system, and awkward from scripts).

**25. The server runs on the main thread**, asked once per turn of the main loop, and waits there when nothing else is to do. A
command from outside is thus the same as one from a menu, and nothing needs a lock. Its price: a long command holds up the
others, as it would hold up the window.

**26. The MCP server is a client of the JSON-RPC interface** and can do nothing that is not in there. `editor --mcp` is both in one
process: the MCP half has a thread of its own and asks through the same connection as any other program. With `--attach`
it asks an editor that is running already. Both kinds of the protocol are spoken: 2026-07-28, which has no handshake, and the
versions before it, since clients of both kinds are about. Tool names have `_` for `.`, because clients allow no dots.

**27. A project is a folder with a `Project.json`.** Its settings are a described type like any component, so commands, schema,
checks and versions come with it. Changing them is an edit like any other and can be undone, but they have a file of
their own and are saved by a command of their own. With a project open, files are named by their path in it, and a path that leads
out of it, also through a link, is refused.

**28. What is played is a copy of the scene.** Stopping throws the copy away, so nothing has to be put back and nothing can be
forgotten. Edits are refused meanwhile, with the reason, because they would seem to work and then be gone. Rejected: playing
in the scene and restoring it from a file, which loses what cannot be written.

**29. A game moves in fixed steps and never asks what time it is.** Whoever runs it says how much time has passed, or asks for so many
steps. The same input gives the same game, for tests and agents as for players. After a pause of more than a quarter of
a second the rest is let go instead of made up for.

## Assets

**30. Everything names an asset by its id, and the id lies beside the file**, in a small file of its own: `Crate.glb.asset`,
with the id, the file's size and hash, and how it is imported. Renaming or moving both changes nothing for the scenes; a file
moved without its label is found again by its content; a copy with a copied label gets an id of its own. When a picture or
`.bin` file changes that a model needs, the model is read again. Rejected: paths (every rename breaks scenes), one list for
the whole project (two people's changes collide in it, and it knows nothing of what is moved in the file manager).

**31. A model's parts are read from its file and never written out.** The id of a mesh, material or texture in a glTF file
follows from the file's id and the part's name, so it is the same on every computer and after every new export from the
modelling program. Its price: a part that is renamed there is another part here, and a material in a model can only be
changed in that model, or as a copy (`Asset.Create` with `From`). Rejected: unpacking a model into files, which are out of
date after the next export.

**32. The readers for glTF and `.hdr` are our own**, about 1,000 and 180 lines, because the brief's table has no library for
them. They take what the brief asks for (meshes, nodes, materials, textures) and lights, cameras, sparse and packed numbers,
`KHR_texture_transform`, `KHR_materials_emissive_strength` and `KHR_materials_unlit`. A file that needs another extension is
refused with what to change in the export. Damaged files are tried by the thousand under AddressSanitizer.

**33. A material places all its textures in the same way.** glTF allows each a place of its own, which would cost every
material five times the numbers. A file that uses that gets the first place for all, and a warning.

**34. Asset edits are written to the disk at once and can be undone.** A material has no window that could be closed without
saving, and other programs see the same file. Undo writes the state before; if another program has changed the file since, it
is left alone and the log says so. The scene does not count as changed by it. Files that are added, moved or imported are no
steps of the history: undoing would have to delete files. So whoever has undone a step that made a file and changed the
scene or another file, and then deletes that file, cannot do the step again and is told why. A step that only changed the
deleted file is passed over.

**35. A reference to something missing is refused when it is made and kept when it was there.** So a typing error is found at
once, and a scene whose texture was lost can still be edited and saved without losing the reference.

**36. Nothing is prepared on the disk yet.** Pictures are read, and their smaller versions made, whenever a project is opened
and something first needs them; textures are not compressed on the card. That is simple, and fast enough for scenes of
today's size. Compressed textures and packed assets come with export, milestone 6, which needs them anyway.

## The renderer

How it works is in `RENDERER.md`.

**37. Forward, with a depth pass before and lamps in cells.** One shader lights solid and transparent things alike, and any
material can have its own way of doing it. Rejected: deferred, which needs a second path for everything transparent and four
large pictures for every pixel, which hurts most on the small cards that the runtime should also run on.

**38. All textures are in one table** and materials in one buffer, so drawing never waits for something to be bound, and
equal meshes are drawn at once whatever their textures are. `GraphicsDevice` only takes cards that can do that.

**39. Light is counted in glTF's units** and never rescaled to look right: lux and candela, with an exposure to fit them to a
screen. Lamps end at a range, which nature does not know, because a lamp that reaches everywhere costs everywhere.

**40. FXAA smooths edges.** The brief leaves open how. It works on a single picture, so nothing smears when things move, and
tests see the same picture every time. A better one over time (TAA) can come later behind the same setting.

**41. References come from one graphics card, and others get more room.** Two cards draw the same triangles, but filter
textures at flat angles differently. Rejected: references for each card, which nobody could keep up.

**42. A screenshot is drawn for its own sake**, not copied from a window: any size, from any place, with the window hidden or
without one. An agent gets it as a picture in the answer, which it can look at, or as a file.

**43. The atmosphere is a part of the engine, not of a plugin** (the user, 23 December 2026). The user's earlier project has
one, their own code, with nothing of a game in its method (Hillaire 2020, light from tables). It is written again on NVRHI as
a component beside `Sky`. Settings that imitate one game's skies stay in that game's plugin. It gets a step of its own
because it changes the light of everything, and because global illumination (9) needs a sky that moves.

## Animation

How it works is in `ANIMATION.md`.

**44. Joints are not entities.** A crowd has thousands of them, and nearly always one only wants to see them. What is to
follow one says so with a `JointAttachment` and is an ordinary entity otherwise. Rejected: an entity for each joint, as glTF
has it, which would fill every scene file and every list with things nobody edits there.

**45. A clip has two forms.** It is edited as curves, one for each number, with keys and handles, because that is what the
Animation page shows and what an animator thinks in. It is played as plain values over time, because that is what is fast.
The file holds the curves. Rejected: playing the curves themselves (several times the work for each joint), and editing
quaternions, which no curve can show.

**46. Rotations in curves are counted from how the joint rests**, in degrees, in the order the engine uses everywhere. So 0
means "as it stands", and the three angles of most joints stay far from where such angles jump. `Turn` goes from key to key
the shortest way round, as glTF does, so an imported clip looks the same after it was made editable.

**47. What a character does is all in its Animator**: a list of motions and the name of the one that is playing. A script,
an agent and the inspector do the same thing, set `Playing`, and fading follows by itself. `Next` covers what follows by
itself. A graph of states with conditions was rejected at first and came later, as another way to fill the same component
(98).

**48. Vertices are moved once in a picture, by a compute shader**, and then drawn like any others by every pass: shadows,
depth, surfaces. Moving them in each vertex shader would do the same work up to a dozen times and need every shader twice.
The price is memory: 48 bytes for each vertex of each character that is seen.

**49. How characters stand is computed wherever it is asked**, by an `AnimationPlayer` of whoever asks, and stored nowhere.
The renderer, the editor and the game can then never disagree, a scene that is not played shows its characters in their
motion's first moment, and `Render.Screenshot` can look ahead. It is cheap enough:
4 microseconds for a character of 60 joints.

## The atmosphere

How it works is in `ATMOSPHERE.md`.

**50. An atmosphere is one component, and replaces a sun and a sky.** Everything in it depends on the same air and the same
clock, and two suns in a scene are a mistake nobody sees at once. Rejected: a sun, a moon, a sky and fog as components that
refer to each other, which would have to be set up in the right way, by a person as by an agent.

**51. A place is a latitude.** With the hour counted by the sun of the place, longitude and time zone change nothing one could
see, and are two more things to get wrong. The moon stands as it does for Greenwich at that hour, at most half a day's
way, not quite seven degrees, off.

**52. The eye's adaptation is part of the light**, not of the exposure, and can be turned off. The light of a moonlit night
and that of a day are 400,000 times apart. With one `Exposure` for both, one of them would be black or white; with
`AutoExposure` alone, a lamp at night would look as it does by day and the night itself like grey daylight. Rejected: real
units throughout, which is right for a camera and wrong for a game that is to be set up in a minute. `Adaptation` 0 is that.

**53. The colours of air and ozone are fitted to the whole spectrum** instead of taken for three wavelengths, as everybody
does. That was found because dusk came out violet, and it costs nothing: they are nine numbers.

**54. The sky is made anew whenever the sun has moved**, however little. Waiting until it has moved far enough to be seen
would save 0.13 ms and need a rule for what can be seen. The card's tables are small enough to do without it.

**55. Haze ends at mist.** The method adds up light that was scattered many times as if it came from all sides, which is wrong
in fog, where it sinks down from above: the horizon gets darker than the ground. `Distance` makes fog out of mist by
bringing it closer. Rejected for now: a component for fog in hollows and rooms. The brief does not ask for one.

## Plugins, as they were built

**56. A plugin links the part of the engine that has no state** (`engine_base`), and gets the rest as interfaces. The first plan
was headers only. The first plugin showed what that costs: it needs the engine's PNG and JPEG readers, its JSON and its
described types, all of which would have become virtual functions that only pass things on.

**57. Whether a module fits is decided by a checksum over the headers** a plugin may use, besides the compiler. A version number
is a promise that somebody has to keep by hand, and one that is broken shows as a crash somewhere else. The price: a plugin
has to be built again after every change to one of these headers.

**58. What fails in a plugin is not switched off after a number of times**, as was planned, but by what it is. A system stops at its
first mistake, for that game. A command or a file is asked for by somebody, who gets the message and may try again: three
damaged files are no reason to stop reading the good ones.

## 2D

**59. Full 2D games are a goal**, added to the brief by the user on 23 December 2026. The brief has Tetris as a proof and says no
more about it. It becomes step 4A (12).

2D is not a mode of the engine. A sprite is an entity with a `Transform` in the same space, drawn flat, so that everything there
is works for it too: scenes, prefabs, commands, scripts, particles, a 3D object among sprites and a sprite in a 3D scene. What is
new is a camera without perspective, an order for what is drawn that does not come from depth alone, and tools that work in a
plane.

- Physics in the plane (5) is Jolt's, with bodies that may neither leave the plane nor tilt out of it. Rejected: Box2D beside it,
  a second engine with a second set of components for the same things.
- Rejected: a scene of its own kind for 2D with places in pixels. Every component, tool and command would exist twice. A picture
  says how many of its pixels are a metre instead.

**62. How a picture is cut belongs to the picture**, to its import settings, not to a file of its own. A picture is cut in one way,
and whoever imports it once can use its frames everywhere. Rejected: an asset for each sheet, one more thing to make, name and
lose for every picture; and frames as assets of their own, thousands of ids for one map. The price: a frame is known by its
number, so putting a new one into the middle of a sheet moves the others. New ones go to the end.

**63. What covers what is one rule for everything flat** (`2D.md`): layer, then distance, then height where that is asked for, then
the outliner. Each step breaks the ties of the one before, so the order never depends on chance and does not flicker. The same
code sorts for the picture and for a click, and a test compares the two. Everything is drawn in one list from the back to
the front, whatever its texture, so many sheets need no more draw calls than one. The aim of 2 ms for 100,000 sprites is met
by the card (0.9 ms) and missed by the processor (5.5 ms), which does it on one thread. More threads come when the engine
gets them, at the latest with the finish (12).

**64. The history keeps the cells of a map that changed, not the map.** A component is otherwise kept as a whole, before and after.
For a map of a million tiles each touch of the brush would then cost megabytes and be slow. A stroke is one step.

**65. One set of components for physics in space and in the plane, and flat is a property of the scene** (`PhysicsRules.IsFlat`).
What a script or an agent has learned for one kind of game is right for the other. In a flat scene Z does not count for what
collides, so layers of pictures at different distances still meet. Rejected: `Collider2D` and `Body2D` beside the others, twice the
components, commands and pages of the inspector; a switch on each body, because a flat one and one in space have no sensible way
to touch.

**66. A figure that is steered is no body.** `Character` is moved by Jolt's `CharacterVirtual`, which looks for its way through
what is there, with a body inside of it so that others notice it. It walks before everything else moves and is put back onto its
ground afterwards, so it stands still on lifts in both directions. Rejected: a body that may not tilt and is pushed along. It
slides on slopes, sticks to walls and hops over seams, and every game would work against that with rules of its own. The price:
a figure is not thrown by what hits it, unless a script does that.

**67. The same game is the same to the last bit.** Jolt is built with its option for that, asks for nothing newer than SSE 4.2, and
runs on one thread; everything the engine does around it goes in the order of the scene, never in that of an address or a hash.
Tests, recorded input and later the network (11) can rely on it. It was compared between two runs on one machine; between
machines and compilers it is Jolt's promise and not tried here. More threads can come without losing it, because Jolt keeps its
order, but the code that listens to contacts would have to be ready for them.

**68. Solid tiles are put together, and what is solid of a tile belongs to the sheet.** Full squares beside each other become few
large boxes, all of one map one shape, made anew when a tile changes. That costs little for large maps and leaves no seams to
catch on. `SpriteSheet.TileShapes` says which frames have another outline, because a slope is one wherever it is placed.
Rejected: a body for each tile; shapes set for each cell of a map.

**69. What is solid is measured in one place** (`SolidShape`), for Jolt and for the lines that show it. Otherwise the picture and the
game would sooner or later disagree about scale, thickness or a tilted box, and nobody could see why a figure is stuck. For the
same reason the queries of the editor, when nothing is played, make the bodies from a copy of the scene and ask those, instead
of having rules of their own.

## The editor's window

**70. The window is Dear ImGui, drawn by a renderer of our own** (the user agreed on 23 December 2026). The brief names the library;
its Vulkan backend would be a second user of Vulkan beside NVRHI, against the rule that only two classes call it. Ours is 230
lines. The library makes the look of nothing: buttons, fields, menus and icons are drawn by `Widgets`, after the editor that the
user already had and liked.

**71. The interface knows neither window nor card.** It reads a mouse and keys that may be made up, and leaves a list of
triangles. So nearly all of it is tested by clicking, on machines without a card too, and nothing appears on anybody's screen.
`ItemBook` finds things by the name that is on them, through the hooks that the library has for its own test engine. Rejected:
that engine itself, whose licence asks larger companies for money.

**72. Only what works is shown.** There is no button for the Animation page, wireframe or a game in a window of its own until
there is something behind it. A button that does nothing teaches people not to trust the others.

**73. It draws when there may be something new**, not as often as the screen can (`WINDOW.md`). An editor stands open all day beside
other programs, on laptops too.

**74. Deleting means the Recycle Bin.** The history is for scenes; bringing back a deleted model of 200 MB is not its work. Where a
file cannot go there, it is not deleted at all. Moving and renaming are no steps of the history either, but nothing breaks by
them, because assets are known by their ids.

**75. While a game is played the pointer is held only if the game asks how far the mouse moves** (an action bound to `MouseX` or
`MouseY`). Such a game turns the view with it, and the pointer would run into the edge of the screen; all others need to see it. A
switch for it in the game itself can come with Lua (5).

**76. Without an option the program opens the window**, and there it answers other programs as well. `--mcp` and `--headless` go on
without one. `--hidden` is for tests.

## Modelling

**77. What is modelled lies in the scene, as a component** (`EditableMesh`), not in a file of its own. A wall that was just pulled
up belongs to the place where it stands; one that had to be named and saved first would not be built. Copying the entity copies
the wall, and undo needs no files. The price: a scene with much of it is large, and the same shape twice is in it twice. Rejected: an
asset for each shape. One can still be made of it later.

**78. The points are double, and closed bodies stay closed.** Shapes are cut out of each other hundreds of times, and a gap of one
millionth of a metre lets light through and makes the next cut fail. What the graphics card gets is float. Where a combination
cannot be worked out exactly, it is refused and nothing changes: a wrong mesh that looks right is worse.

**79. A large value is shared, not copied** (`Shared<T>`). The history, the copy of the scene that is played, the preview and the
renderer all hold the same mesh. Nobody can change it in place, so nobody has to ask whether it is still the same: the address
says so.

**80. A tool shows and does not touch the scene until it is accepted.** Then it runs the commands an agent would, as one step. So
half a shape is never saved, never in the history and never in a game that is played. Its own steps are undone with the same
Ctrl+Z, and everything goes in the order in which it was done: a cancelled shape comes back once whatever was done after it is
undone. Rejected: a separate undo for the tool, which would have two answers to the same keys.

**81. While a shape is made, its gizmo moves and turns at once,** whichever tool of the viewport is chosen. The keys that choose
between them, E and R, belong to CubeGrid there, as in Unreal.

## The start

**82. The splash screen needs no graphics card.** Starting the card is most of what there is to wait for, more than a second, so the
picture is put together by the processor, on a thread of its own, in a window that GLFW knows nothing of. It moves on while the
rest of the program is held up. It exists on Windows only; elsewhere the editor starts without one.

**83. How far the wireframe has grown is a share of the time, not of the work.** Loading says nothing while the card starts and
then goes in jumps. Each step has a share by what was measured, within a step the lines creep towards its end, and they never go
back. The steps and the counts below them are the real ones. Whoever has motion turned off in Windows sees it change only when
something has been done.

They grow as fast as the editor loads, with no time added so that somebody sees more of them. When all is ready the splash
screen stays for half a second, in which the last lines are drawn and the eye lights up, and then falls apart in small squares
from the right to the left, in another half (the user, 24 December 2026). The window behind it is there and working all that time.

It is seen once, when the program starts (the user, the same day). A project that is chosen in the projects menu is opened behind
the menu, which says how far that is; from the editor's own window it takes less time than a splash screen would.

**84. The projects menu is a window of its own until there is a project, and lies in front of the editor after that.** An empty
editor behind a question helps nobody. Both are the same code. Other programs can use the editor while the menu is open; when one
of them opens a project or begins a scene, the menu makes room.

**85. The program's pictures and starters are files beside it, in `Resources`,** not inside the program: a starter is copied into
the user's project as it is, and can be opened and changed like any other project. Without them the editor still starts, with plain
grounds in place of pictures.

**86. The logo and the artwork are the engine's own** (the user, 23 December 2026: they may be in the public repository). The licence
that is still open is about the code; `editor/Resources/README.md` says whose the pictures are.

## Shaders made of nodes

**87. A shader made of nodes is an asset of its own, and a material names it.** The material keeps what says how it is drawn
(`Mode`, `CutoutLevel`, `IsTwoSided`, `IsUnlit`) and where its texture lies; the nodes say the rest. Several materials can
share a shader, and the node Material Values gives it what each of them says. A material without one goes through the same
code as before. Rejected: the nodes inside of the `.material`, which would have to be compiled and changed for each copy of
it.

**88. The editor compiles with the DXC that builds the engine, as a library, with the same sources and options.** The brief
has HLSL compiled at build time; that stays so for all of the engine's own. What a user makes while the editor runs cannot
be, and a second compiler would sooner or later understand something else. The library is part of the package that was pinned
already, takes 22 MB beside the editor and is loaded when the first shader needs it. Rejected: starting `dxc.exe` for each
pass, which needs files written for it and its messages caught, and does the same; an interpreter of the nodes on the card,
slow in every picture of a game for the comfort of the editor.

**89. The result is kept in the project, in `.Shaders`, and a game takes only that.** So neither a game nor `runtime`
contains a compiler or a line of the editor. The file has a key made of the written HLSL and of the engine's shader files, so
after an update of the engine it is stale and is made anew. All shaders of a project are compiled, used or not: a game may
ask for any of them by its id.

**90. Numbers, colours and textures are no part of the code.** They are read from a buffer. A slider that compiled at each
movement could not be used, and materials that differ only in numbers share their pipelines. The price is a few reads for
each pixel.

**91. While something is wrong, the last shader that worked stays.** Nobody wants to see magenta between two wires. Magenta
comes when there never was one, and the page always says what is wrong and at which node. For that the writer notes for each
line whose it is.

**92. The nodes write into the structure that the engine's own shader fills** (`Surface.hlsli`), and everything after it,
light, shadows, haze, is one code for both. Material kinds of plugins fit in there as well (`PLUGIN.md`). It has what glTF's
materials have. The user's old editor had more in its Output (a second gloss, light through skin, rims) for one game's
materials; a general one can come when the renderer has them.

**93. One gesture is one step.** The page changes a copy of the nodes and then finds out what is different; the same commands
an agent uses do that to the asset, as a group. So the page has no way of its own to change anything, and a node that is
deleted with five wires comes back with one Ctrl+Z.

**94. The place below the viewport has pages**, all in one dock with one height. At first each had its own, half of the window for
the nodes and a third for the Content Browser; the user found that the viewport changed its size with every change of the page.
Panels that somebody has put elsewhere are left alone, because then they want to see both.

**95. The preview has a renderer of its own**, for the light of a sky is worked out once in each: with one for both, the
scene's and the preview's would be made anew in every picture. It loads only what the preview shows. It is lit by a room made
of numbers, so that no picture has to be shipped and the same material always looks the same there, whatever the scene is.

## The page Animation

**96. The Timeline works on a copy and sends whole curves.** While keys are dragged only its copy changes, and the character
beside it stands as the copy says. When the mouse is let go, the curves that became others are sent by one command,
`Animation.SetCurves`. The file is written once for each step, and an agent can do the same. Rejected: `SetKeys` and
`RemoveKeys` for each key, of which a box full of keys would need hundreds, and which cannot say that handles moved.

**97. The Timeline shows its own picture of the character**, not the one in the viewport. The scene stays as it is while a clip
is looked at, a character can be shown that stands in no scene, and a game can go on beside it.

**98. A character with a graph is still an Animator.** `Graph` names an asset, and with it `Motions`, `Playing` and
`FadeSeconds` do not count. So everything that asks an Animator how a character stands, the renderer, what hangs on joints,
the Timeline, asks as before, and one component more could not contradict the other. An Animator without a graph takes the
path it always took: one question is asked more, and nothing it does or costs is different. "New from this character" makes
a graph that does what the motions did, so nobody has to begin from nothing.

**99. A game speaks to a graph by its parameters only**: numbers, switches and triggers, kept with the Animator by name.
Whoever plays does not have to know which states there are, and the states can be changed without the game's code. A trigger
goes off by itself after one step, whether something waited for it or not. Remembering it until it is used, as Unity does,
leaves jumps behind that happen seconds later.

**100. Conditions are formulas of a small language of their own**, not Lua and not C++. A formula can be checked while it is
typed, with the place of a mistake; it has no state and always ends; and it is quick enough to be asked in each step of each
character. It is written as Lua writes it, so that nobody has to learn a second way when scripts come.

**101. A graph is flat**: all nodes, states and transitions lie in one list each, with Ids that are used once in the whole
graph, and each names what it belongs to. A command, a wire or a message names anything by one number, however deep it is.
Nested files would have needed paths for that.

**102. A state that is entered while it still fades out stands still in what fades.** Its clips can only be at one place, and
that belongs to the state as it is now. Playing it twice would need two of everything in it, for a fifth of a second that
nobody looks at closely. Nothing jumps, and that is what one sees.

**103. The Animation Graph and the State Machine share one open graph and one character.** Whoever looks at a state in one
sees its nodes in the other, both show the same moment, and a parameter that is tried out moves both. Two that can be set
apart would need two characters, and one would always wonder which of them is meant.

**104. What is tried out is no step of the history.** The values in the box Parameters belong to the character of the panels
alone, which stands in no scene; "Make This the Start Value" is the step. While a game is played the panels show the
character of the game, a value there goes to the game, and the graph cannot be edited, as nothing can then.

**105. Priorities are asked from the lowest number up**, as Unreal does and as lists are read: 0 comes before 1. Of the same
number the state's own transitions come before those from any state.

**106. States are made and joined by the mouse alone.** An arrow comes out of a state's edge, its middle moves it. Let go in the
open it makes the state it leads to, both in one step, for that is what one wanted. The head of an arrow can be led elsewhere,
and Entry's arrow says where the machine begins, so that no setting has to be looked for.

**107. A clip that is let go on a state is what the state plays**, if there is one clip in it or none. Where a graph has been
built inside, a clip would destroy something nobody sees from there: then it becomes a state of its own beside it. The
outline under the pointer says which of the two it will be.

**108. A node that leads nowhere is no mistake.** It has no effect, and the panels do not count it among what does not work: it
is how somebody puts a thing aside while they try another.

**109. The canvas is one for all**: `Canvas` for what lies on paper, `NodeCanvas` for nodes with sockets and wires. The Shader
Editor and both panels stand on them, so picking, dragging, copying and the keys are the same everywhere. A panel says what
lies there and what becomes of it. Rejected: a library for node editors, which would have been one more to keep, and whose
looks and keys are its own.

**110. The panel that was seen last is in front again** when its page comes back. The three of the page Animation lie in one
place, and Dear ImGui by itself would show the first of them each time.

**111. There are no nodes for layers and for clips that are added on top.** The brief asks for neither. They need a mask of
joints and clips that are kept as differences, which is a step of its own (`ANIMATION.md`, "Limits").

## Sound

**112. The mixer is our own; miniaudio reads files and opens the device.** The brief names miniaudio, and it can also mix and
place sounds. But its engine runs by the device's clock and tells nothing about what it does. Here a game has to sound the
same twice, an agent has to know what a scene sounds like without a device, and tests look at every sample. That needs a
mixer that is moved on by the steps of the game. It is 600 lines, with resampling and a limiter. Rejected: miniaudio's engine
with a device that is only pretended, whose timing is its own; its node graph moved on by hand, which keeps most of the code
that was to be saved and would still need the levels, the choice among too many and fades that do not click.

**113. What a game knows about its sounds comes from its steps, never from the speakers.** `IsPlaying` turns false in the
same step whether somebody listens or not. The price: when a computer is too slow for the game's steps, what is heard and
what the game says drift apart until the sound is over. A game whose rules depended on the sound card could not be tested or
played back.

**114. Without a window that is seen, the editor is silent**, and `--sound` is how one asks for sound in words. The editor is
started by agents and tests all day, at a computer where somebody works. `ENGINE_NO_SOUND`, which the tests set, stands above
that and is handed on to every program they start. Not a preference: it would be one for all editors of a user, and the one
with the window and the one of an agent want different things.

**115. What may be heard at once is limited by importance, then by loudness**, and what is left out goes on unheard.
Rejected: ending the oldest, as many engines do; a loop that was ended because of a few shots would never come back.

**116. A sound file has no volume of its own.** A source has one, and so has a group. A third place would only be one more to
look for why something is soft. `Asset.Read` says how loud a file is.

**117. A scene that is seen flat is heard flat**, also without `PhysicsRules`: a flat scene's camera stands 10 m before it,
and with that counted as distance everything in it would be soft for no reason that can be seen.

**118. Volume and place are the source's, not the file's or a shared "attenuation" asset's.** Unreal has assets for that.
They pay off with hundreds of sounds, and prefabs will do the same here (5) without one more kind of thing to know.

**119. A sound is not told to the history.** Listening in the editor changes nothing in the project, and a group's volume in
a running game is gone with the game, like everything in it.

## Colliders from meshes, and joints

**120. A collider takes the meshes of its entity and of all below it**, not only its own. A model placed from a file is an entity
with its parts below it, and one collider on top has to make all of it solid. What below it has a collider or a body of its own is
left out, so a part that shall be a simple box, or move by itself, gets that and nothing is there twice. One mesh can be named
instead. Rejected: a list of meshes, which would have to be kept in step with the model by hand.

**121. Hulls and triangles are kept beside the assets, by all that they were made from.** They are made from the mesh without the
place, turn and even size of its entity; those come on top. So equal crates share one, and starting a game again costs nothing.
Uneven sizes of triangles are worked in, because which edges stick out depends on them. The key has the version of the asset and
the identity of a modelled mesh, which is never changed but replaced (79), so nothing has to be told that a mesh has changed.
Rejected: a file beside the import cache. Reading 100,000 triangles back would save about as much as it costs to look after it;
`PHYSICS.md` has the times.

**122. Triangles do not fall, and nothing pretends they do.** Jolt can only hold triangles still or move them along a way. The body
is refused with a message that says what is right, in the log when a game is played and from `Collider.Fit` before. Rejected:
silently taking the hull instead. A table that stands on an invisible block looks like a bug of the engine.

**123. A joint is a component on the entity whose body it holds, and an entity has one.** The tree gives what is held twice a place
for the second one, and it can sit exactly where it holds. Rejected: joints as entities that name two bodies. Every door would
need a third entity, and deleting the door would leave it behind.

**124. What stands is 0.** Limits, motors and lengths count from how the two stand when the game begins. The scene shows a door closed
and a bridge flat, so that is what whoever builds it means. Making a body anew in the middle of a game, when its mass or its shape
changes, keeps the old 0.

**125. What a joint has gone, holds and whether it is broken are fields of the component** that are not saved, like `Body.IsAsleep`.
Systems, plugins, the inspector, `Entity.Read` and later Lua read them without a word of their own. Only the moment of a break is
asked for like a touch (`PhysicsView::Breaks`), because a field cannot say when.

**126. A motor with a target is a motor with a speed that slows down on its way**, not Jolt's spring to a place. A spring needs a
stiffness that fits the weight, and lifts nothing exactly to where it shall be. `Strength` is then one number with one meaning:
what the motor can do at most.

**127. What joints hold together gets more rounds of the solver** (24 and 12 instead of 10 and 2). With the usual ones a door sprang
back from its limit. A chain of thirty links with a swinging weight fifty times as heavy as a link became 4.2 m longer than its 9 m;
with 24 and 6 rounds it was 1.7 m, with 24 and 12, like with 40 and 12, 0.8 m. 24 and 12 took 0.2 ms a step for a hundred links, 24
and 6 0.14, 10 and 2 0.08. The order in which the joints are gone through made no difference. Rejected: steps half as long, which hold a
heavy weight best (0.35 m), but would work out everything in the scene twice because of one chain. Whoever needs it exact puts a rope
beside the chain. Only bodies that hang together by joints take the rounds; a scene without joints runs as before.

**128. Fields say what they go with** (`FieldOptions::GoesWith`): the radius with a ball, the limits of a joint with `HasLimits`. One
place in the description serves Details, which leaves out what does not count, and the schema that an agent reads. The values stay
where they are, so going back to another shape finds them again. Rejected: a component for each kind of collider and joint. Changing
one into another would be a removal and an addition, and lose the rest.

**129. What hangs together by joints wakes together.** Jolt wakes only whom a joint holds directly, so waking went up a chain by one
link in each step, and a joint between two that still sleep holds nothing meanwhile: all below fell a little, and a chain that was
pushed while it slept tore open by a tenth of its length. Each step now looks at the joints once and wakes the whole group of whatever
is awake. Rejected: never letting them sleep, which would make every door in a level cost something for ever.

**130. What several joints hold has a least resistance to being turned**: that of a fifth of its mass, as far from its middle as it is
held. A chain of balls 10 cm wide, held 15 cm from their middles and let go from level, tore for good: 30 links of 8.7 m were 183 m
long after ten seconds, with 60 and 30 rounds a hundred still tore. Every correction only spun the balls. With a tenth a hundred links
still tore, from 0.15 on none did, also not 200 links, 50 kg at the end, or balls 2 cm wide. A rod held at its ends has a third, a ball
held at its surface two fifths, so what is built the usual way stays as it is. Jolt's ragdolls do something like it. Rejected: for all
that a joint holds, because a pendulum has only one and has to swing right; and refusing such joints, because they are easily made.

## Scripts

**131. A script is a file that returns a table, and an entity can have several.** The table is what all entities with the script share,
`self` is what one of them remembers. That is what Lua's own books teach and what a reader of Godot's or Unreal's scripts expects,
without a word of the engine's own. Several, because "can be damaged" and "opens like a door" are two things that a barrel and a gate
want in different mixtures; with one script each, a third would have to be written for every mixture. They run in the order of the
list. Rejected: functions with fixed names at the top of a file, as if there were one entity only: two things with the same script
would share what they remember, the first mistake everybody makes.

**132. sol2 reads what a script wants to be given, and nothing else.** The brief names it, so it is there. Everything else is bound by a
small binder of our own (`ScriptBind.h`) on Lua's own interface. What a function takes is read off its C++ type, and the same line
gives the reference, the text editors' hints, the check of each argument and a message that names the function and the argument.
With sol2 all of that would have to be said a second time beside each binding, and its messages would not name what was wrong. It also
keeps the time to compile small: sol2 is in one file. Rejected: leaving it out, as the brief decides; and using it everywhere.

**133. Components are bound once for all, by their description.** `entity.Body` is a way to the thing: the entity, the component's type and
the steps to a field. Every use goes there anew. So a component that a plugin brings while the program runs is there without a line
of code, a script can never hold on to memory that has gone, and changing a field is checked as in Details. It costs a search by name
for each access, which the measurements in `LUA.md` contain. Rejected: generated bindings, faster, but blind for plugins; copies,
with which `entity.Body.Mass = 5` would do nothing, silently.

**134. Vectors, colours and rotations are values that never change.** `transform.Position.y = 3` would change a copy in most engines, a
well-known trap. Here it is an error that says how it is done. Angles are in degrees everywhere, as in Details; no quaternion's
numbers are to be seen.

**135. `FixedUpdate` and `Update` are both called once in each step**, one before things are moved, one after (the table in `LUA.md`). If
`Update` ran with the pictures, a game that adds up time in it would depend on the screen, and no test could play it twice. What is
drawn between two steps is the renderer's matter. Rejected: only one of them, because steering and following belong to different
sides of the physics, and everybody knows these names.

**136. What is written into a scene is only what differs from the script.** Whoever changes the start value of `Speed` in the script means
everybody who did not say otherwise. Values are kept by name and with their id if they are entities or assets, so moving a file
breaks nothing. What a script does not know any more is left in the file, told, and taken out by the next change.

**137. Names that do not exist are errors, not `nil`.** Lua's usual way finds a misspelt name three lines later as "attempt to compare nil
with number". Globals cannot be made by accident either. `self`, `Shared` and a script's own tables stay as free as Lua has them.

**138. A script's mistake stops this script on this entity**, not the script everywhere and not the game. What a game does without one
coin can still be looked at. The same mistake of a thousand is told once with a count. A stopped script goes on after any file was
changed, because the mistake shows in one file and lies in another often enough. What cannot begin again, a function that waited or a
file that cannot be read, stays in the list of problems until its own file changes: a list that forgets is worse than none.

**139. Lua gets nothing from the machine.** The seed of its hashes, the order in which it visits tables, random numbers and new ids all
come from the seed of the game, and its memory from a place of its own, so that no address shows in an order. No clock, no date, no
files, no programs, no native modules, no compiled chunks, whose loader trusts them blindly. So scripts from others can be tried.
Lua ends the program when something fails outside of a protected call. So whatever the engine reads of a script's own tables, whose
metatables may answer with a mistake or without an end, runs inside of one, and what it puts into Lua between calls may use 64 MB that
scripts cannot. `__gc` is refused: Lua runs it with the counter switched off. Should one place have been overlooked, Lua's last call
before the end throws, all scripts are stopped, and the program goes on.

**140. Changed files are found by looking**, a few in each turn of the editor's loop, and count only once they are a tenth of a second old,
because text editors write a file in several goes. Rejected: the system's notices. They differ on every platform, come twice or not at
all on network drives, and for some hundred scripts looking costs a few microseconds.

**141. There is no text editor in the window.** Everybody who writes has one, with their keys. The engine writes what it needs to complete
and explain names, made from the bindings like the reference, and opens files at the line of a mistake.

**142. Another scene begins with nothing but what is in `Shared`.** Rejected: entities that survive a change of scene. They leave the scene
that is saved and appear twice when it is begun again, as everybody finds out who uses them elsewhere.

**143. The feature test project is played, and the calls are counted.** Each binding counts how often it was called; the test plays the
project and names every function whose count has not gone up, every callback that never came, and every component in none of its
scenes. Searching the scripts' texts for names would be content with a function that is never reached.

**144. What a plugin has for scripts takes one table with names and gives back one**, both described structs like the arguments of
commands. Checks, messages, `Script.Api` and the text editors' hints follow from that, and Lua itself is not in what plugins see, so
another version of it breaks none of them. `Plugins["example.wind"]` and not a name of its own, because ids have points and dashes
and two plugins must not collide. Rejected: handing out Lua's state. One wrong place on its stack would take the editor along.

**145. Steps are the limit, and the clock is a second one far behind it.** Steps are the same on every computer, so the same script is
stopped at the same place. But Lua counts only what it runs itself: `table.move` over a million million places, or a pattern that
tries everything, is one step to it, and each coroutine has a count of its own. `LuaSetup.h`, which Lua's own files include, makes
those count as well without a change in them. What the engine does for a script is counted roughly, so ten seconds of real time are
the last resort. Rejected: the time alone, with which a game would stop on a slow computer and not on a fast one; scripts in a
thread of their own that is ended from outside, which leaves everything it held as it was.

**146. The handle of an entity has 64 bits**, half for the slot and half for how often that was used. With 32 bits it was used up after
4095 times: a game that makes one bullet in each step, and a script that remembered its first target, would have found another
thing under the same handle after a minute. It costs four bytes wherever one is kept.

**147. The program waits for the screen before it asks for the mouse**, and lets as few pictures as possible lie ready (`ScreenPace`).
The user found flying slow. A picture takes 4 ms, so that was not it, but in a hidden window each was seen five pictures late.
Rejected: pictures without waiting for the screen (`MAILBOX`), which keeps the card busy with pictures nobody sees; two pictures in
the swapchain in place of three, which drivers do not promise and which halves the pictures of a scene that takes a little too long.

## Prefabs

**148. What is different about a copy is found by comparing, not by keeping a list of what somebody changed.** The entities
of a copy are ordinary ones, and only its root says of what it is a copy. So every tool, every plugin and every command that
changes an entity works on copies without knowing of them, and no list can be out of step with what is there. The price: a
value that somebody sets to just what the prefab says is not the copy's own, and changes with the prefab later. Only what was
different and is not now, because the prefab has changed, has to be remembered, or undoing that change would not bring it
back. Rejected: marks on each field that was touched, which every way of changing something would have to set.

**149. An entity of a copy has an id that follows from two others**: that in the prefab and that of the copy, joined by
exclusive or. It is the same on every computer without being in a file, so two people who add things to a prefab and a scene
do not clash, and references hold when the prefab changes. Exclusive or and not a hash, because it can be turned round and
does not care about order: what a prefab makes of a copy inside of it is what the scene would make of it alone. So entities
keep their ids when a prefab is made of them, when things are added to one, and when a copy is unpacked. `key` in the file is
for the few cases where the root got another id than the copy was made with.

**150. A scene has of a copy only the root and what is different.** Rejected: writing out all its entities as well, so that a
scene can be read without its prefabs. Then each change of a prefab changes every scene in version control, and the two can
contradict each other.

**151. What has no place is kept, not dropped.** Somebody forgets to share a prefab, or deletes a part and undoes it: neither
may cost what was made in ten scenes. So changes to what is not there are kept, told when the scene is opened, and saved
again; and what lay below a part that is gone lies below the root until the part is back. That is also why undoing a change
of a prefab brings back every copy as it was.

**152. A scene is made anew from its prefabs when it is opened and whenever one of them changes, and that is no step of the
history.** What a prefab does to its copies belongs to the prefab's file, as the shape of a mesh belongs to its own. The
scene is not modified by it. A step that lies further back takes back only the values it changed itself, not the whole
component as it was then, or undoing it would make copies different in what their prefab has changed since.

**153. Parts of a copy cannot be moved in the tree, but they can be deleted.** A part without its place would need the place
saved for it, and nobody could say where it belongs once the prefab moves its parent. Other engines came to the same.

**154. `Prefab.Apply` writes into the outermost prefab**, the one that was placed. What lies in a prefab inside of that one
is then different there and nowhere else. It is the one of all possible files of which the user can see what will change with
it. For the others there is opening them.

**155. A prefab is opened as a scene is.** The same commands, panels and history, and one rule more: there is one entity at
the top. Rejected: a mode of its own beside the scene, with a second history and a second selection that every command would
have to ask for.

**156. In a game nothing follows its prefab.** What `World.Spawn` makes are ordinary entities from the first moment, and a
scene that is played forgets its links. A game that runs is not changed by editing, except for scripts (140), whose whole
purpose that is.

**157. Plugins bring prefabs as assets, through the provider they have already.** A level in another program's format is then
a prefab like any other: what is changed on it is saved with the scene as with every copy, and nothing had to be added for it
but one header. The plugin gives the entities as they would stand in a file, because it knows the engine's components only by
name and version. Rejected: an interface that builds entities one by one, a second way of saying the same.

**158. Elements of a list are told apart by a key where the component says which field that is** (`KeyedBy`): scripts by their
script, their values and an Animator's parameters by name. Without that a lamp whose copy says another word would keep the whole
list of scripts for its own, and a script added to the prefab would never reach it. Lists of anything else are still compared by
place, or as one value when they are not of the same length: nobody can say which of five points is the new one. A key that is
there twice, or an order that is another one, also makes the whole list one value.

**159. What a Look At aims at is a place in the world, and it turns the pose that comes into it.** A game knows where things
are in the world, so a script hands over a `WorldPosition` and nothing has to be converted, also while the character walks
or rides on something. The turned pose is then mixed like any other, so that a state with a Look At fades in without a
jump. Rejected: turning the joint once at the end with all weights added up, which is wrong as soon as two states look at
different places; and a target seen from the character, which every script would have to work out. Characters without the
node are mixed as before, at the same cost.

**160. An emitter is a list of modules that one shader reads, not a shader of its own.** Niagara compiles one for each emitter,
which allows modules of the user's own and is faster for each particle. It also needs a compiler wherever effects are made, and
a wait after each change. Here an effect changes while a value is dragged, exported games need no more shaders, and 100,000
particles stay far below the 2 ms that were allowed (12). Modules of the user's own can still come later, as nodes.

**161. The game has a clock and no particles.** What the card moves cannot decide anything in a game without being read back,
which would be late and would differ from card to card. So a game is the same with and without a picture, a test without a card
can play it, and nothing is moved that nobody sees. The price: no script can ask where a particle is.

**162. Everything about a particle follows from its number, the seed and the time**, in steps of 1/60 s. That is how the same seed
gives the same picture, whatever the pace of the pictures, and how a screenshot, a preview and a viewport that is opened later
show the same fire. Rejected: a random state that goes on from picture to picture, and steps as long as a picture took. What
depends on where the camera or the source was cannot be made up later, and `PARTICLES.md` names it.

**163. The processor knows which slots are alive, so there are no draws whose number the card decides.** Particles lie in a ring by
their number, and the oldest one that can live follows from the longest life. Some slots in the ring are dead already and are
drawn as nothing. That costs little and saves counting, compacting and reading back.

**164. An effect is made on a page of its own, VFX.** At first it was in Details, because it is a list of modules with values and
not a net of nodes. The user wanted a workspace beside the others: an effect of three emitters is a list of forty rows, and
one looks at the picture, the time and the values together. Details says what an effect is made of and leads there, so there
is one place in which it is changed.

**165. A Two Bone IK is told its first joint only.** The user's list names a start bone and no others. The other two follow from the
skeleton: the limb goes on with the joint that has the longest chain below it, at the same length with the farther one. Taking the first
joint below would find twist joints. The node's side says what was found, and a joint with no two below it is told in the log.

**166. The target, its rotation and the pole of a Two Bone IK are in the world**, as the target of a Look At is: a script hands over what
it has, the `WorldPosition` and `WorldRotation` of something. Rejected: places in the model, which every script would have to work out.

**167. The weights of a Two Bone IK say how far its end goes, not how much each joint turns.** At half the Position Weight the foot is
halfway to the target, on a straight line. Mixing the turns of the joints would take it round a curve. The bones never change their
length: a target that is too far away stretches the limb out towards it.

**168. A rotation in a graph is called Quat, and is shown as degrees.** The user calls it that, and it stands beside Vec3. Nobody types x, y,
z and w, so the editor shows three angles, and the commands take either. Scripts give it a `Rotation`, the type that they have already.

**169. The project's settings have a window over the panels, not a panel.** The user chose one window for all of them. They are opened now and
then, and a panel would take room from the scene all the time. What is changed there is a step of the history like any other, and is
written with Ctrl+S or by the window's own button.

**170. A key that is pressed for a Vector points where it most likely belongs**: W, A, S, D, the arrows and the gamepad's cross where they
lie, others up, left, down and right in turn. Four presses make a walk. The row says which way it is, and changes it.

**171. An action or a layer with another name takes along what the project says about it, but not scripts and scenes.** Layers that
ignore it are changed with it. Scripts have the name as a text that may be put together, and scenes that are closed would be changed
unseen. The window says so for layers.

**172. The script editor is chosen in Project Settings, and stays the user's own.** The user wants all settings in one place. It is still
kept in `Editor.json` and not with the project, because others who work on it have other programs. The page says so.

## The interface inside a game

**173. What is seen on the screen is made of ordinary entities**: a `Screen`, `Box`es below it, and on them a `Picture`, a `Label`,
a `Button` or a `Stack`. So undo, prefabs, scripts, commands, the Details and plugins work on an interface without knowing of it,
a health bar is one more thing in the scene that can be placed twenty times, and nothing has to be connected to anything. Rejected:
a file format of its own with an editor of its own, as others have it: then each of those would be written a second time.

**174. A box says what it holds on to, not where it is.** Its `Anchor` is one of sixteen places at or along the box around it, and
from there its position is counted. So it is right on every screen without a rule for each. Others have two points from 0 to 1 for
that, which can say more than anybody needs and which nobody reads without a picture. The sixteen are the ones that those programs
offer as buttons.

**175. A `Screen` is as large as its author says, and always fits as a whole.** All sizes in it are in its own units; on a wider
or higher screen there is more room at the sides, and never less. Text is laid out in those units too, so a line breaks at the
same word on every screen. Rejected: a slider between "by width" and "by height", which is set once by trial and never understood.

**176. One function says where everything lies** (`LayOut`), and what draws, what is asked where the mouse is, the editor's
paper and the commands all use it. It keeps nothing, so none of them can be out of step with the scene.

**177. Text is drawn as exactly as the screen can show it.** Each letter is worked out from its outline at the very size in which it
is seen, and kept for as long as it is used. Rejected: one picture with the distance to the outline for all sizes, which is less
work and rounds off corners; small text is what an interface consists of. The reader for TrueType files is our own: the one that
lies ready (`stb_truetype`) says of itself that a damaged file can crash it, and a font is something people download. Outlines in the
PostScript form (most `.otf`) are refused with a sentence that says what to do.

**178. The colours of an interface are mixed as the screen has them, after everything else.** So half of white over black is the
grey that drawing programs show, and neither exposure nor glow changes a menu. It is not smoothed again either: its edges are
soft by themselves.

**179. Who clicks a button does not shoot.** What the mouse does on a button, or on a box that says so (`BlocksPointer`), does not
reach the game's actions. That is decided when it happens, with the picture the player saw, and told to scripts in the next step.
A `Screen` that `IsMenu` keeps the mouse and the keys that choose for itself while it is shown. All other keys go through, or
nobody could close it with Esc.

**180. There is one chosen button, whoever chose it.** The mouse chooses by being over it, the arrows, the D-pad and the stick by
going to the next one in that direction, which is found by where the buttons lie. Nobody has to join them by hand, and a game
that was made with a mouse can be played with a gamepad.

**181. The editor's paper shows what the engine draws**, not something like it, and what is done on it are the same commands that
agents have. The Interface page takes from Figma what everybody's hands know (frames on endless paper, tools on letters, handles,
lines where things are in line, `Shift` and `Alt` while dragging) and nothing of its files or code.

**182. The Interface is a page of its own** beside General, the Shader Editor and Animation, not a mode of the viewport. What is
seen on the screen has no place in the world, so a viewport that shows both shows each of them badly. All Screens of a scene lie
side by side on one paper, because a menu is judged beside what it covers. Behind each of them one can have what the
game's camera sees: whether a text can be read depends on that. The viewport itself shows the interface only while a game is played.

**183. Where a Screen lies on the paper is not stored** (no longer so: 190). They stand in the order of the Outliner, a row at a time. To lay them out
by hand would need a place that means nothing in the game, in every scene file.

**184. What is drawn belongs to what it is drawn on, and holds on to the edges it is near.** Both can be seen at once and changed
with one more click. Whoever draws a health bar at the lower left has one that stays there on every display, without having heard of
anchors. A change of the anchor leaves a thing where it is, since that is mostly what is meant; `Shift` puts it there.

**185. What covers the whole Screen does not catch what is dropped or drawn**, unless one has gone into it: a dark veil behind a menu
would otherwise swallow all that is moved over it. In a row or a column things only change their places while they are dragged,
and what comes from outside goes between two of them near their edges and into one in its middle.

**186. Each emitter is a card beside the others, not a node and not a section of a long list.** They do not depend on each other,
so there is nothing to join with wires. Side by side one compares them and drags a module from one to the next. The order of the
cards is the order in which they are drawn.

**187. What is clicked is shown on the page VFX, but what plays no effect leaves it alone.** Whoever clicks a lamp to see it beside the
fire wants to go on with the fire. The pin is for those who place one effect while they change another.

**188. Whoever gives something in a row a length wants that length.** A Box that takes what is left of a row (`Grow`) shows a size
that is not its `Size`. When somebody pulls it or types a number, that is written and `Grow` is switched off, but only for the
direction that changed: the other one stays as it was.

**189. What was a Screen is a Canvas** (the user, 25 December 2026). A component can say what it was called before
(`FormerName`): scenes, prefabs, their copies and scripts that have the old name go on working, and are saved with the new one. That
is not an `Upgrade`, because it is found before anybody knows which component it is.

**190. A Canvas keeps its place on the paper, in the scene** (the user, 25 December 2026). Whoever lays menus out side by side wants to
find them there tomorrow, and so does whoever else works on that scene. The game does not read it. Those that nobody placed, as in
older scenes, stand in a row beside the others, and all of them get their places in the step in which one of them is moved: otherwise
the rest would move up.

**191. A folder is an entity with a colour, and nothing more.** Canvases that belong together are its children, so the outliner, undo,
prefabs and commands know it already. A group that holds nothing but Canvases counts as one, because that is how they were kept
together until now. In the game a folder has no effect: a Canvas in it is as large as the picture and is shown when it says so.

**192. The interface has an outliner of its own, and the other one leaves it out** (the user, 25 December 2026). The world and what lies on
the screen are worked on at different times. What a search or an agent selects is shown in whichever of the two it belongs to. The
Outliner says at its end how many Canvases there are, so nobody looks for them in vain.

**193. Fill, stroke and effects are the fields of `Picture` and `Label`, not lists of their own.** Figma has lists of fills and effects; a
game draws hundreds of Boxes in one call, and each kind once is enough for nearly all of them. The Details add and remove them as if
they were things, because that is how one thinks of them, and makes the `Picture` that they need.

**194. The bar of tools floats over the paper instead of being a header.** It is near the hand, leaves the width to the paper, and takes
its form from FigCraft, which the user showed as an example. That program was studied by running it without a window and by its
pictures; none of its code is in here.

**195. The design of what lies on the screen is in Details, and the page has no side of its own** (the user, 25 December 2026). Both
showed the same values in two ways, next to each other. The one that is made for designing took the place of the rows, the paper got
the room, and only what the design does not have is still listed below it. Searching shows all values as rows, because then somebody
knows a name, perhaps from a script. When a number is finished the keys go back to the page, as if the fields were still on it.

**196. An empty page is ready to be worked on** (the user, 26 December 2026). Nobody has to press a button first to be allowed to
begin: the Interface page is empty paper with a menu under the right mouse button, and the Shader Editor shows the nodes of any
material that is clicked. A material whose nodes nobody has touched has none in its file: they are made from its values each time
it is looked at, and only the first change writes them, in the step of that change. So looking at a material never changes it.

**197. A Canvas says itself where its buttons lead** (`Canvas::Links`: what is clicked, what opens, and whether in its place or on
top). The arrows on the paper are those links and nothing beside them, so games, agents and copies have what is seen there. A link
names the button instead of the button naming the Canvas, because arrows are looked for from Canvas to Canvas, and an arrow is
drawn before anybody knows what is clicked for it. `Esc` closes only what a link has opened and what is a menu; whatever else is
the script's.

**198. What a Canvas is for is asked, how it behaves follows** (the user, 26 December 2026). *Shown at the beginning*, *a menu*
and *layer* had to be right together, and what they mean one only knows afterwards. The menu *Used For* sets all three; whoever
wants to do so by hand says *Custom*. It is a command that sets them, not the game that guesses them while it runs, so what is in
the scene is what happens. One thing the game does by itself: a **Pause Menu** opens with `Esc` or the gamepad's menu button and
the game stands still behind it, because every game would otherwise need the same script for it.

**199. While a game is paused its own time stands still**, instead of being told that no time passes: physics, characters,
particles, timers, the systems of plugins and all scripts wait, except for the scripts on the menu that is shown. So a game that
was paused is the same afterwards, to the last bit, as one that was not. Sounds that are heard already play on, music above all.

**200. The moon's shadow and its place are two values.** The brief wants a moon with its phase, and in the sky the two are one: a
full moon is opposite the sun. Whoever makes a night for a game wants the full moon where it looks good (the user, 26 December
2026). So `MoonPhase` is how much of it is lit and `MoonBehind` how far behind the sun it goes; *Follow the Date* sets both, as
before.

**201. The simple lighting shows other rows, not other values.** *Simple* has what one turns for the look of a scene, each row the
same field as in *Advanced*. Which of the two is open belongs to the user, not to the scene.

**202. The sun is taken hold of at its icon, and the icon is not the sun** (the user, 26 December 2026). It stands somewhere in
the scene, wherever it is handy, and moving it does nothing to the light. Turning it turns the sun: up and down is the time of
day, round is the north. Scaling it makes the sun in the sky larger, and the icon stays as it is. No value was added for that: the
entity's own place is where the icon stands.

**203. What moves in the window moves only while somebody looks.** The brightness that goes round the outline of what is selected
would keep a computer busy that is doing nothing else. So it is drawn thirty times a second at most, and not at all while the
window is in the background or covered.

**204. Animations are open for changes, and a lock closes them** (the user, 26 December 2026). Nobody has to ask first to be allowed
to begin. A model's file still never changes: with the first change its clip becomes a file of its own, in the step of that
change, as the nodes of a material do. Changes are written at once and can be undone (34), so a clip needs no button to save it.

**205. The menu of the graph editor has Blender's entries, and none of its code** (the user, 26 December 2026). Who animates knows
the names, their order and their keys by heart. Blender is under the GPL, and a copied line of it would put the engine and every
game made with it under the same licence. So only what its menus say was taken; the easing follows from the formulas everybody
uses, and what the entries do was written here. A way to the next key that is eased is worked out when a clip is baked, so games
know nothing of it.

**206. A dragged key stops at other keys before it stops at whole frames.** Clips from files have their keys between two frames,
and there one wants to be exactly over them. A line from the one to the other says at which it stopped. On its own curve a key
never stops at another one: that one would be lost under it.

**207. Every page begins empty and ready, also those that are still to come** (the user, 26 December 2026, after 196: "From now
on any future workspace we add will follow that rule"). A page never makes anybody press a button first. What it works on is
there from the start without a file: a graph with its Output, a state machine with Entry and Any state, a clip without keys, an
effect without emitters. The first thing that is done to it makes the file, in the same step of the history, and gives it to the
character or the source that is selected and has none, or only names what is gone; so does the first thing after that step was
undone. What cannot be done, because a game is played or something that it names is missing, leaves no file behind. Looking at a
page, and moving what lies there by itself, makes nothing. A character that has something is shown with it, never with an empty
page, and one that has nothing never with what was made for another: its keys would go into that. A source that plays an effect
is shown with it as well. A note in place of the page may only say what the page cannot make: that no character is selected, or
why a file cannot be read. An empty graph is no mistake either, so nothing warns of it. `TestBlankPages.cpp` has a test for each
page.

**208. The small picture of what a camera sees begins in 16:9 and can be pulled to any shape** (the user, 26 December 2026, who
chose this size and shape from a picture: 28 % of the viewport's width, but not more than 40 % of its height). It had the shape
of the viewport, which is long and low above an open page and says nothing about the screen of a player. A camera has no shape
of its own: it says how much is seen from top to bottom, and the screen on which the game is played says how wide that is. So
the small picture is where one tries that out, for a phone as well, and the lines of all cameras in the scene have that shape,
also while the picture is switched off. It changes neither the camera nor the game, and is kept with what the user set for
themself.

**209. What hangs on a joint can name the Animator, and leave out the rotation** (the user, 26 December 2026). `Target` is an entity
and not a path or a name, so it is still right when something is renamed, and copies and prefabs take it along. Left out it means the
nearest Animator above, as before, so no scene changes. With `SkipRotation` the scale is not the joint's either: what does not turn
with a joint would be stretched askew by it. Its rotation stays the one of its Transform below its parent. Rejected: holding it as it
stands in the world, which would need a rotation of its own beside the Transform. That two lead each other in a circle is looked up
each time and not refused when it is set, because a change of parents can close a circle too. A field for an entity can say which
component it needs (`FieldOptions::Having`): Details then offers only those, and the schema that an agent reads says it.
