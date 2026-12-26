# The interface of a game

Menus, health bars, texts: what lies on the screen and not in the world. (The editor's own window is another matter:
`WINDOW.md`.) It is made of ordinary entities with five components, so scenes, prefabs, undo, commands, scripts and plugins
work for it as they do for everything else.

| Component | |
|---|---|
| `Screen` | A sheet over the picture. Everything lies on one. It says how large it is made: 1920 by 1080 unless told otherwise |
| `Box` | A rectangle on a Screen or in another Box: where it lies, how large it is, whether it is shown |
| `Picture` | Fills its Box with a texture, a frame of one, or a plain area with round corners, a border, a gradient, a shadow |
| `Label` | Writes a text into its Box |
| `Button` | Makes its Box something to be clicked, or chosen with keys and a gamepad |
| `Stack` | Puts the Boxes in it side by side or one below the other |

`Render.Screenshot` with `Interface` shows it as the player would see it.

## Where things are

- **Units.** A Screen of 1920 by 1080 is 1920 units wide on every display. On a larger one all of it grows, text included, and
  a line breaks at the same word everywhere. If the display has another shape there is more room on two sides, never less.
  `HasWholeSteps` is for pixel art: a unit is always 1, 2, 3 or more pixels.
- **Anchors.** A Box holds on to one of nine places of what is around it, or is stretched along it: `TopLeft`, `Bottom`,
  `RightEdge`, `Everything`. `Position` is counted from there, so what is anchored to the lower right corner is there on every
  display. Where it is stretched `Left`, `Top`, `Right` and `Bottom` say how much is kept free.
- **Stacks** decide where what is in them lies, in the order of the Outliner. `Grow` shares out what is left over. With
  `PerLine` it is a grid.
- **`Fits`** makes a Box as large as its text or its Stack.
- **Order.** What comes later in the Outliner lies on top. Of several Screens the higher `Layer` does.

## The Interface page

The tab **Interface** below the viewport (`Shift+F4`) shows every Screen of the scene side by side on a sheet of paper, as the
game shows them, with what its camera sees behind them. Drag with the right button to move the paper, turn the wheel to zoom.

| | |
|---|---|
| `V` | Select. A click takes the outer one, a double click what is in it, `Ctrl` what is on top |
| `S` | A Screen: a click asks for its size, a drag gives it one |
| `R` `P` `T` `B` | Panel, Picture, Text, Button: click where it goes, or drag to give it a size. It belongs to what it is drawn on, with `Ctrl` to the Screen itself, and holds on to the nearest edges. In a row a line shows where it goes. Bars, rows, columns and empty Boxes have no key |
| Drag | Moves it. It stops in line with others (the magnet, or `Ctrl` for the other way round). Dropped on another Box it belongs to that one; `Space` keeps it where it belongs |
| In a row or a column | A line shows between which two it goes |
| Handles | Its size. `Shift` keeps the shape, `Alt` pulls both sides. Beside a corner it is turned; a click there takes what lies there |
| `Alt`+drag, `Ctrl+D` | A copy |
| `Ctrl+C` `X` `V` | Pasted beside what is selected, or, with **Paste** in the menu, where one clicked |
| `G` | It hangs on the mouse until a click |
| `Alt` held | How far it is from the edges, or from what the mouse is over |
| Arrow keys | One unit, ten with `Shift`. In a row they change its place, in a grid also from line to line |
| `[` `]` | Behind or before its neighbours, with `Shift` all of them |
| `Ctrl+G` | A Box around what is selected. **Put Into** in the menu makes a row, a column or a panel around it |
| `Enter`, `Shift+Enter`, `Tab` | What is in it, what it lies in, its neighbour |
| Double click on a text or a button | Its words. `Enter` ends, `Shift+Enter` begins a line, `Esc` takes it back |
| `Esc` | Takes back what is being dragged, puts the tool away, selects nothing: one after the other |
| From the Content Browser | A texture becomes a Picture, a font goes to the text it is dropped on, a prefab with a Box becomes a copy, and one that is a Screen stands beside the others. Wait on the button "Interface" at the bottom while dragging, and this page comes to the front |

At the right are its numbers, what puts several in line, and the sixteen anchors. A click on one changes what it holds on to and
leaves it where it is; `Shift` puts it there. `Esc` brings back a number that is being pulled, with all that followed from it.
What lies on several Screens is moved together and stays on them.

**As Designed** in the header shows the Screens in other shapes: what a phone or a wide display would make of them. One can go on
working in that view. On a narrow page the header has no room for all of this: the tools without a key are then behind the three
dots, everything else is in **View**, and there are no numbers.

What is not shown yet (`IsShown`) appears for as long as it or something in it is selected. While a game is played the page shows
that game and changes nothing.

## Scripts

```lua
function Hud:Update()
	self.Health.Picture.Part = Shared.Health / 100
	self.Words.Label.Text = Shared.Coins .. " coins"
end

function Menu:OnClick(button)
	if button.Name == "Leave" then Game.Quit() end
end
```

The components are changed like all others. `OnClick` comes to the scripts of the button and of all that it lies in, so one
script on the Screen hears of a whole menu. The table `Interface` (`LUA_API.md`) has what cannot be read off a component: what is
where, for a slider or something that is dragged, and `FromWorld` for a name over somebody's head.

- **Who clicks a button does not shoot.** Neither the click nor the wheel reaches the game's actions while the mouse is over a
  Button or a Box that `BlocksPointer`.
- **A Screen that `IsMenu`** takes the mouse and the keys that choose, for as long as it is shown. Arrows, D-pad and stick go
  from button to button by where those lie; `Enter`, `Space` and the lower button of a gamepad press. All else reaches the game,
  or nobody could close the menu with `Esc`.
- Show and hide a menu with `Screen.IsShown`. The game goes on behind it: what is to stand still has to ask.

## Commands

| | |
|---|---|
| `Interface.Create` | A Screen, Panel, Picture, Text, Button, Bar, Row, Column or Box with everything it needs. Without a `Parent` it goes on the Screen there is, or on a new one |
| `Interface.Read` | What is where on a display of any size, in pixels: the way to check a layout without a picture |
| `Interface.Place` | Where Boxes are to be and how large, whatever they hold on to |
| `Interface.Anchor`, `.Align`, `.Wrap` | As on the page |
| `Play.Click` | Clicks a button of the game that is played, or says why nobody could |

Everything else is `Component.Set`, `Entity.Reparent` and so on.

## Fonts

TrueType files (`.ttf`, and `.otf` with outlines of that kind) are assets. Without one a Label is written in Inter, which the
engine brings in two weights. Letters are worked out from their outlines at the size in which they are seen, and joined in pairs
as the font says (`kern`, `GPOS`). Not there: writing from right to left, letters that change their shape by their neighbours
(Arabic, Devanagari), and coloured signs.

## In code

| | Where | |
|---|---|---|
| `InterfaceComponents` | `Engine/Interface` | The components and their descriptions |
| `Font`, `GlyphPicture`, `TextLines` | the same | Reads TrueType, draws one letter, breaks a text into lines |
| `InterfaceLayout` | the same | `LayOut`: where everything lies on a display of some size. It keeps nothing. Drawing, clicking, the commands and the page all ask this |
| `InterfacePlay` | the same | Which button is chosen, held or was clicked while a game is played |
| `InterfacePainter`, `GlyphStore` | `Engine/Render` | Draw a layout, after everything else and in the display's own colours |
| `InterfaceMap` | `Editor/GameInterface` | All Screens of a scene as the editor sees them, and back: which values put a Box somewhere |
| `BoxTools` | the same | What a click takes, what a handle does, lines, places in a row. No window |
| `InterfacePanel` | `Editor/Window/GameInterface` | The page: header, mouse, looks and side in a file each |
| `InterfacePictures` | the same | The picture of all Screens on the paper |

**How it is drawn.** A layout becomes one list of areas and letters, in the order in which they lie over each other, and is one draw
call. The pixel shader works out how much of a pixel each of them covers, so edges, round corners, borders, shadows and what a
Box clips are smooth at every size and angle. Each letter is drawn once on the processor, from its outline and at the very size
in which it is seen, and kept in a texture for as long as it is used. Colours are mixed as the display has them, after exposure and
glow, so half of white over black is the grey that drawing programs show (178).

Tests: `Fonts`, `InterfaceLayout`, `InterfacePlay`, `InterfaceCommands`, `BoxTools`, `InterfacePage` (the page with a mouse and
keys), and with a graphics card `InterfacePictures` and the page's pictures in `Interface`.

## Speed

Release, 1920 x 1080, on 24 December 2026, on a GeForce RTX 5070 and a Ryzen 7 7800X3D. The first two lines are from
`TestStarter RenderTests --test-case="How long an interface takes" --no-skip`, the others from `UnitTests` with
`--test-case="How long*takes" --no-skip`:

| | Processor | Card |
|---|---|---|
| Ten panels with a border, a shadow and a text | up to 0.05 ms | 0.02 ms |
| 510 of them | 0.33 ms | 0.35 ms |
| To lay out 550 Boxes with texts, which is part of that | 0.17 ms | |
| To break a text of 86 letters into lines, once | 0.013 ms | |
| To draw a letter from its outline, once: 16, 48, 200 pixels high | 0.002, 0.005, 0.04 ms | |
| The same with a line around it | 0.006, 0.02, 0.3 ms | |

A text that grows or shrinks smoothly is a new size in every picture, so all its letters are drawn anew. For something that pulses,
that is a matter of a few letters.

## Limits

- No lists that scroll, no fields to type into, no sliders ready made. A slider is a Box, a Picture and `Interface.FromPixels`.
- One text has one font, one size and one colour.
- An interface in the world, such as a sign that can be clicked, does not exist.
