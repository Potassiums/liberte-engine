# Status

**Milestones 0, Foundations, 1, Core, 2, Automation, 3, Renderer, 3A, skeletal animation, and 3B, the atmosphere: done on
Windows.** Linux and macOS are postponed. Of milestone 4, the editor, the interface for plugins is done, and of the window
viewport, Outliner, Details, Lighting, Content Browser, log, history, playing in it, the Modelling Mode, the Shader Editor, the
Animation page, the Interface page, the VFX page and the project's settings. Of milestone 4A, 2D, everything is done that needs
no brushes.
Milestone 5, gameplay, is done: physics, sound, scripts in Lua, prefabs, the interface inside a game, and 5A, particles.

## What works

Run on the development machine (Windows 11, Ryzen 7 7800X3D, GeForce RTX 5070 and the processor's Radeon). The library, the two
programs and the tests build without warnings in debug, in release and with
AddressSanitizer, and all tests pass in all three. A fresh clone builds and
passes with the README's commands, and so does GitHub's Windows machine on every push, where the suites that draw are left
out for want of a graphics card.

**Foundations**
- A lit triangle is drawn through NVRHI on Vulkan 1.3, without a window into a picture, and into the pictures of a window
  that is never shown. Both agree with the accepted reference. Vulkan's validation layers and NVRHI's find nothing wrong.
- The best adapter is chosen by itself; one can be picked by name.
- No test can open a window: not for a missing DLL, not for a crash or a failed assertion. One that hangs is stopped.
- Results with file and line, log with numbered lines, whole-file reading and writing, PNG reading and writing, JPEG
  reading.

**Core**
- JSON whose errors name line and column, and which writes every float so that it reads back as the same one (all 2^32 were
  tried).
- Types described once (fields, limits, units, versions with upgrades). Wrong values are refused with what would be valid.
- Worlds: entities in a tree, components of any described type, among them types that are known only while running.
- Scene files that save and reload identically. Components that cannot be read are kept and written back byte for byte.
- Sixteen commands for entities, components, history and scenes. Undo, redo, groups, merging of drags, a warning before unsaved
  work is lost. 400 random edits are undone and redone twice, compared as text after each step.
- Named actions, multiple gamepads, local profiles and runtime rebinding (`INPUT.md`). Keys and mouse were run through
  a hidden window's message queue. Controller states and simultaneous presses were simulated.

**Automation**
- The editor runs without a window: `--headless` for JSON-RPC, `--mcp` as an MCP server, `--mcp --attach` for one that is running
  (`README.md` says how).
- 159 commands: projects and their settings, plugins, scenes, entities, components, assets, files, sheets, tile maps,
  particles, colliders, meshes, animations, shaders, scripts, prefabs, a game's interface, the atmosphere, history, playing,
  physics, sounds, screenshots, log. Each tells its arguments as a JSON Schema. The parity test asks for every one of them over
  the wire.
- A game is played in a copy of the scene, in real time or by an exact number of steps, with keys, sticks and pointer injected.
  Its entities and input actions can be read at any moment. Characters play their clips in it, things fall and collide, and
  scripts say what happens.
- A test starts the real editor as an agent does and builds, saves, plays and inspects a scene through MCP; a second editor, with
  the other version of the protocol, opens and reads it. The messages were checked against both official schemas once, by
  hand. **No session of Claude itself has been connected yet.**

Measured in release: 50,000 entities are saved in 0.3 s and loaded in 0.6 s; one edit costs 3 microseconds.

**Renderer** (`RENDERER.md` says how it works, what its limits are and how fast it is)
- glTF 2.0 files with meshes, nodes, materials, textures, lights and cameras, as text or binary; PNG, JPEG and `.hdr`
  pictures; materials made in the editor. Assets keep their ids when files are renamed or moved. Damaged files give a
  message.
- Metallic-roughness materials, opaque, cut out and transparent, with normal, occlusion and emission textures. Suns, point
  and spot lights. Soft shadows from all of them, still while the camera moves. Light and reflections from a picture of a
  sky.
- Ambient occlusion, bloom, exposure by hand or automatic, two tone curves, smooth edges.
- A test scene with each of these is drawn and compared, on the GeForce RTX 5070 and on the processor's Radeon. All ten new
  reference pictures were looked at before they were accepted; what can be computed is checked without a picture.
- A picture of 1920 x 1080 with 1,100 parts, 3.6 million triangles and 314 lamps takes 1.6 ms, one with 11,400 parts 7.7 ms.
- Nine commands for assets and models (import, make, change, move, place) and one for screenshots from any place, which an
  agent gets as a picture. 361 screenshots in a row leave the editor's memory where it was.

**Skeletal animation** (`ANIMATION.md` says how it works, what its limits are and how fast it is)
- glTF skeletons, skins and clips. A placed character plays at once, throws shadows and is drawn with every kind of material.
- Motions loop, fade into each other, follow each other, and are blended by a number (walking to running). Clips tell events
  at their time. Things hang on joints: lamps, cameras, other models,
  also of a character they are not below, and with its rotation or without.
- Clips are assets. One from a model can be made into a file of its own, whose keys can be read, set and removed, by an agent
  as by the Timeline, which makes the file with the first change. A clip can be locked.
- The Timeline, the first panel of the page Animation: playing, keys, curves with handles, auto key, moving a joint by its
  numbers, copying to other joints, few keys out of many, and the character in that pose beside it. Everything is a step of the
  history, a drag as a whole.
- Its curves have the menu one knows from Blender's Graph Editor: types of handles, ten eased ways to the next key, from
  Sinusoidal to Elastic, mirroring, snapping, and pasting for the other side of the body. A chosen key has handles to
  pull wherever a curve or a straight way reaches or leaves it, and a key that is dragged stops exactly over or under another
  one, with a line between them.
- 26 tests click and type through the Timeline, 24 more try what it does to keys without a window, and its reference pictures
  were looked at before they were accepted. **The user has begun to use it with a real mouse**; what they found is put right.
- Animation Graphs: an asset with nodes, blends by one number or two, and states with transitions and conditions, that any
  number of characters play in a game and in the viewport. A game sets its parameters. Characters without one are as before.
- The Animation Graph and the State Machine, the other two panels of the page, on the canvas the Shader Editor has too: the
  graph is built with the mouse while a character plays it at the side, with parameters to try it out and what is played
  shown at nodes, states and arrows. 26 tests build graphs and machines in them; three new reference pictures were looked at
  before they were accepted. **Nobody has used them with a real mouse yet.**
- A parameter can be a Vec3, and the node Look At turns a joint towards one: a head that follows somebody. Tried by tests, and
  one new reference picture was looked at. **Nobody has used it with a real mouse yet.**
- A parameter can be a rotation as well, a Quat, and the node Two Bone IK bends a leg or an arm until its end is at a place in
  the world, turned as it is told: a foot on a step, a hand on a railing. Tried by tests, and one new reference picture was
  looked at. **Nobody has used it with a real mouse yet.**
- Details lists the parameters of an Animator's graph. Each character can begin with other values, and go back to the graph's.
- An agent makes the same graphs with ten commands, and is told what does not work yet.
- `Render.Screenshot` shows a character at any time from now, without playing.
- A hundred characters of 60 joints take 0.7 ms of processor time, for a picture and a step of the game together.
- Three new reference pictures were looked at before they were accepted. A mesh that is moved by a joint looks exactly like
  one that is moved by its entity.

**The atmosphere** (`ATMOSPHERE.md` says how it works, what its limits are and how fast it is)
- One component gives a scene a sky by place, date and time: sun, moon with its phase, stars, thin clouds, haze. All light
  on the scene follows from it, by day and by night.
- The clock runs in a game, through sunset, night and midnight. Tests go through whole days in small steps and find no jump.
- Sun and moon stand where the almanac says, three eclipses among them.
- A sky that is another one in every picture costs 0.16 ms on the GeForce RTX 5070.
- An agent asks where everything stands and places the sun by its height. Tried through MCP with the real editor.
- Seven new reference pictures, from noon to stars, were looked at before they were accepted.

**Plugins** (`PLUGIN.md` says how they work and how to make one)
- A plugin adds component types, systems, importers, assets from outside of the project, settings, and in the editor commands
  and queries, which are automation methods and MCP tools at once.
- They come and go with the project, and can be built again and reloaded while it is open. Nothing is lost without them.
- One that does not fit is refused with the reason. One that throws, wherever it does, leaves the editor and the scene as they
  were.
- A plugin can be built in a repository of its own. A test does that.

**The editor's window**
- `editor` without an option opens it. It asks for a project or makes one, and other programs can use it at the same time.
- The viewport: flying, turning, sliding, looking through cameras; picking by a click; the gizmo to move, turn and scale, with
  steps; a gizmo that turns the view, a compass, icons for lamps and cameras, lines for what they reach. The mouse is asked
  as late as possible, so that the view does not lag behind it (`RENDERER.md`, "How old a picture is").
- What is selected has an outline in the blue of the Z axis. A brighter blue goes round it with a faint glow, as long as the
  window is looked at. A small picture shows what the selected camera sees, and is pulled to any size and shape at its edges.
- Every page begins empty and ready to be worked on, and the first thing that is done there makes the file.
- The sun has an icon in the scene that can be put anywhere. Turned it turns the sun, scaled it makes the sun in the sky larger.
- The Outliner with a search, an eye for each row, dragging, and blue dots for what is not saved. Details for every described
  type, several entities at once, and materials. Lighting for the sun and the sky, *Simple* with what one mostly turns, among
  it the moon's shadow from new to full, and *Advanced* with everything.
- The Content Browser makes, renames, moves, copies and deletes files and folders, which go to the Recycle Bin; folders can have
  an icon and a colour. Output Log with counts and a search. History, where a click goes back to a step.
- Playing in the viewport, simulating, pause, single steps. Esc gives back the keys and the mouse, and a second time stops.
- Every change goes through the commands an agent uses, so it can be undone. Unsaved work is asked about before it would be lost.
- Project Settings (menu Edit) has all that belongs to the project: name, start scene, steps, input actions, collision layers,
  audio and plugins. A key, a button or a stick is pressed to be bound, or chosen from a list. 9 tests click through it; one new
  reference picture was looked at. **It was tried with made-up events only, not with a real gamepad.**
- What the user sets for themself, and where the panels and the window were, is kept in `Editor.json` in their own folder.
- 39 tests click and type their way through it without a window or a card; 8 more make the real one, never shown. Three new
  reference pictures were looked at before they were accepted.
- By hand, on a desktop that is not shown: maximised it leaves the taskbar free, comes back where it was, answers other programs
  while it is minimised, and takes about 1 % of one core at rest. **Nobody has used it with a real mouse yet.**

**The start** (`WINDOW.md`, "The start", says how it works)
- A splash screen is there at once. Its wireframe grows out of the eye as far as the editor has come, with the real steps and
  counts below it, and the eye lights up when all is ready. Half a second later it falls apart in small squares, from the
  right to the left. It is seen only when the program starts. The projects menu shows by itself how far the opening of a
  project is.
- The projects menu, in a window of its own or in front of the editor: the projects that were open here with a picture of how each
  looked last, when that was, version, start scene, plugins and size. It works with the mouse and with the keyboard.
- A new project begins as a flat scene or as a play area with stairs, ramps, boxes, gaps, a tunnel, a doorway, balls and three
  figures, all of it solid.
- Other programs can use the editor while the menu is open.
- 29 tests, most of them with a made-up mouse; 7 more draw both screens with the card and start the real program, never shown.
  Four new reference pictures were looked at before they were accepted. **Nobody has seen either on a real desktop yet.**

**The Modelling Mode** (`MODELLING.md` says how it works and what its limits are)
- All 18 tools: ten forms by their measures, CubeGrid, outlines and paths that are pulled up, outlines and lines that are turned
  round an axis, lines that are drawn, taken from meshes and filled.
- CubeGrid as in Unreal: E and Q, Ctrl+E and Ctrl+Q, Z for corners, T, R, Shift and drag to choose. It goes on with a mesh that
  was made here, and builds on whatever is there.
- Until a tool is accepted everything it did can be taken back step by step, also after it was cancelled. Then it is one step of
  the history.
- An agent does the same with 13 commands, and can besides unite and cut bodies, and give single faces a material.
- Bodies that were closed stay closed. That was tried with many thousands of random cuts, combinations and pulled corners.
- 37 tests click and type their way through every tool. Two new reference pictures were looked at before they were accepted.
  **Nobody has used it with a real mouse yet.**

**Shaders made of nodes** (`SHADERS.md` says how they work, how the page is used, what the limits are and how fast it is)
- A material can look as nodes say: 37 kinds beside the Output, among them textures, noises, ramps, maths, bumps, the time,
  and a piece of own HLSL. What it makes is drawn everywhere, in the viewport, in screenshots and in a played game, opaque,
  cut out and transparent.
- They are compiled in the editor, beside the work, and kept in the project. The renderer without the editor draws them from
  there.
- Numbers, colours and textures show at once. An error is told at its node; until it is gone the last shader that worked
  stays.
- The nodes of a material are there as soon as anything is clicked that has one; the first change writes them into its file.
- The page: canvas with search, wires, copy and paste, muting, folding, cutting, minimap; pictures of nodes; the material on
  a ball, a cube, a plane or its own mesh, imported or modelled; the parameters as a list; the HLSL. All of it can be
  undone, and works while an agent does the same.
- Nine commands, tried through MCP with the real editor: made, broken, told what is wrong, mended, drawn and played.
- The nodes that are made of the showcase's materials give the same picture as those. Every node is compiled by the tests
  with everything that can be chosen in it. 34 tests click and type through the page; four new reference pictures were looked
  at before they were accepted. **Nobody has used it with a real mouse yet.**

**What the editor's window stands on** (none of it needs the window)
- What is selected and where the user looks at the scene from belong to the session. An agent reads and sets both, brings
  entities into the picture, asks what is at a pixel, and takes a screenshot of what the user sees.
- Undo and redo select again what was selected then.
- What is under the pointer is found by the triangles of the meshes, characters as they stand at the moment.
- The gizmo as logic: which handle is under the pointer, what pulling it does, six kinds of axes, five pivots, steps.
- The renderer draws lines around what is selected, weaker where something hides it, and a grid on the ground.

**2D** (`2D.md` says how it works, what its limits are and how fast it is)
- Sprites from pictures and sheets, with pivots, flips, windows whose borders keep their size, light on them or from them.
  Sheets are cut evenly, by hand, or by what is empty between the figures.
- Clips of a sheet are played in a game, loop and follow each other. Water and torches move in a map by themselves.
- Tile maps without edges, written and read by an agent as rows of letters, painted, filled and flooded. A stroke is one step of
  the history.
- One rule says what covers what, for sprites, tiles and transparent meshes. A click finds what is seen there.
- Pixel art stays sharp, without seams or colours of neighbours; a camera can keep to whole pixels.
- A new project or scene can begin flat. Tried through MCP with the real editor: a board of blocks, from the picture file to the
  saved scene.
- One new reference picture was looked at before it was accepted.
- A map of 1000 x 1000 tiles costs 0.1 ms. **100,000 single sprites take 0.9 ms on the card, but 5.5 ms on the processor; the
  aim was 2 ms.**

**Physics** (`PHYSICS.md` says how it works, what its limits are and how fast it is)
- Boxes, balls, capsules, polygons and tile maps are solid. Bodies fall, bounce, slide, roll and come to rest; lifts carry what
  stands on them; triggers tell what is in them; layers pass through each other.
- A figure that is steered walks, climbs steps and slopes, slides along walls, jumps through platforms from below, rides on lifts
  and pushes crates.
- The same components serve games in space and flat ones. Over the tiles of a map everything goes as over one floor.
- Rays, shapes and touches can be asked for by systems and plugins, and by an agent, also about a scene that is not played.
- One command fits a collider to what is drawn; a screenshot shows the outlines of all that is solid.
- Meshes are solid as the hull around them or as their triangles: a whole model at once or part by part, imported or modelled.
  Balls and figures go over the edges between triangles without catching on them.
- Joints hold bodies together: fixed ones, hinges, sliders, balls, and distances for rods, ropes and springs, with limits, motors,
  springs and a force at which they break. An agent built a door, a chain, a bridge, a lift and a car with four wheels through
  MCP commands alone and played them; that is a test.
- The same game is the same to the last bit on this machine.
- Tried through MCP with the real editor: a small level with slopes, crates, a ball and a figure, from the pictures to the played
  game. Two new reference pictures were looked at before they were accepted.
- 1000 bodies on a heap take 3.3 ms a step, 1.9 in a flat scene; 10,000 things that stand still 0.9 ms.
- What a game calculates wrong, like a speed divided by zero, is put back, and the log says so.

**Sound** (`AUDIO.md` says how it works, what its limits are and how fast it is)
- WAV, FLAC and MP3 files are assets. Short ones are held, long ones streamed.
- A source has volume, pitch, repeats and fades, and is heard from its place, near and far, or everywhere. The same in flat
  scenes. The game is heard from its listener or its camera.
- Volume groups (Music, Effects, Voices, and what a project adds), which a game changes while it runs, with fades.
- Systems and plugins play a sound once, at a place or without one, move it, stop it, and ask whether it is over.
- Pausing, stopping and taking entities away do not click. Loops have no gap. Of too many sounds the least important are left
  out and come back; too much together is turned down before it crackles.
- Without speakers the same game gives the same samples to the last bit. With them, what it knows of its sounds stays the same.
- In the editor: listening from the Content Browser and Details, icons and distances in the viewport, a switch for the sound
  of games.
- Six commands. An agent learns what a scene would sound like without a device: levels over time, what begins and ends, what
  is probably a mistake.
- All of it is checked by its samples. **Nobody has listened to it yet, and it has never opened real speakers**: that is only
  compiled, and tried with a device that is pretended.

**Scripts** (`LUA.md` says how they work, what their limits are and how fast they are; `LUA_API.md` lists what they can call)
- Lua 5.4. A file says what a kind of thing does, and what can be set for each of them. Those values are rows in Details, with
  limits, notes and choices, and part of the history like any other.
- They reach every component, also those of plugins, input, physics, sound, assets, timers and other scenes. A plugin can have
  functions for them.
- A saved file is taken over while the game runs, without beginning again. A mistake stops one script of one entity and is told
  with file, line and how it came there, mostly with what was probably meant. What does not end is stopped.
- The same scene, seed and keys give the same game to the last bit, random numbers and all.
- A script is opened in the user's own text editor, which they can choose (Visual Studio Code, Visual Studio, Rider or
  another), at the line of the mistake if there is one, and the project gets a file with which editors complete and explain
  names. **Only the arguments were tried: no text editor has been opened by it yet.**
- Fourteen commands. An agent made a small game, was told of its mistake, mended it while it ran and played it to the end; that
  is a test.
- `tests/Projects/Lanterns`, a small game of scripts alone, is played, lost and begun again. `tests/Projects/Features` uses every
  component and every function; its test names whatever is not reached.
- 1000 things that a script moves take 0.5 ms a step. A game without scripts pays nothing.
- 96 tests; four new reference pictures were looked at before they were accepted. 15 of them play scripts that mean harm:
  endless loops inside Lua's own functions, all memory taken, tables that refuse to be read. The program goes on after each of
  them. **Nobody has written one by hand in the window yet.**

**Particles** (`PARTICLES.md` says how they work, what their limits are and how fast they are; milestone 5A)
- Effects are assets made of emitters, and emitters of twenty kinds of modules: where particles begin, how fast, how large, what
  pulls at them, what they hit, how they look over their life. Values are constant, random, curves, or parameters that each
  source and each script can set.
- The graphics card moves, sorts and draws them, as sprites or as bodies with materials and shadows. They fade before they go
  into something solid, and bounce off what the camera sees.
- The same seed gives the same picture, also to whoever looks later.
- **The page VFX**, the fifth at the bottom of the window: an effect plays while it is made, with its emitters as cards, a
  strip of time and the values of what is chosen. Modules and emitters are dragged, copied and pasted, also between effects. One
  that is selected in the scene plays there.
- Four commands; Lua plays effects and sets their parameters. A value that is taken from a parameter that is not there is
  refused, and one follows when its parameter gets another name.
- 100,000 sprites take 0.2 to 0.3 ms on a GeForce RTX 2080 SUPER, where 2 were the aim; 100,000 cubes with shadows some 3 ms.
- 42 tests; their reference pictures were looked at. **Drawn only on that card, and nobody has made
  an effect with a real mouse yet.**

**Prefabs** (`PREFABS.md` says how they work)
- Something is built once, kept in a file and placed any number of times. Changing the file changes all copies, except for what
  is different about them: values, components, names, and parts that were deleted. Prefabs have copies of other prefabs in them.
- What is different is taken back or put into the prefab, by itself or all at once. Everything is a step of the history, also what
  is written into the prefab's file.
- Without its file a copy waits, and nothing of what was changed on it is lost.
- In the window: made and placed by dragging, opened like a scene with a way back to where one was, a list of what is different
  about a copy. **Nobody has used it with a real mouse yet.**
- Scripts make copies while a game runs, with `World.Spawn`. A plugin can bring prefabs, such as a level of another program.
- Six commands. A test does hundreds of things in random order with prefabs, copies and copies in prefabs, and takes them all
  back and does them again.

**The interface inside a game** (`INTERFACE.md` says how it works, how its page is used and what its limits are)
- Menus, health bars and texts are ordinary entities: a Canvas, and on it Boxes with a picture or a plain area, a text, a button,
  or a stack that puts them in a row, a column or a grid. They hold on to edges and grow with the display.
- Panels with round corners, gradients, strokes inside, across or outside the edge, shadows, glow and inner shadows. Text in Inter
  or in the project's own TrueType fonts, sharp at every size and angle. A damaged font gives a message.
- Buttons work with the mouse, the keys and a gamepad. Who clicks one does not shoot, and a menu keeps the mouse for itself.
- A Canvas can be linked to others: a click on a button opens one, `Esc` leads back. It can say what it is for, such as a Main
  Menu or a Heads-Up Display, and behaves accordingly. A Pause Menu opens with `Esc` or the gamepad's menu button and the game
  stands still behind it. None of that needs a script.
- Scripts change all of it, hear of clicks, and find where something in the world is on the screen, for a name over a head.
- **The Interface page**, the fourth at the bottom of the window: all Canvases on endless paper, as the game draws them, and,
  for each that wants it, over what its camera sees. It begins as empty paper. Arrows show which Canvas opens another, are
  pulled from one to the other and ask with a click what the player clicks for it. Draw, drag, pull, turn, align, copy, put
  into rows, type onto a button, drop pictures and prefabs, and see it in the shape of a phone or a wide display. Lines show
  where things are in line, and each drag is one step of the history.
- After what the user said on 25 December: the page has an outliner of its own at the left, and the main one leaves those
  items out; Canvases are moved and pulled larger on the paper and are kept in folders with a colour; the tools are in a bar
  in the lower middle; X, Y, W and H have colours; and fill, stroke, effects, text and auto layout are changed in Details,
  which shows what lies on the screen in the order in which one designs.
- Nine commands do the same for an agent, and one of them says where everything lies on a display of any size.
- Ten panels with texts cost 0.02 ms on the card and up to 0.05 ms on the processor; 510 of them 0.35 and 0.33 ms.
- The page was gone through a second time on 25 December: some forty things were put right, among them texts that lay over each
  other on an empty page, `Ctrl+G` on a Box at the top, which stopped the editor, and tools that a narrow page had no room for.
- 201 tests without a card, 110 of them about the page with a made-up mouse; 20 draw, and their new reference pictures were looked
  at before they were accepted. **The user has begun to use the page with a real mouse**; no real gamepad was tried.

## What is missing from milestones 0 to 3B

Of the brief's list for the automation interface, export comes with what it is about (6).

- **Of the window**: wireframe, a game in a window of its own, small pictures of assets, brushes for tile maps, and what
  plugins can add to it. None of these has a button until it works. A game cannot say itself yet whether it wants the
  pointer: it is held when the game asks how far the mouse moves.
- **Of modelling**: imported meshes cannot be changed. The brief does not ask for it; an editable copy of one would be a small
  command.
- **Of shaders**: groups of nodes, frames, nodes and kinds of materials from plugins, moving vertices, anything the engine's
  materials do not have themselves (`SHADERS.md`). Exported games will need `.Shaders` packed with them (6).

- **Linux** is postponed (the user, 22 December 2026). Its one CI run stopped while compiling the engine: GCC's
  `-Wmissing-field-initializers` objects to `Error{"text"}`, and warnings are errors. That may be a matter of one option in
  `ApplyProjectOptions`; what comes after it is not known. **macOS** is postponed for want of a shader compiler and has never
  run.
- **The tests that start the editor as a program** run on Windows only: `Tests::ChildProcess` is not written for other
  systems.
- **Of animation**: layers for a part of the body, clips that are added on top, inverse kinematics of more than two bones,
  morph targets. The brief asks for none of them; `ANIMATION.md` lists them as limits.
- **Of the atmosphere**: thick clouds, shafts of light, fog in hollows. The brief asks for none of them; `ATMOSPHERE.md` lists
  them as limits. Its place in exported games comes with those (6).
- **Of 2D**: brushes and the cutting of sheets by hand in the window (4), the two proof games (7).
  Normal maps on sprites and shadows from them are limits, not plans.
- **Pictures between two steps of a game.** Things are drawn where the last step of 1/60 s left them. Moving them on smoothly
  for faster screens comes with the editor's viewport (4), where it can be seen.
- **Of a game's interface**: lists that scroll, fields to type into, sliders ready made, words of another colour in a text,
  writing from right to left (`INTERFACE.md`). The brief asks for none of them.
- **Of particles**: ribbons, particles that are lamps, emitters that follow others, modules of the user's own (`PARTICLES.md`).
  The brief asks for none of them.
- **Of sound**: OGG files, for which the user would have to agree to one more library; echo, muffling, groups inside groups
  (`AUDIO.md`). `runtime` has to open the speakers once it plays games (6), and to close when a script says `Game.Quit`.
- UndefinedBehaviorSanitizer: MSVC has none. It waits for Linux.
- **A real gamepad** has not been tried. The conversion of what GLFW reports is tested, reading it from GLFW is only
  compiled.

## Next

1. The rest of milestone 4: what plugins can add to the window, and what is listed above.
2. The rest of 4A: painting tiles and cutting sheets in that window.
3. Exporting a game (6), and the games that prove it (7).

## Questions for the user

| Question | Until then |
|---|---|
| The licence. Without one others may read the public code but not use it | None is given |

Answered on 22 December 2026: the engine is called Liberté Engine. The repository is public and Dioinecail is invited to it,
nobody else. CI may run as long as it is free. ImGuizmo is left out (`DECISIONS.md`, 13), `stb_image` is in (22). The editor
ships with the font Inter (SIL Open Font License), from milestone 4. On 23 December 2026: full 2D games are to be possible, and
Dear ImGui and Inter may go in now; the splash screen and the projects menu are approved as they were drawn, and
their artwork and the logo may be in the public repository.

## Known problems

- Once, on a busy computer, an editor that was started with `--mcp` and told to quit by another program did not end within ten
  seconds (`UnitTests.Programs`, "An MCP server ends when another program has its editor quit"). It had already taken itself off
  the list of running editors, so it hung at the very end of the process. 1,180 more runs of that test ended as they should; the
  cause is not known.
- 100,000 sprites take the processor 5.5 ms where 2 were the aim (`2D.md`).
- With more than some 20,000 objects in view the processor takes longer than the graphics card (`RENDERER.md`).
- macOS: DXC has no official build there and is not in Homebrew, so shaders need the one from the Vulkan SDK (`ENGINE_DXC`).
  Without it nothing can be configured, so CI leaves macOS out unless it is started by hand. Whether NVRHI runs on
  KosmicKrisp is not known. There is no Mac here: that needs CI's, which has no real display.
- Only one graphics device can be open at a time, because NVRHI's table of Vulkan functions is one for the whole program.
