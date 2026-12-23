# Status

**Milestone 0, Foundations, and milestone 1, Core: done but for CI and Linux**, which both need a repository on GitHub.
Milestone 2, Automation, is next.

## What works

Run on the development machine (Windows 11, Ryzen 7 7800X3D, GeForce RTX 5070 and the processor's Radeon). The library, the two
programs (which only print their version so far) and the tests build without warnings in debug, in release and with
AddressSanitizer, and all tests pass in all three. A fresh clone of the first commit built and passed with the README's commands.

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

Measured in release: 50,000 entities are saved in 0.3 s and loaded in 0.6 s; one edit costs 3 microseconds.

## What is missing from milestones 0 and 1

- **CI.** `.github/workflows/ci.yml` runs on every push to `main` once the public repository exists. It has never run so far.
- **Linux and macOS** have been neither compiled nor run anywhere.
- UndefinedBehaviorSanitizer: MSVC has none. It is set up for Linux and has not run yet.
- **A real gamepad** has not been tried. The conversion of what GLFW reports is tested, reading it from GLFW is only compiled.

## Next

1. Milestone 2: projects, JSON-RPC and the MCP server, a headless editor; frames stepped and input injected.
2. The first plugin's own repository: the parts that need no renderer.

## Questions for the user

| Question | Until then |
|---|---|
| The engine's name | Called "Engine"; commits stay on this machine, because the repository needs the name |
| The licence. Without one others may read the public code but not use it | None is given |

Answered on 22 December 2026: the repository is public and Dioinecail is invited to it, nobody else. CI may run as long as it is
free. ImGuizmo is left out (`DECISIONS.md`, 13), `stb_image` is in (22). The editor ships with the font Inter (SIL Open Font
License), from milestone 4.

## Known problems

- macOS: DXC has no official build there and is not in Homebrew, so shaders need the one from the Vulkan SDK (`ENGINE_DXC`).
  Without it nothing can be configured, so CI leaves macOS out unless it is started by hand. Whether NVRHI runs on
  KosmicKrisp is not known. There is no Mac here: that needs CI's, which has no real display.
- Only one graphics device can be open at a time, because NVRHI's table of Vulkan functions is one for the whole program.
