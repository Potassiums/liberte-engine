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

**11. Plugins are native modules in two parts, behind a header-only interface**, declared by a manifest, loaded per project.
The design, with what was rejected, is `PLUGIN.md`. The brief has no plugin section; these follow from its rules:

- one registration of a component drives serialization, inspector, Lua and automation, for plugins as for the engine;
- a command is registered once and gets menu entry, automation method and undo together, so there is no private path;
- an exported game takes the runtime part only;
- data of a plugin that is missing is kept and written back unchanged, never dropped.

The interface is made with milestone 4, when there is an editor to plug into; the component registry of milestone 1 and
the command layer are built so that it fits (string ids with an owner, registration that can be taken back).

## Section 10: features without a milestone

**12. Where they come, and what finished means.** For each also: components registered, saved, in the inspector, in Lua and
automation, in the feature test project, exported.

| When | Feature | Finished when |
|---|---|---|
| **3A**, right after the renderer | Skeletal animation | A skinned glTF character plays, loops, cross-fades and blends clips by a parameter; events fire at their time; clips are assets with keys that can be edited (the Animation page needs that); a hundred characters of 60 joints cost under 2 ms of processor time; reference pictures at fixed times. It comes this early because the editor's Animation page and the first plugin wait for it |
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
down with it when `ctest` stops it after two minutes. Inside the programs `SendFailuresToStderr` does the same for assertions
and `abort`. Rejected: changing the system's PATH or its error reporting, which are the user's.

## Files from outside

**22. `stb_image` reads JPEG, and only JPEG** (allowed by the user on 22 December 2026). The brief names no library for it, glTF files
usually contain JPEG pictures, and a reader of our own would be about 700 lines. All its other formats are compiled out: PNG has
our reader, which checks the file's checksums, and what is not there cannot be attacked by a damaged file. Only
`ImageJpeg.cpp` includes it. JPEG has no checksum, so a damaged picture may come out wrong instead of as an error; the tests
make sure under AddressSanitizer that it does no harm.
