# Status

**Milestones 0, Foundations, 1, Core, and 2, Automation: done on Windows.** Linux and macOS are postponed.
Milestone 3, the renderer, is next.

## What works

Run on the development machine (Windows 11, Ryzen 7 7800X3D, GeForce RTX 5070 and the processor's Radeon). The library, the two
programs and the tests build without warnings in debug, in release and with
AddressSanitizer, and all tests pass in all three. A fresh clone builds and
passes with the README's commands, and so does GitHub's Windows machine on every push, where the two suites that draw are left
out for want of a graphics card.

**Foundations**
- A lit triangle is drawn through NVRHI on Vulkan 1.3, without a window into a picture, and into the pictures of a window
  that is never shown. Both agree with the accepted reference. Vulkan's validation layers and NVRHI's find nothing wrong.
- The best adapter is chosen by itself; one can be picked by name.
- No test can open a window: not for a missing DLL, not for a crash or a failed assertion. One that hangs is stopped.
- Results with file and line, log with numbered lines, whole-file reading and writing, PNG reading and writing, JPEG
  reading.

**Core**
- JSON whose errors name line and column, and which writes every float so that it reads back as the same one (all 2^32 were tried).
- Types described once (fields, limits, units, versions with upgrades). Wrong values are refused with what would be valid.
- Worlds: entities in a tree, components of any described type, among them types that are known only while running.
- Scene files that save and reload identically. Components that cannot be read are kept and written back byte for byte.
- Sixteen commands for entities, components, history and scenes. Undo, redo, groups, merging of drags, a warning before unsaved
  work is lost. 400 random edits are undone and redone twice, compared as text after each step.
- Named input actions for keyboard, mouse and gamepad. Keys and mouse were run through a hidden window's message queue.

**Automation**
- The editor runs without a window: `--headless` for JSON-RPC, `--mcp` as an MCP server, `--mcp --attach` for one that is running
  (`README.md` says how).
- 38 commands: projects and their settings, scenes, entities, components, history, playing, log. Each tells its arguments as a
  JSON Schema. The parity test asks for every one of them over the wire.
- A game is played in a copy of the scene, in real time or by an exact number of steps, with keys, sticks and pointer
  injected. Its entities and input actions can be read at any moment. Games have no contents yet: scripts and physics come with
  milestone 5, so only the tests have something that moves.
- A test starts the real editor as an agent does and builds, saves, plays and inspects a scene through MCP; a second editor, with
  the other version of the protocol, opens and reads it. The messages were checked against both official schemas once, by
  hand. **No session of Claude itself has been connected yet.**

Measured in release: 50,000 entities are saved in 0.3 s and loaded in 0.6 s; one edit costs 3 microseconds.

## What is missing from milestones 0 to 2

Of the brief's list for the automation interface, these come with what they are about: screenshots with the renderer (3), scripts and
their errors (5), assets with 3 to 5, export (6). "With the editor window open" comes with the window (4).

- **Linux** is postponed (the user, 22 December 2026). Its one CI run stopped while compiling the engine: GCC's
  `-Wmissing-field-initializers` objects to `Error{"text"}`, and warnings are errors. That may be a matter of one option in
  `ApplyProjectOptions`; what comes after it is not known. **macOS** is postponed for want of a shader compiler and has never run.
- **The tests that start the editor as a program** run on Windows only: `Tests::ChildProcess` is not written for other systems.
- UndefinedBehaviorSanitizer: MSVC has none. It waits for Linux.
- **A real gamepad** has not been tried. The conversion of what GLFW reports is tested, reading it from GLFW is only compiled.

## Next

1. Milestone 3, the renderer: glTF import, PBR materials, lights, shadows, image-based light, bloom, tonemapping, FXAA.
   Screenshots join the automation interface.
2. Milestone 3A, skeletal animation (`DECISIONS.md`, 12).
3. The first plugin's own repository: the parts that need no renderer.

## Questions for the user

| Question | Until then |
|---|---|
| The licence. Without one others may read the public code but not use it | None is given |

Answered on 22 December 2026: the engine is called Liberté Engine. The repository is public and Dioinecail is invited to it,
nobody else. CI may run as long as it is free. ImGuizmo is left out (`DECISIONS.md`, 13), `stb_image` is in (22). The editor
ships with the font Inter (SIL Open Font License), from milestone 4.

## Known problems

- macOS: DXC has no official build there and is not in Homebrew, so shaders need the one from the Vulkan SDK (`ENGINE_DXC`).
  Without it nothing can be configured, so CI leaves macOS out unless it is started by hand. Whether NVRHI runs on
  KosmicKrisp is not known. There is no Mac here: that needs CI's, which has no real display.
- Only one graphics device can be open at a time, because NVRHI's table of Vulkan functions is one for the whole program.
