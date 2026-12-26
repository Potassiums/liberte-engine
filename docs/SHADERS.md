# Shaders made of nodes

A material looks as its own values say, or as a **shader** says that somebody has put together from nodes, as in Blender or
Godot. The shader is an asset of its own, a file `.shader`; `Material.Shader` names it. A material without one is drawn
exactly as before, by the engine's own shader.

## From the nodes to the picture

| | Where | What it does |
|---|---|---|
| `ShaderGraph` | `Engine/ShaderGraph` | The nodes and wires: the asset. Checks that they make sense |
| `ShaderNodes` | the same | What kinds of nodes there are, with their inputs, outputs and choices |
| `ShaderWriter` | the same | Writes one function of it: `void FillSurface(ShaderPoint at, inout Surface surface)`. What does not lead to the Output is left out. It also says which line belongs to which node |
| `ShaderCompiler` | `Editor/ShaderGraph` | Compiles that with the engine's own files around it to SPIR-V, with the DXC that builds the engine: `dxcompiler.dll`, 22 MB, lies beside the editor |
| `ShaderMaker` | the same | Does so beside the work, for all shaders of the project, and keeps the results |
| `CompiledShader` | `Engine/ShaderGraph` | The result as a file: `.Shaders/<id>.spirv` in the project |
| `GraphShaders` | `Engine/Render` | Takes shaders and their values to the card |
| `Surface.hlsli`, `Graph.hlsli`, `Graph.hlsl` | `Render/Shaders` | The surface that is filled, what the nodes are made with, and the entries for each pass |

**Numbers, colours and textures are not compiled in.** They lie in a buffer (`g_ShaderValues`), and `Instance.FirstValue`
says where those of a shader begin. So a number that is dragged shows at once; only other nodes, wires, choices and code are
compiled.

**A game has no compiler.** It takes the file in `.Shaders`, which the editor writes for every shader of the project, used or
not. In the file is a key made of the written HLSL and of the engine's own shader files. If it does not fit any more, the
file is stale and the editor makes it again. The folder can be deleted, and need not be kept under version control, unless
somebody wants to play the project without having opened it in the editor.

**While a shader is made**, or when it cannot be, the last one that worked is drawn, with the numbers it had. If there was
none: the material's own values while it is made, magenta squares and one message in the log when it failed.

**The surface** (`Surface.hlsli`: colour, opacity, normal, metalness, roughness, occlusion, light of its own) is the same
that the engine's own shader fills. A plugin's material kinds (`PLUGIN.md`) will fill it as well.

Shaders with a clock (Time, Scroll) get the seconds of the game, counted by its steps. While a scene is made the viewport's
clock runs as long as something in it moves. `Render.Screenshot` shows them at 0, or at its `Seconds`.

## The page

"Shader Editor" at the left end of the status bar, or Shift+F3. It shows the material of what is selected, or the material or
shader that was clicked last in the Content Browser; the pin keeps it. A material without a shader is shown as nodes that look
like it, and with nothing to show the page has a `Material Output` and waits for nodes. Both are drafts: the first change makes
the files, in the same step of the history, and a drag does so when it is let go. That is the `.shader` beside its material, a copy of the material for the entity if it
came out of a model's file, or `Materials/New Material` for the empty page. Moving nodes about is no change.

| | |
|---|---|
| Add a node | Shift+A or a right click in the open; type to search. A wire that is let go in the open offers what fits. A texture can be dragged in |
| Pick | Click, Shift or Ctrl for more, drag a box, A for all, Alt+A for none |
| Move | Drag, or G. A node without wires that is let go on a wire goes in between. Esc takes it back |
| Copy | Shift+D duplicates, Ctrl+C and Ctrl+V go through the clipboard as text, also to another shader |
| Wires | Drag from a socket. Drag one off its input to move or drop it. Ctrl and the right button cut |
| Take away | X or Delete; Ctrl+X joins the wires on both sides |
| Others | M mutes, H folds, F2 or a double click on the title renames, the eye shows what comes out of a node |
| Look around | Wheel zooms, the middle or right button moves the paper, Home shows all, F what is picked |

Beside the canvas is the material on a ball, a cube, a plane or the entity's own mesh, imported or modelled, which can be
turned, and below it the values of the nodes that are meant to be set (Value, Colour, Vector, textures). The button `</>`
shows the HLSL, with the lines of the picked node marked. An error is shown at the node it comes from, at its lines, and at
the bottom of the canvas; a click there goes to the node.

All of it is in `Editor/Window/ShaderEditor`. `ShaderDesk` holds a copy of the nodes that the mouse changes; `Commit` finds
the difference and has the commands below do it, all of one gesture as one step of the history. `ShaderPictures` draws the
preview and the pictures of nodes, only when there is something new to see. It has a renderer of its own, because the light
of a sky is worked out once for each renderer. What a canvas with nodes does by itself is `NodeCanvas`, which the Animation
Graph has as well (`WINDOW.md`).

## Commands

`Shader.Kinds` lists the nodes. `Shader.Create` makes a shader, also `From` a material; `Asset.Set` gives it to one.
`Shader.Add`, `Set`, `Remove`, `Connect`, `Disconnect` and `Arrange` change it and can be undone. `Shader.Read` waits for the
compiler and tells what is wrong at which node; `Render.Screenshot` waits as well.

## How to add a node

A `ShaderNodeKind`, before `Count`, its name in `Describe`, and one `add` in `ShaderNodes.cpp` with its sockets, choices and
notes. A function in `Graph.hlsli`. `ShaderWriter` has a `case` for each. The menus, the commands and the look follow. The
test "Every node compiles" in `TestShaderMaker.cpp` takes it in by itself, with each of its choices.

## Speed

On 23 December 2026, on a Ryzen 7 7800X3D and a GeForce RTX 5070. The compiler, from the change to the drawn shader, its four
passes beside each other: 0.2 s for 17 nodes with 5 noises among them, 2 s for 180 nodes with 60 noises. It puts each
function where it is called, so what counts is how much HLSL a node brings. For that reason the noises are written as loops,
which costs the card about a tenth more. Before that, and with one pass after the other, it was 1.3 s and 23 s.

The card, for a floor that fills 1920 x 1080 (`TestStarter RenderTests --test-case="How long nodes*" --no-skip`), all of its
light in it:

| | Surfaces |
|---|---|
| Without nodes | 0.07 ms |
| Voronoi Texture | 0.09 ms |
| Noise Texture, Detail 5 | 0.34 ms |
| The same in colours: three of them | 0.86 ms |

Materials without a shader cost what they did: they are drawn by the same code as before.

## Tests

`UnitTests`: `ShaderGraph` (what fits together, the HLSL, the kept files), `ShaderMaker` (every node through the compiler,
errors at their nodes), `ShaderCommands`, `ShaderEditor` (the page by mouse and keys). `RenderTests`: `Shaders`, where nodes
made from the materials of the showcase give the picture of the materials themselves, `ShaderChanges`, and three pictures of
the page in `Interface`.

## Limits

- The Output has what the engine's materials have: no coat, no light through skin or leaves, no sheen, no moving of vertices.
- Depth, shadows and outlines run through the nodes only for materials that are cut out.
- Colours painted on a mesh, and those of particles that are meshes, count only through the Vertex Colour node, which **Use
  Nodes** does not add.
- No groups of nodes, no frames or notes, no pictures of nodes on the real surface: they are drawn on a flat square, a metre
  wide.
- Sprites and tile maps have no materials, so no shaders either.
- A shader deleted in the Content Browser leaves its file in `.Shaders`.
- Plugins cannot bring nodes of their own yet (`PLUGIN.md`).
- On Linux the compiler is loaded from `libdxcompiler.so`. **That is written, but not compiled or run.**
