# The interface of a game

Menus, health bars, texts: what lies on the screen and not in the world. (The editor's own window is another matter:
`WINDOW.md`.) It is made of ordinary entities with these components, so scenes, prefabs, undo, commands, scripts and plugins
work for it as they do for everything else.

| Component | |
|---|---|
| `Canvas` | A sheet over the picture. Everything lies on one. It says how large it is made: 1920 by 1080 unless told otherwise, what it is for (`Purpose`), and which `Color` fills the whole picture behind what is on it |
| `Box` | A rectangle on a Canvas or in another Box: where it lies, how large it is, whether it is shown |
| `Picture` | Fills its Box with a texture, a frame of one, or a plain area with round corners and a gradient. Around and in it: a stroke inside, across or outside the edge, a shadow or a glow, an inner shadow. Without `IsFilled` its middle is seen through |
| `Label` | Writes a text into its Box |
| `Button` | Makes its Box something to be clicked, or chosen with keys and a gamepad |
| `Stack` | Puts the Boxes in it side by side or one below the other |
| `CanvasFolder` | Keeps Canvases together while they are made. The game takes no notice of it |

`Render.Screenshot` with `Interface` shows it as the player would see it.

## Where things are

- **Units.** A Canvas of 1920 by 1080 is 1920 units wide on every display. On a larger one all of it grows, text included, and
  a line breaks at the same word everywhere. If the display has another shape there is more room on two sides, never less.
  `HasWholeSteps` is for pixel art: a unit is always 1, 2, 3 or more pixels.
- **Anchors.** A Box holds on to one of nine places of what is around it, or is stretched along it: `TopLeft`, `Bottom`,
  `RightEdge`, `Everything`. `Position` is counted from there, so what is anchored to the lower right corner is there on every
  display. Where it is stretched `Left`, `Top`, `Right` and `Bottom` say how much is kept free.
- **Stacks** decide where what is in them lies, in the order of the Outliner. `Grow` shares out what is left over. With
  `PerLine` it is a grid.
- **`Fits`** makes a Box as large as its text or its Stack.
- **Order.** What comes later in the Outliner lies on top. Of several Canvases the higher `Layer` does.

## The Interface page

The tab **Interface** below the viewport (`Shift+F4`) shows every Canvas of the scene on endless paper, as the game shows them. Drag
with the right button to move the paper, turn the wheel to zoom. In a scene without a Canvas it is empty paper: a click with the right
button has **New Canvas**, and so has the bar.

- **At the left** is an outliner of its own, for Canvases, folders and what lies on them, as long as the page has room for it. The
  Outliner of the world leaves those out, and has a line at its end that leads here.
- **In the lower middle** is the bar with the tools. Tools that are alike share a button: the arrow beside it has the others, and it
  shows the one that was used last. After them comes the magnet, which turns all snapping on and off. The arrow beside it says at
  what one stops: other items, the edges and the middle of the Canvas, a grid of 4 to 32 units. The grid counts where nothing else
  is near. On a narrow page there is one button for all tools, and the magnet is in its menu.
- **At the upper left of a Canvas**, before its name, is a camera. It shows behind this Canvas what the game's camera sees; without
  it, it is dark there. The scene does not keep that. A Canvas that is seen very small has no such button.
- **In Details**, at the right of the window, is what is selected: where it is, how large, what it holds on to and how it looks.
- **At the upper right** are the shape in which the Canvases are shown, how large they are seen, and a menu that frames them and shows
  the small map.

| | |
|---|---|
| `V` | Select. A click takes the outer one, a double click what is in it, `Ctrl` what is on top |
| `S` | A Canvas: a click asks for its size, a drag gives it one. It lies where it is drawn |
| A Canvas | Moved by its title, or by its ground once it is selected; pulled larger at its corners. It keeps the place it is given, also in the scene file. `Ctrl+D` or `Alt`+drag copies it with all that is on it |
| Folders | `Ctrl+G` on Canvases puts them into one, and so do their menu and the outliner. A folder has a name and a colour, and moves all that is in it by its label. **Take Apart** leaves the Canvases where they are |
| `L` | A link: drag from a button, or from a Canvas, to the Canvas that it opens. Without the tool, pull the dot beside what is selected. Dropped on empty paper it makes a Canvas there |
| The arrow of a link | A click on it asks what the player clicks for that: a button there is, a new one, or anything else on the Canvas. It also says whether the other Canvas comes in its place or on top. To lead a button to another Canvas, pull a new link from it: it takes the place of the old one. `Del` removes a link |
| `R` `P` `T` `B` | Panel, Picture, Text, Button: click where it goes, or drag to give it a size. It belongs to what it is drawn on, with `Ctrl` to the Canvas itself, and holds on to the nearest edges. In a row a line shows where it goes. Bars, rows, columns and empty Boxes have no key |
| Drag | Moves it. It stops at what the menu beside the magnet says (`Ctrl` turns that round). Dropped on another Box it belongs to that one; `Space` keeps it where it belongs |
| In a row or a column | A line shows between which two it goes |
| Handles | Its size. `Shift` keeps the shape, `Alt` pulls both sides. Beside a corner it is turned; a click there takes what lies there |
| `Alt`+drag, `Ctrl+D` | A copy |
| `Ctrl+C` `X` `V` | Pasted beside what is selected, or, with **Paste** in the menu, where one clicked |
| `G` | It hangs on the mouse until a click |
| `Alt` held | How far it is from the edges, or from what the mouse is over |
| Arrow keys | One unit, ten with `Shift`. In a row they change its place, in a grid also from line to line |
| `[` `]` | Behind or before its neighbours, with `Shift` all of them |
| `Ctrl+G` | A Box around what is selected, or a folder around Canvases. **Put Into** in the menu makes a row, a column or a panel around it |
| `F2` | Its name. A double click on the title of a Canvas or the label of a folder does the same |
| `Enter`, `Shift+Enter`, `Tab` | What is in it, what it lies in, its neighbour |
| Double click on a text or a button | Its words. `Enter` ends, `Shift+Enter` begins a line, `Esc` takes it back |
| `Esc` | Takes back what is being dragged, puts the tool away, selects nothing: one after the other |
| From the Content Browser | A texture becomes a Picture, a font goes to the text it is dropped on, a prefab with a Box becomes a copy, and one that is a Canvas stands beside the others. Wait on the button "Interface" at the bottom while dragging, and this page comes to the front |

**Details.** X, Y, W and H have the colours that they have everywhere in the page. *Anchor Point* is what it holds on to: a click on
one of the sixteen changes that and leaves it where it is, `Shift` puts it there. What stands in a row
or a column holds on to nothing, and does not have that part. *Auto Layout* makes a row or a column of it.
*Fill*, *Stroke* and *Effects* are added with a plus and taken away with a minus; what one of them needs, such as a `Picture`, comes
with it. Of a text they colour the letters, and *Background* is the area behind them. A colour can be chosen, typed as six digits,
and made to be seen through. What is typed or pulled goes to all that is selected. `Esc` brings back a number that is being
pulled, with all that followed from it. After that the keys belong to the page again, so that the arrow keys move what is selected.

Of a Canvas, *Fill* is the colour behind everything on it, over the whole picture on a display of any shape. A new Canvas has none;
the first colour that is chosen is seen at once. *Used For* says what the Canvas is for, and with that when it is shown and what it
covers:

| Used For | Shown when the game begins | A menu | Layer |
|---|---|---|---|
| Settings Menu | | yes | 50 |
| Start Screen | yes | yes | 40 |
| Main Menu | yes, unless there is a Start Screen | yes | 30 |
| Game Over | | yes | 30 |
| Pause Menu | | yes | 20 |
| Inventory, Dialogue | | yes | 10 |
| Heads-Up Display | yes | | 0 |
| Custom | the rows below say it | | |

One that a link opens waits for that link, but nothing waits for what comes after it: a Pause Menu that leads back to the Main Menu
does not hide that at the beginning.

Below that are the values that the design has no place for, such as the `Pivot` of a Box and the colours of a Button, under the names
of their components. The search and the filter "Only what was changed" list all values by their names instead, those of the design
too, with the arrow that takes back a change. X and Y are counted from the upper left corner of what something lies in; the
`Position` that the search finds is counted from its Anchor Point.

**Screen Shape** at the upper right shows the Canvases in other shapes: what a phone or a wide display would make of them. One can go
on working in that view.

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
script on the Canvas hears of a whole menu. The table `Interface` (`LUA_API.md`) has what cannot be read off a component: what is
where, for a slider or something that is dragged, and `FromWorld` for a name over somebody's head.

- **Who clicks a button does not shoot.** Neither the click nor the wheel reaches the game's actions while the mouse is over a
  Button or a Box that `BlocksPointer`.
- **A Canvas that `IsMenu`** takes the mouse and the keys that choose, for as long as it is shown. Arrows, D-pad and stick go
  from button to button by where those lie; `Enter`, `Space` and the lower button of a gamepad press. All else reaches the game,
  `Esc` too, unless it closes a menu that a link has opened or a Pause Menu.
- **Links need no script.** `Canvas.Links` says what is clicked, which Canvas opens and whether in its place or on top. `Esc` and
  the right button of a gamepad go back, as long as what was opened is a menu, and the button that had led there is chosen again.
  Scripts hear of the click as well.
- Show and hide a menu with `Canvas.IsShown`. The game goes on behind it, unless it is a Pause Menu.
- **A Pause Menu needs no script.** `Esc` or the menu button of a gamepad opens the first Canvas with the `Purpose`
  `PauseMenu` on top of all others, if no menu is open, and closes it again; the game's actions hear nothing of that. What it
  has opened by a link goes back to it first, and a link to a `HeadsUpDisplay`, or to whatever else was shown, leads back to the
  game. Until then the game stands still, and of all scripts only those on the menu that is shown go on (`LUA.md`, "A step").
  Sounds that are heard already play on. It is the same if a script shows it, or if it is shown when the game begins.

## Commands

| | |
|---|---|
| `Interface.Create` | A Canvas, Folder, Panel, Picture, Text, Button, Bar, Row, Column or Box with everything it needs. Without a `Parent` it goes on the Canvas there is, or on a new one |
| `Interface.Read` | What is where on a display of any size, in pixels: the way to check a layout without a picture |
| `Interface.Place` | Where Boxes are to be and how large, whatever they hold on to. Of a Canvas: where it lies on the paper |
| `Interface.Use` | What a Canvas is for, with all that the table above says of it. It answers what became of each Canvas |
| `Interface.Link`, `.Unlink` | Which Canvas opens, by what, and how: a new link, a changed one, or one less |
| `Interface.Anchor`, `.Align`, `.Wrap` | As on the page. `Wrap` with the kind `Folder` keeps Canvases together |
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
| `InterfacePlay` | the same | Which button is chosen, held or was clicked while a game is played, which menus that opened, and the pause |
| `InterfacePainter`, `GlyphStore` | `Engine/Render` | Draw a layout, after everything else and in the display's own colours |
| `InterfaceMap` | `Editor/GameInterface` | All Canvases of a scene as the editor sees them, and back: which values put a Box somewhere |
| `CanvasPaper` | the same | Which entities belong to an interface, and where its Canvases lie on the paper |
| `CanvasLinks` | the same | What is known about links without a window: what a click on something means, what a Canvas waits for |
| `BoxTools` | the same | What a click takes, what a handle does, lines, places in a row. No window |
| `InterfacePanel` | `Editor/Window/GameInterface` | The page, in a file each: `…Canvas` the mouse and the keys, `…Sheets` whole Canvases and folders, `…Links` the arrows, `…Look` what is drawn, `…Bar` the tools |
| `InterfaceDetails` | the same | What Details shows of it: numbers and anchors, in `InterfaceStyle.cpp` fill, stroke, effects and text, and in `InterfaceDetailsLinks.cpp` what a click opens |
| `OutlinerPanel` | `Editor/Window` | Both outliners: that of the world and that of the page |
| `InterfacePictures` | the same | The picture of all Canvases on the paper |

**How it is drawn.** A layout becomes one list of areas and letters, in the order in which they lie over each other, and is one draw
call. The pixel shader works out how much of a pixel each of them covers, so edges, round corners, borders, shadows and what a
Box clips are smooth at every size and angle. Each letter is drawn once on the processor, from its outline and at the very size
in which it is seen, and kept in a texture for as long as it is used. Colours are mixed as the display has them, after exposure and
glow, so half of white over black is the grey that drawing programs show (178).

**A section of the design in Details** is a method in `InterfaceStyle.cpp` that draws with `Rows` and says with `NumberOf`,
`ChoiceOf` or `DrawPaint` which field of which component it means. Several that are selected, `Esc` and the history come with those.
A field that is in the design is also named in `InterfaceDetails::FieldsOf`; any other gets a row below it by itself.

Tests: `Fonts`, `InterfaceLayout`, `InterfacePlay`, `InterfaceCommands`, `CanvasPaper`, `BoxTools`, `InterfacePage`, `InterfaceSheets`,
`InterfaceLinks` and `InterfaceLooks` (the page with a mouse and keys), and with a graphics card `InterfacePictures` and the page's pictures in `Interface`.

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
- The game is seen behind Canvases of three different sizes at once; those of a fourth have a plain ground.
- One fill, one stroke, one shadow and one inner shadow for each Box. For more, lay Boxes over each other. No blur of what is behind.
- A Canvas called `Screen` is one from before 25 December 2026. Scenes, prefabs and scripts that say so still work, and are saved with
  the new name.
- An interface in the world, such as a sign that can be clicked, does not exist.
