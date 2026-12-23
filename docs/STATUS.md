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
- Results with file and line, log with numbered lines, whole-file reading and writing, PNG reading and writing.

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

- **CI.** `.github/workflows/ci.yml` is written but has never run: there is no repository yet, and it only starts by hand until the
  user agrees to what it costs.
- **Linux and macOS** have been neither compiled nor run anywhere.
- UndefinedBehaviorSanitizer: MSVC has none. It is set up for Linux and has not run yet.
- **A real gamepad** has not been tried. The conversion of what GLFW reports is tested, reading it from GLFW is only compiled.

## Next

1. Milestone 2: projects, JSON-RPC and the MCP server, a headless editor; frames stepped and input injected.
2. The plugin's own repository with the parts that need no renderer. Part 2 of `PLUGIN.md` moves there.

## Questions for the user

| # | Question | Until then |
|---|---|---|
| 1 | The engine's name, and the repository on GitHub (private or public) | Called "Engine"; commits stay on this machine |
| 2 | May CI run, and on which systems? See below | It does not run |
| 3 | May ImGuizmo be struck from the brief's table? It lacks most of the gizmo and snapping the user approved (`DECISIONS.md`, 13) | Not fetched; the existing gizmo is ported |
| 4 | May `stb_image` be added (one file, public domain, reads JPEG)? glTF files usually contain JPEG pictures; the brief names no library for it, and a reader of our own would be about 700 lines | PNG only; needed by milestone 3 |
| 5 | Which font should the editor ship with? The present one uses Windows' Segoe UI, which may not be passed on. Proposal: Inter (SIL Open Font License, one file) | Needed by milestone 4 |

### What CI costs

GitHub, December 2026: a free account gets 12 US dollars of runner time a month for private repositories. After that runs
stop, unless a payment method is on file. In a public repository the runners are free.

| | A minute | One run, estimated | A month |
|---|---|---|---|
| Windows and Linux | $0.010 and $0.006 | about 8 + 2 x 7 minutes, $0.17 | about 70 runs |
| with macOS | $0.062 | about 8 minutes more, $0.67 in all | about 18 runs |

Proposal: Windows and Linux on every push to `main`, macOS by hand, about once for each milestone. The minutes are guesses until
the first run.

## Known problems

- macOS: DXC has no official build there, so shaders need the one from the Vulkan SDK (`ENGINE_DXC`). Whether NVRHI runs on
  KosmicKrisp is not known. There is no Mac here: that needs CI's, which has no real display.
- Only one graphics device can be open at a time, because NVRHI's table of Vulkan functions is one for the whole program.
