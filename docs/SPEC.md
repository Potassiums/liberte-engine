# Project brief: 3D game engine

Fill these in before you start the agent:

- Engine name: `[NAME, or "suggest three and ask me once"]`
- GitHub repository: `[URL, or "create a private one called ..."]`
- Development machine: `[OS, GPU, RAM]`

## 1. Goal

Build a small, dependable 3D game engine with an editor, for Windows, macOS and Linux (Ubuntu 24.04+). One person should be able to understand the whole codebase. Prefer fewer features that work completely over more that work partly.

The project succeeds when you, the agent, can do the following using only the editor's automation interface (section 6), with no engine changes and no help from me:

1. Build a playable Tetris with score, next piece, sound, game over and restart.
2. Build a small 3D physics game with a controllable character, moving objects, a win condition and a lit PBR environment.
3. Export both as standalone games that run from a folder outside the repository.

When a design choice is unclear, choose what best serves these three tests.

## 2. How to work

**Autonomy.** Make ordinary engineering decisions yourself and record the significant ones in `docs/DECISIONS.md` (what, why, what you rejected). Stop and ask me only if:

- the engine name or repository above is not filled in
- a fixed choice in section 3 turns out not to work
- something would cost money, need credentials, or delete work you did not create

**Continuity.** Keep `docs/STATUS.md` current with the milestone, what is done, what is next and known problems, so that a new session can continue from it alone. Create `AGENTS.md` with build, test and run commands, architecture rules and conventions. Add a skill only for a workflow you have repeated.

**Commits.** Make small commits that each build and pass tests. Before each one, review the full diff for correctness, style, missing tests and leftover debug code, and fix what you find. Push at least at the end of every milestone.

**Honest reporting.** Never describe something as working unless you ran it. If a platform or feature was only compiled, say so. Do not weaken, skip or delete a failing test to get a pass.

## 3. Fixed technical choices

| Area | Choice |
|---|---|
| Language and build | C++20, CMake with presets |
| Window and input | GLFW |
| Graphics | NVRHI on its Vulkan 1.3 backend |
| Shaders | HLSL compiled to SPIR-V with DXC at build time |
| Math | glm |
| ECS | EnTT, wrapped so its types do not leak into the scripting API |
| Physics | Jolt Physics |
| Audio | miniaudio |
| Scripting | Lua 5.4 with sol2 |
| Editor UI | Dear ImGui (docking branch) and ImGuizmo |
| Scene and project files | JSON, versioned, stable ordering so diffs are readable |
| Tests | doctest |

Pin every dependency to an exact version or commit, and record its licence in `THIRD_PARTY.md`. Do not add one for something you could write clearly in under about 200 lines.

**macOS needs proving first.** NVRHI officially supports only Windows and Linux. Target Apple silicon on macOS 26+ through KosmicKrisp, which Khronos now recommends over MoltenVK for that combination. Intel Macs and older macOS versions are out of scope. If NVRHI needs patches, keep them small and documented. If it cannot be made to work, stop and give me options.

## 4. Architecture

- `engine`: static library with no dependency on the editor
- `editor`: executable that links `engine`
- `runtime`: small executable that links `engine` and plays an exported project; it contains no editor code
- `tests`: unit, integration and rendering tests

Rules:

- Scenes are entities with components. Each component is registered once, and that registration drives serialization, the inspector, Lua access and the automation interface.
- Simulation uses a fixed timestep, 60 Hz by default. Rendering interpolates between steps.
- Every edit goes through one command layer that provides undo and redo. The GUI and the automation interface both call it, and neither has a private path.
- Assets have stable IDs, so renaming or moving a file does not break references.
- Bad user content (missing asset, malformed scene, script error) produces a clear message with file and line where possible. It never crashes the editor.

## 5. Features

**Rendering**
- glTF 2.0 import: meshes, node hierarchy, materials, textures
- Metallic-roughness PBR with directional, point and spot lights
- Image-based lighting from equirectangular HDRIs; include one or two from Poly Haven for testing
- Cascaded shadow maps with soft filtering, stable while the camera moves
- Ambient occlusion (GTAO or similar quality) without obvious halos or noise
- HDR pipeline with exposure, tonemapping and anti-aliasing

**Physics**
- Static, dynamic and kinematic bodies; box, sphere, capsule, convex and mesh colliders; triggers
- A character controller
- Raycasts, forces, impulses, and collision and trigger callbacks in Lua

**Scripting**
- Lifecycle functions: create, update, fixed update, destroy
- Access to every component, plus entity and prefab spawning and destruction, input, audio, physics, UI, scene loading and timers
- Hot reload in the editor
- Errors show file, line and stack trace, and stop only the script that failed
- No access to `os`, `io` or native modules by default
- API reference generated from the bindings so it cannot fall out of date

**Game essentials**
- Keyboard, mouse and gamepad input through named actions
- In-game UI: text, images, buttons, anchoring and scaling with resolution
- 2D and 3D audio with volume groups
- Prefabs with per-instance overrides

**Editor**
- Viewport with move, rotate and scale gizmos, plus snapping
- Scene hierarchy, inspector, asset browser, console
- Play, pause and step; stopping restores the scene exactly as it was
- Undo and redo for every edit, and a warning before unsaved work is lost

**Export**
- One action produces a folder with the runtime, packed assets and compiled scripts for the current platform
- It runs without the engine source, the editor or developer tools installed

## 6. Automation interface

This is a main feature, not an add-on. Anything a person can do in the editor, an agent must be able to do too.

Provide a local JSON-RPC interface and an MCP server on top of it. Both work with the editor window open and in headless mode. Listen on localhost only and require a per-session token.

It must cover:

- **Projects and scenes:** create, open, save, export
- **Entities and components:** create, delete, duplicate, reparent, query, read, write, and list component types with their fields, types and valid ranges
- **Assets and scripts:** import, list, write scripts, reload, and get errors back as structured data
- **Playing:** play, pause, advance an exact number of frames, inject input, read live entity state
- **Observing:** screenshot from any camera to PNG, and read logs since a given point
- **History:** undo, redo, and group several edits into one step

Errors must say what was wrong and what would be valid. A test must fail if an editor command has no automation equivalent.

## 7. Testing

- **Unit tests** for all non-trivial logic: math, serialization, asset handling, command layer, script bindings.
- **Integration tests** that run headless: load a scene, step frames, inject input, check the state.
- **Rendering tests** that compare screenshots with reference images within a tolerance. Look at each new or changed reference yourself before accepting it.
- **A feature test project** that uses every component and every Lua function. A test compares it with the registered components and bindings, and fails if any is missing.
- **CI on GitHub Actions** for all three platforms: build with warnings as errors and run every test that needs no GPU. Run the rendering tests on Linux with a software Vulkan driver (lavapipe).
- **Extra checks:** AddressSanitizer and UndefinedBehaviorSanitizer runs, and Vulkan validation layers in debug builds. Both must report no errors.

Bug fixes start with a test that reproduces the bug.

## 8. Code style

- `PascalCase` for types, functions, namespaces and files; `camelCase` for locals and parameters
- `m_PascalCase` for private members, `s_PascalCase` for statics, plain `PascalCase` for public struct fields
- Tabs for indentation; opening braces on the next line
- Clear ownership: values first, then `std::unique_ptr`; shared ownership only where it is really shared
- Comments explain why, not what
- No commented-out code, and no TODO without an entry in `docs/STATUS.md`

Enforce formatting with `.clang-format` and check it in CI.

## 9. Milestones

Finish each one, including its tests, before starting the next.

| # | Milestone | Finished when |
|---|---|---|
| 0 | Foundations | CI is green on windows platforms, and a lit triangle renders through NVRHI |
| 1 | Core | Scenes with entities and components save and reload identically; the command layer supports undo; input and logging work |
| 2 | Automation | An agent can build, save and inspect a scene headless through MCP |
| 3 | Renderer | A glTF scene renders with every rendering feature in section 5 and passes the reference image tests |
| 4 | Editor | A scene can be built and played entirely in the GUI, and the automation parity test passes |
| 5 | Gameplay | Physics, Lua, audio, prefabs and in-game UI work together in the feature test project |
| 6 | Export | An exported game runs from outside the repository with no developer tools |
| 7 | Proof | Both games from section 1 are built through automation alone, exported and played through with injected input |

If milestone 7 exposes a gap in the engine, fix the engine, add a test and rebuild that part of the game properly. Do not work around it in the game.

## 10. also must be in version 1

Skeletal animation, particles, networking, terrain, global illumination, ray tracing, 
## 11. Done

The project is done when:

- all milestones meet their conditions
- a fresh clone builds and passes all tests using only the README
- the feature test project holds 60 fps at 1920×1080 on the development machine in a release build, with measured frame times recorded
- the final report lists, for each platform, what was run on real hardware, what only passed in CI, and every known problem
