# Scripts

What happens in a game is said by scripts in Lua 5.4. This page tells how they work; [LUA_API.md](LUA_API.md) lists all that
they can call and is made from the bindings. Lua and sol2 stay inside `Engine/Script`, and nothing of them is in its headers.

```lua
-- Scripts/Coin.lua
local Coin = {}
Coin.Values = {
	{"Points", 1, Min = 0, Whole = true, Note = "What it is worth"},
	{"Taken", Kind = "Sound"},
}

function Coin:Update(seconds)
	local transform = self.Entity.Transform
	transform.Rotation = Rotation.Degrees(0, 90 * seconds, 0) * transform.Rotation
end

function Coin:OnTouch(touch)
	if touch.Other and touch.Other.Name == "Player" then
		Shared.Score = (Shared.Score or 0) + self.Points
		if self.Taken then Sound.PlayAt(self.Taken, self.Entity.WorldPosition) end
		self.Entity:Destroy()
	end
end

return Coin
```

`tests/Projects/Lanterns` is a small game that is made of nothing else, `tests/Projects/Features` uses everything there is.

## Parts

| | Where | |
|---|---|---|
| `Scripts`, `Script` | `Script/Script.h` | The component: which scripts an entity has and what they were given. The asset: a `.lua` file |
| `ScriptWorld` | `Script/ScriptWorld.h` | All scripts of one game. The simulation knows only this |
| `ScriptGame` | `Script/ScriptGame.h` | What is behind it: which entity has which script, callbacks, timers, reloading, other scenes |
| `ScriptState` | `Script/ScriptState.h` | One Lua: its limits, its mistakes with their places, `require` |
| `ScriptClass`, `ScriptForm` | `Script/` | What a script's table says it wants to be given, and that as a described type, for Details |
| `ScriptApi`, `ScriptBind` | `Script/` | What scripts can call. A function is bound and described in one place, `ApiOf….cpp` |
| `ScriptBook` | `Script/ScriptBook.h` | Reads scripts without a game: their values, callbacks and mistakes |
| `ApiText` | `Editor/Script/ApiText.h` | The reference, and the annotations for text editors, made from the bindings |

**To add something scripts can call**: one `api.Function` in the `ApiOf….cpp` it belongs to, with a note that says what cannot
be guessed. Types and checks are read off the C++ function. Then use it in `tests/Projects/Features` (a test names what is
missing) and copy the new `LUA_API.md` from `tests/Output`. **A component needs nothing**: scripts read and change all fields
of its description, also those of a plugin's.

## Writing one

- **A file returns a table**, and what is in that every entity with the script can do. `self` is the table of one entity: what
  the script remembers goes in there. `self.Entity` is the entity.
- **`Values`** are what can be set for each entity: in Details, by `Script.SetValues`, or as the second argument of
  `AddScript`. Each is there as `self.Name` before `Create` runs. The start value says what it is: a number, true or false, a
  text, a vector, a colour, a rotation or an asset. `Whole = true` makes a number a whole one, `Choices` a text one of a few,
  and `Kind = "Entity"` or a kind of asset names what has no start value and may be `nil`. Numbers without `Whole` are always
  floating, so `5` prints as `5.0`. A scene keeps only what differs from the script, so another start value in the script
  counts for all that did not set their own.
- **What the engine calls** is in the table `Script` of the reference. A name that is nearly one of them is told as a hint.
- **Components** are there by their names and are the things themselves: `self.Entity.Body.Velocity = Vec3(0, 5, 0)`. Fields
  that only fit together are changed together: `joint:Change{ Least = 10, Most = 20 }`.
- **Vectors, colours and rotations are like numbers**: never changed, only replaced. So `transform.Position.y = 3` is an
  error that says how it is done: `transform.Position = transform.Position:With{ y = 3 }`. Angles are in degrees.
- **Assets** may be named by their path wherever one is wanted. A script that keeps a path finds the file no more when it is
  renamed; a value of the script holds the asset's id and does.
- **Time**: `self:After(2, self.Explode)`, `self:Every(0.5, self.Shoot)`, or a function that waits in its middle:

  ```lua
  self:Run(function()
  	self.Entity.Joint.Target = 90
  	WaitUntil(function() return self.Entity.Joint.Travel > 85 end)
  	Wait(3)
  	self.Entity.Joint.Target = 0
  end)
  ```

  They end with their entity, so nothing has to be stopped by hand.
- **Other scripts**: `World.Find("Door"):Script("Door"):Open()` is the other one's `self`. What all know together goes into
  `Shared`, which also stays when another scene begins. `require "Scripts/Tools"` gives what another file returns.
- A misspelt name is an error and not `nil`: globals, fields of components and functions are all checked, and most messages
  say what was probably meant. Only `self`, `Shared` and tables of your own take any name.

Some things for which people look elsewhere:

| For | Write |
|---|---|
| A figure that walks and jumps | `Character.Velocity` in `FixedUpdate`; `tests/Projects/Lanterns/Scripts/Player.lua` |
| A shot or a kick | `body:Push(direction * speed * body.Mass)` |
| Footsteps | `OnEvent` with `event.Name == "Step"`, then `Sound.PlayAt` |
| A door that opens | `Joint.Target`, with the Joint's `Motor` at `Target` |
| What a character plays | `Animator.Playing`, or with an Animation Graph `animator:Set("Speed", 3)` and `animator:Fire("Jump")` |
| The time of day | `World.With("Atmosphere")[1].Atmosphere.Time = 20` |
| Another one of something | `World.Spawn(self.Shot, place, rotation)`, where `Shot` is a value of the kind `Prefab` (`PREFABS.md`) |
| Another level | `World.Load("Scenes/Level2.scene")` |
| Points and health on the screen | `self.Words.Label.Text = "3 of 5"`, `self.Bar.Picture.Part = 0.6` (`INTERFACE.md`) |
| A menu that comes with Esc | A Canvas with the `Purpose` `PauseMenu` (`INTERFACE.md`), and `OnClick` in a script on it |
| A name over somebody's head | `Interface.FromWorld`; `tests/Projects/Features/Scripts/Screens.lua` |

## A step

A game goes on in steps of the same length, 1/60 s unless the project says otherwise, and nothing asks a clock. So both
callbacks come once in each step; what differs is what lies between them.

| Order | What happens | What scripts see |
|---|---|---|
| 1 | Clock | |
| 2 | Changed files are taken over; new scripts get `Create`, in the order of the outliner. `FixedUpdate` | Input of this step. Everything stands as the last step left it |
| 3 | Animation, sprites, physics | What `FixedUpdate` has set moves now: a push, a character's velocity, a joint's motor |
| 4 | `OnJointBreak`, `OnTouch`, `OnTouchEnd`, `OnEvent`, `OnClick` | Of this very step. What was clicked since the last one: `Button:WasClicked` says it from 2 on |
| 5 | Timers and what waits, then `Update` | Where everything has come to |
| 6 | What was destroyed gets `Destroy` and goes. If another scene was asked for, it begins | |
| 7 | Sound | What was played in 2 to 6 begins now. It is heard from where the camera is by now |

- **`FixedUpdate` is for steering, `Update` for looking**: a camera that follows, or a score. What `Update` moves is seen by
  the physics in the next step. The two names are kept because everybody knows them; that `Update` could run more often than
  the game's steps would make a game depend on the screen, and two runs would differ (67).
- **`Create` runs when all values and all scripts of the scene are there**, so one can find another. What a script makes
  while the game runs gets its `Create` at once, and its first `FixedUpdate` or `Update` with the next half of a step.
- **Destroying** takes effect at the end of the half: until then the entity is there for all others, but `IsAlive` says false.
- Systems of plugins come where they say (`After = "FixedUpdate"`).
- **While a Pause Menu is open** clicks come to all scripts, and everything else, timers as well, only to those on the menu that
  is shown. For the others no time passes: `Game.Seconds` and `Game.Step` stand still, a timer has to wait as long afterwards as
  it had before, and that a key was let go meanwhile is told then. 1 and 3 are left out, and so are the systems of plugins.
  `Game.IsPaused()` asks.

## When something is wrong

- **A mistake stops that one script** of that one entity; everything else plays on. The log says file, line and how it came
  there; `Script.Problems` lists it for agents, and a double click on the line in the Output Log opens the file there. A
  thousand entities with the same mistake are one message with a count.
- **What does not end is stopped** after 100 million steps of Lua in one call, about half a second. What happens inside Lua's
  own functions counts as well (`table.move`, a pattern, a coroutine), and so do calls into the engine. If all of that is slow,
  10 seconds are the end.
- **There is a most of everything**: all scripts of a game together may hold 512 MB, 250,000 entities and a million waiting
  functions. A text given to the engine has at most 1 MB, and what a value or an answer consists of 64 MB. Of what scripts write
  into the log, the first 16 KB of a line are kept.
- For what the engine puts into Lua itself there are 64 MB more, so a script that takes everything is stopped and does not take
  the program along. Should Lua ever give up as a whole, no script runs any more, the log says so, and the program goes on.
- **Metatables are free to use, except for `__gc`**: nothing could stop what runs while memory is being cleaned up. `Destroy` is
  called when an entity goes. `getmetatable(self)` is only the script's name.
- **There is no way out**: no files, programs, system or native modules, no loading of compiled Lua, which could crash the
  program. A project's scripts can be tried without trusting them; its plugins cannot (`PLUGIN.md`).

## Changing scripts while the game runs

A saved file is taken over in the next step, also when a text editor or an agent has written it. The script's functions are
replaced, `self` stays, new values are there with their start, and `OnReload` is called. What `Create` did is not done again.
Files that `require` it get the new one as well. A file with a mistake in it changes nothing: the last good one goes on, and
the log says where the mistake is, also if it is only in the `Values`. What was stopped goes on after any change, because the mistake may have been in another
file; only a function that waited does not, and its mistake stays in the list until its script changes.

## The same game twice

`INPUT.md` describes local players, controller assignment and profiles. For deterministic input tests use an isolated
preferences path and inject the same devices and controls in order. For a replay of gameplay record the resolved actions.

The same scene, seed and keys give the same game to the last bit (67), and scripts must not break that. `math.random` begins
from the game's seed, so does whatever Lua mixes into its tables: the order of `pairs` is always the same. Ids of new entities
come from the same seed. There is no clock and no date; `Game.Seconds` is the game's own time. A game played in the window gets
a seed of its own each time, which the log names; `Play.Start` has 1 unless told otherwise.

## In the editor

- **New › Script** in the Content Browser asks for a name, and only then makes the file, with a short beginning in which its
  table has that name; Escape makes none. The first line, `---@class Door: Script`, tells text editors what `self` is. A file
  that is renamed later keeps its text. A script is dropped onto a thing or
  onto Details, or found there by its name with **Add**. In Details its values are rows like any others.
- A double click opens it in the program that was chosen under **Edit › Project Settings › Script Editor** or with **Open With** in
  Details: Visual Studio Code, Visual Studio, Rider or any other. Without a choice it is the one that this computer has for `.lua`, else one for
  code or for texts. The choice belongs to the user, not to the project (`ScriptEditor` in `Preferences`). The first time,
  `.lua-api/engine.lua` and `.luarc.json` are written into the project: with the Lua extension of Visual Studio Code, or any
  other editor with the Lua language server, names are completed and explained. They can be left out of version control.
- Agents have `Script.Create`, `Read`, `Write`, `Replace` and `Check` for the files, `Attach`, `SetValues`, `Detach`, `Switch`
  and `Reorder` for entities, `Problems` and `Run` for a running game, and `Api` for the reference.

## From plugins

What a plugin registers with `AddFunction` (`PLUGIN.md`) is there under its id:

```lua
local lifted = Plugins["example.buoys"].Raise{ Which = self.Entity, Height = 2 }
print(lifted.Position)
```

It takes one table with names, checked like the fields of a component, and any may be left out; it gives back one or nothing.
An error of the plugin is a mistake of the script that called it. The components of a plugin are there without anything of this:
`self.Entity["example.buoys/Buoy"].Height = 1`, in brackets, because their names have a slash.

## Limits

On 24 December 2026, Release, Ryzen 7 7800X3D, nothing else running; `UnitTests --test-case="What scripts cost" --no-skip`:

| 1000 entities, a step | |
|---|---|
| Without scripts, all systems of the engine | 0.003 ms |
| With an `Update` that does nothing | 0.05 ms |
| Each moves on a circle: two sines, a vector, `Transform.Position` | 0.6 ms |
| Each goes after another one and turns to it | 0.9 ms |
| Each has a timer of a tenth of a second | 0.01 ms, at most 0.2 |
| To begin them all | 1.5 to 6 ms |
| They hold | 0.3 MB |
| One script that adds up a million numbers | 11 ms |

- A single call of one of Lua's functions on a text of a hundred MB takes as long as it takes: the limits are asked before and
  after it. Some seconds can pass until such a script is stopped.
- Memory that the engine holds for what scripts made, entities and their components, is not in the 512 MB.
- One Lua serves the whole game, on one thread. Heavy arithmetic over many things is a system of a plugin, not a script.
- `Content` of an `EditableMesh` can be read and replaced as a whole only.
- A script pauses a game only by showing a Pause Menu, and what it wants to do meanwhile belongs into a script on that menu.
- `Game.Quit` ends a game in the editor. A game on its own closes with it once games are exported (6).

## Tests

- *Unit*: `Scripts` (callbacks, mistakes, timers, reloading, seeds), `ScriptApi` (each function, and what is said about
  mistakes), `ScriptBook` (scripts without a game, values), `ScriptLimits` and `ScriptEnds` (scripts that mean harm).
- *Editor*: `ScriptCommands`, `ScriptPanels`, and `Games`: the small game played, lost and begun again, twice the same; the
  project that uses every component and every function, which fails and names what is missing; an agent that makes a game
  through MCP, plays it and mends it while it runs.
- *Render*: `Projects`, a picture of each of the two; `Interface`, the script's values in the window.
