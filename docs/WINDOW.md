# The editor's window

What the user sees when they start `editor`. It shows a `Session` and changes it only through commands, the same ones that agents
use, so whatever is done in it can be undone, and both can work on one scene at the same time.

## Parts

All of it is in `editor/Editor/Window`, namespace `Engine::Editor::Ui`.

| | |
|---|---|
| `EditorWindow` | The window on the desktop: brings keys and mouse to the interface and to the game, puts pictures on the screen |
| `TitleRow` | On Windows the first row of the interface is the title. Elsewhere the system's own stays |
| `Shell` | The frame: title, menus, toolbar, status bar, where the panels are, the questions in front (`ShellQuestions.cpp`) |
| `Workspace` | What the panels share: the session, the actions, what one wants of another |
| `Actions` | Everything with a name, an icon and a key. Menus, buttons and the list of keys are made from it |
| `ViewportPanel` | The scene: picture, camera, picking, gizmo (`GizmoLook`), pills (`ViewportBars`), navigation gizmo, compass, and what the selected camera sees. Its upper and right edge and the corner between them are pulled to give it any size and shape (`Overlays.CameraPreviewWidth` and `CameraPreviewShape`); with Shift the corner keeps the shape, and a double click brings the usual one back, 16:9. The lines of cameras have the same shape (`ViewportOverlays::ShapeOfCameras`) |
| `OutlinerPanel`, `DetailsPanel`, `LightingPanel` | The tree, the values of what is selected, sun and sky |
| `SimpleLighting` | What the Lighting shows at first: the few settings that matter most. Advanced shows every value |
| `InterfaceDetails` | What Details shows of something on a game's screen, in place of most of its rows (`INTERFACE.md`) |
| `SoundPlayer` | The row in Details with which a sound is listened to (`AUDIO.md`) |
| `Modelling` | The Modelling Mode: its panel and its tools (`MODELLING.md`) |
| `PropertyRows` | A row for each field of any described type. Details, Lighting and materials are made of them |
| `PrefabParts` | The row in Details that says what something is a copy of, the list of what is different about it, and the menu Prefab (`PREFABS.md`) |
| `ScriptRows` | The scripts of an entity in Details, with the values each wants to be given (`LUA.md`) |
| `ParameterRows` | What an entity in Details tells the asset it plays: a row for each parameter of an Animator's graph (`ANIMATION.md`) or of a ParticleSource's effect (`PARTICLES.md`) |
| `ScriptEditorMenu` | The menu in which the user chooses the program that scripts are opened in |
| `CodeView` | A script's text to read, with coloured words and the places of mistakes, where a material shows its values |
| `SettingRows` | The same look for values that belong to no component: the settings of a tool |
| `Settings/` | Project Settings, a window over the panels (menu Edit): the game's name, start scene and steps, `InputPage`, `LayersPage`, audio, plugins, and the user's script editor. `ListRow` is a line of such a list |
| `BrowserPanel`, `LogPanels` | Content Browser; Output Log and History |
| `Pages` | The buttons at the left end of the status bar: what lies below the viewport |
| `Canvas`, `NodeCanvas` | Paper on which things lie: moving and zooming it, picking, dragging, copying, keys. The second one has nodes with sockets and wires. `CanvasLook` draws paper, wires and minimap |
| `ShaderEditor/` | The Shader Editor (`SHADERS.md`), on a `NodeCanvas` |
| `Animation/` | The page Animation (`ANIMATION.md`): Timeline, Animation Graph on a `NodeCanvas`, State Machine on a `Canvas`. `AnimationDesk` and `GraphDesk` are what they share, `CharacterPictures` draws the character for them |
| `GameInterface/` | The page Interface (`INTERFACE.md`), on a `Canvas`: the Canvases of a game. Not to be mixed up with `Interface`, which is Dear ImGui |
| `Effects/` | The page VFX (`PARTICLES.md`): an effect made of particles, how it plays, its time, its emitters as cards, and their values |
| `OwnPicture` | A picture a panel draws for itself with a renderer of its own, and the room that lights it |
| `Widgets`, `Icons`, `Theme` | Buttons, fields, pills and speech bubbles; icons as outlines; colours and fonts |
| `Interface`, `InterfaceRenderer` | Dear ImGui with these settings, and its picture through NVRHI |
| `WindowPainter` | Puts an interface into a window of the desktop, for `EditorWindow` and `ProjectsWindow` |
| `ItemBook` | Where everything is, by its name, for tests |

What the user has set for themself, among it where the panels and the window are, is in `Preferences`, in the file `Editor.json` of
the user's folder (`README.md`). It belongs to no project. An agent reads and changes it with `Preferences.Read` and `.Set`.

## The start

Everything that comes before the editor's window is in `Editor/Window/Start`. `RunWindow` in `Editor/Program.cpp` goes through it:

1. **`SplashScreen`** comes up, once: `LoadingScreen` sees to it that there is no other one for what is loaded later. It has a
   thread of its own and no graphics card. `SplashPicture` puts its picture together, `SplashMotion` says what is seen when,
   and how it goes.
2. The card is opened, and `WarmUp` has it draw a few small pictures that nobody sees, so that the shaders are ready.
3. Other programs can use the editor from here on.
4. Without a project, or with one that cannot be opened, **`ProjectsWindow`** shows the `ProjectsMenu`, behind the splash screen
   as long as that is there. What is chosen in it is a `ProjectWish`, and `Fulfil` does it.
5. The project is opened. `Session::FollowLoading` says how far that is. The splash screen shows it if the program was started
   with a project, and else the projects menu, at its lower edge.
6. `EditorWindow` comes up behind the splash screen or over the projects menu, which go once there is a picture in it. For a project
   that is opened after that it says what it is about to do, and stands still for as long as that takes.

With `--hidden` it is the same, and nothing is shown.

`ProjectsMenu` draws itself into any window of Dear ImGui and does nothing itself. In the editor it is a popup of the `Shell`
(Projects, New Project). Its measures are points of a window of 1280 x 736 and are scaled with it. What it says about a
project comes from its files without opening it (`ProjectFacts`), and its picture is drawn when the project is closed
(`KeepPicture`), into `Projects` in the user's folder. The program's own pictures and the starters are in `editor/Resources`,
which the build copies beside the program.

A new starter: a folder in `editor/Resources/Starters` with a `Scenes/Main.scene`, a value of `ProjectStart`, and a line in
`s_Starters` of `ProjectsMenu.cpp`.

## Pages

General (Content Browser, Output Log, History), the Shader Editor, Animation, Interface and VFX share one dock below the viewport, so
it stays as high as the user made it whichever page is shown. The panels of the other pages are left out, and each page comes back with the
panel in front that was seen last. A panel that the user has put elsewhere belongs to no page and stays. `Show` turns to the
page of a panel by itself, and so does whoever waits on a page's button while dragging something. In a layout from when each page had a dock of its own, `Pages::ShareOneDock` moves them into that of
General; one from before there were pages gets the new panels added.

A new page: a `WindowPage` (`Preferences.h`), a line in `s_Pages`, its panels in `PageOf`, and a place in
`Shell::DefaultLayout`. `Pages::MakePlaces` gives it one in layouts that are older than it.

**Every page begins empty and ready to be worked on** (decision 207), so a new one does too, and gets its test in
`tests/Editor/TestBlankPages.cpp`. Where nothing is open it shows its canvas with dots, its tools and its menu under the right
mouse button, never a note with a button "New …". What is worked on is a draft without a file; the first change makes the file and
belongs to the same step of the history. `GraphDesk::CommitDraft` is the pattern, and `CanBegin` is asked before a file is made.

## When it draws

Not all the time: at rest it takes about 1 % of one core. After the last thing that happened (a key, the mouse, somebody's
command) it draws on for a second, because hints appear and names fade; then twice a second, for what nobody announces. While a
game is played or the view flies it draws every picture. Whoever draws something that moves calls `Workspace::StayAwake`, or
`DrawAgainIn` where fewer pictures do: the colour that travels around what is selected needs thirty a second, and only while
the window is the one in use (`Frame.IsWatched`). In tests it stands still.

A panel that shows an asset in every picture has to hold it (`std::shared_ptr`). The database forgets what nobody holds and
reads the file again for whoever asks next. `CountedAssets` in the tests counts that.

While the user moves or resizes the window the system holds the program up. `TitleRow` and the refresh callback then call
`EditorWindow::Round`, so the game and those who ask through the automation interface go on.

## Sizes and colours

All sizes are written in points and go through `Pixels()`: 1 on a screen with 96 dots an inch, larger by the system's scale and by
the user's (Ctrl and plus or minus). Colours are in `s_Colors`. They are the screen's own numbers, so the window's pictures are
not sRGB ones: see-through greys look as they were meant only if they are mixed that way.

On a canvas that is zoomed, `Zoomed` makes all of that larger while it lives, so the same widgets are used there. What opens
above it, like menus and hints, is `Unzoomed`.

## The sun in the viewport

An `Atmosphere` has an icon there, also without a `Transform`: then it stands three metres above the origin. `SunHandle` says
what the gizmo does with it. Moving moves the icon and nothing else. Turning turns the sun (`WithSunAt`: the time of day and
north change), and scaling is the sun's size. The icon stays as it is. A `DirectionalLight` turns as everything does, and its
scale is how soft its shadows are.

## Binding a control by pressing it

`Shell::SendToGame` hands what was pressed to the page Input as well as to the game. While the question "Press a Key or a Button" is
open, the first event that is meant is bound: not the mouse moving, not a stick that is nearly at rest, and not Esc, which
closes it. Those can be chosen from the list. The question is a popup, and while one is open no key runs an action of the editor. It
keeps the window awake, because nothing says when a gamepad is touched.

## How to add

- **An action**: an `ActionId`, an entry in `Shell::AddActions` and a line in a menu. `Can` says when it is possible.
- **A panel**: a `Panel`, a `PanelId`, its name and icon in `s_PanelTexts`, and a place in `Shell::DefaultLayout`.
- **Something with nodes**: a panel that is a `NodeCanvas`. It says which nodes and wires there are (`Gather`), draws one node
  and does what the canvas asks for (`Join`, `Separate`, `Remove`, `Commit`). `GraphPanel` is the pattern.
- **Something else on paper**: a panel that is a `Canvas`. What is there and where, what a drag of it does (`MoveBy`) and what
  is drawn below it (`DrawGround`) are its own; zooming, picking, copying and keys are the canvas'. What only it can do with the mouse,
  like pulling at a corner, begins as `Act::Own` and goes on in `Pull`. `InterfaceCanvas.cpp` is the pattern.
- **A project setting**: a row of its page in `ProjectSettingsWindow`. The page Audio has its rows by itself, from the description.
- **A component**: nothing. Its section in Details follows from its description. `ComponentSections` has what a few of them get
  besides.
- **A tool that makes shapes**: `MODELLING.md`.
- **A change**: `workspace.Run("Some.Command", …)`. It tells the user what went wrong. A value that is dragged gets
  `workspace.DragKey()` as its `MergeKey`, so that the whole drag is one step.

## Tests

- `WindowFixture` is the whole interface with a mouse and a keyboard that a test moves: `Click("Outliner/Crate")`,
  `Press(ImGuiMod_Ctrl | ImGuiKey_S)`. It needs neither a window nor a card, and has a clipboard of its own, for the other
  one belongs to whoever works on the computer. `UnitTests`, suites `Window`, `ModellingMode`, `ShaderEditor`, `Timeline`,
  `BlankPages`, `GraphPanels`, `StatesPanel`, `ScriptPanels`, `ProjectSettings`, `PrefabWindow`, `InterfacePage`, `InterfaceSheets` and
  `InterfaceLooks`.
- `RenderTests`, suite `Interface`, draws it into a texture and compares; suite `EditorWindow` makes the real window, which is
  never shown, and starts the whole program with `--hidden`.
- The start: `UnitTests`, suite `Start`, for the splash screen and for the menu with a made-up mouse; `RenderTests`, suite
  `StartScreens`, for how both look and for the menu's real window.
- The editor without an option opens its window. No test may start it like that.

## Limits

- The user has one viewport. Panels can be moved, put beside others and closed, but not dragged out of the window.
- Assets have an icon of their kind, not yet a small picture of themselves.
- The questions for files and folders are the system's on Windows. Elsewhere paths are typed or files dropped onto the window,
  and the title is the system's. **Neither Linux nor macOS has been built with the window.**
- Hidden windows and one on a desktop that is not shown were tried by programs. Moving, snapping and flying with a real mouse is
  for the user to try.
