# What scripts can do

This file is made from the engine's bindings: do not change it by hand. A test compares the two and writes a new one to `tests/Output` when they differ. How scripts are written is told by [LUA.md](LUA.md).

`name?` may be left out, and a result with `?` may be `nil`. Wherever an asset is wanted its path does as well: `"Sounds/Shot.wav"`.

## Script

What a script has as self. Its file returns a table, and what is in that every entity with the script can do. self is that of one entity: what the script remembers goes in there.

| | |
|---|---|
| `self.Entity: Entity` | The entity it is on. |
| `self.Values: table` | In the script's table: what can be set for each entity, as { {"Speed", 4, Min = 0, Unit = "m/s"} }. Each is there as self.Speed. A start value may be a number, true or false, a text, a vector, a Rotation, a Color or an asset. Besides Min, Max, Unit and Note there are Whole = true for whole numbers, Choices = {"Easy", "Hard"} for texts, and Kind = "Entity" or a kind of asset for what has no start value. |
| `self:After(seconds: number, run: function): Timer` | Calls run(self) once, after this time. |
| `self:Every(seconds: number, run: function): Timer` | Calls run(self) again and again, for the first time after this time. |
| `self:Run(run: function)` | Begins run(self) as something that takes time: in it Wait(seconds) and WaitUntil(function) let the game go on. |
| `self:Create()` | Once, when the game begins or the script comes to its entity. |
| `self:FixedUpdate(seconds: number)` | In every step, before anything is moved: where bodies and characters are steered. seconds: how long a step is. |
| `self:Update(seconds: number)` | In every step, after everything has moved and all callbacks were called. |
| `self:OnTouch(touch: Touch)` | Its entity, or the body it belongs to, begins to touch something. |
| `self:OnTouchEnd(touch: Touch)` | It does not touch that any more. |
| `self:OnJointBreak(how: JointBreak)` | The Joint of its entity had to hold too much. |
| `self:OnEvent(event: AnimationEvent)` | A clip told something: that a foot touches the ground. It comes from its entity's Animator, or from one below it. |
| `self:OnClick(button: Entity)` | A Button was clicked, on its entity or on one anywhere below it: a script at the top of a menu gets those of all its buttons, and button.Name says which it is. |
| `self:OnReload()` | The script's file was changed while the game is played. self is as it was. |
| `self:Destroy()` | The entity or the script goes away. Everything is still there. Not when the game ends. |

## Timer

What After and Every give back.

| | |
|---|---|
| `timer:Stop()` | It is not called any more. |
| `timer:IsWaiting(): boolean` | Whether it will be called. |

## Entity

A thing in the scene. Its components are there by their names: entity.Body is nil if it has none, and what is in it is read and set as entity.Body.Mass. Two of the same are ==, and an entity can be a key of a table.

| | |
|---|---|
| `entity.Name: string` | What the outliner calls it. Can be set. |
| `entity.Id: string` | Stays the same for life, as 16 digits. |
| `entity.Parent: Entity?` | What it moves along with; nil if nothing. Set to another one it keeps its own Transform. Can be set. |
| `entity.Children: list of Entity` | A list of what lies directly below it. |
| `entity.WorldPosition: Vec3` | Where it is in the world. entity.Transform.Position is where it is in its parent. Can be set. |
| `entity.WorldRotation: Rotation` | How it is turned in the world. Can be set. |
| `entity.Forward: Vec3` | The direction in the world that is ahead of it: its -z. |
| `entity.Right: Vec3` | Its +x in the world. |
| `entity.Up: Vec3` | Its +y in the world. |
| `entity:IsAlive(): boolean` | Whether it is still there. Nothing else may be asked of one that was destroyed. |
| `entity:Has(component: string): boolean` | Whether it has this component. |
| `entity:Add(component: string, values?: table): Component` | Gives it a component: entity:Add("Body", { Mass = 5 }). What is not said has its usual value. |
| `entity:Remove(component: string): boolean` | Takes a component away. False: it had none. |
| `entity:Destroy()` | Takes it out of the game with everything below it, once all scripts had their turn. Until then it is there, but IsAlive says false. |
| `entity:Copy(parent?: Entity): Entity` | Makes another one like it, with everything below it and with its scripts, below the same parent or another one. |
| `entity:Find(name: string): Entity?` | The first of this name anywhere below it, or nil. |
| `entity:IsInside(other: Entity): boolean` | Whether it lies somewhere below the other one, or is the same. |
| `entity:LookAt(place: Vec3)` | Turns it so that a place in the world is ahead of it. |
| `entity:ToWorld(place: Vec3): Vec3` | Where a place seen from this entity is in the world. |
| `entity:ToLocal(place: Vec3): Vec3` | The other way round: where a place in the world is, seen from this entity. |
| `entity:Touches(): list of Touch` | What touches it now, after the last step of the physics. |
| `entity:Script(name?: string): Script?` | The script of this name on it, as that one's self, or nil: door:Script("Door"):Open(). Without a name its first. |
| `entity:AddScript(script: Script, values?: table): Script?` | Gives it a script and calls its Create at once: enemy:AddScript("Scripts/Enemy.lua", { Speed = 3 }). |
| `entity:RemoveScript(name: string)` | Takes a script away, at the end of this half of the step. |

## World

The scene that is played.

| | |
|---|---|
| `World.Create(name: string, components?: table, parent?: Entity): Entity` | Makes an entity: World.Create("Ball", { Transform = { Position = Vec3(0, 5, 0) }, Body = {} }). It always has a Transform. Its scripts begin at once. |
| `World.Spawn(prefab: Prefab, position?: Vec3, rotation?: Rotation, parent?: Entity): Entity` | Makes a copy of a prefab: World.Spawn("Prefabs/Shot.prefab", self.Entity.WorldPosition). The place is one in the world; without it the copy is where its parent is. Its scripts begin at once. |
| `World.Find(name: string): Entity?` | The first entity of this name in the order of the outliner, or nil. |
| `World.FindAll(name: string): list of Entity` | All of this name, in which * stands for any text: World.FindAll("Coin*"). |
| `World.With(component: string): list of Entity` | All entities that have this component, in the order of the outliner. |
| `World.Roots(): list of Entity` | All entities that lie below no other. |
| `World.Load(path: string)` | Goes to another scene once all scripts had their turn: World.Load("Scenes/Level2.scene"). What is to stay goes into the table Shared. |
| `World.Reload()` | Begins this scene again. |
| `World.Scene(): string` | The path of this scene. |

## Component

A component of an entity, or a part of one. Its fields are there by their names. It is the thing itself and no copy, so body.Mass = 5 changes the body. pairs() goes through the fields.

| | |
|---|---|
| `component:Change(values: table)` | Sets several fields at once, all or none: joint:Change{ Least = 10, Most = 20 }. Parts are named by their path: ["Position.y"] = 2. |
| `component:ToTable(): table` | A copy of everything in it as a plain table. |

## List

A list in a component, from 1 to #list. list[i] is the element itself and no copy; list[#list + 1] = value adds one.

| | |
|---|---|
| `list:Add(value: any)` | Adds an element at the end. |
| `list:Insert(index: integer, value: any)` | Puts an element there, and moves on those that follow. |
| `list:Remove(index?: integer)` | Takes an element out; those that follow move up. Without an index the last one. |
| `list:Clear()` | Takes all of them out. |
| `list:ToTable(): table` | A copy of everything in it as a plain table. |

## Input

Local players from 1, default 1. Changes that return text give an empty string on success and an explanation on failure.

| | |
|---|---|
| `Input.IsDown(action: string, player?: integer): boolean` | Whether it is held. |
| `Input.WasPressed(action: string, player?: integer): boolean` | Whether it was pressed since the last step. |
| `Input.WasReleased(action: string, player?: integer): boolean` | Whether it was let go since the last step. |
| `Input.Value(action: string, player?: integer): number` | Of an action of the kind Axis: from -1 to 1. |
| `Input.Vector(action: string, player?: integer): Vec2` | Of an action of the kind Vector: x to the right and y up, no longer than 1. |
| `Input.Control(control: string, player?: integer): number` | A key, button or stick itself, whatever the actions say: Input.Control("Space") is 1 while it is held. |
| `Input.Pointer(): Vec2` | Where the mouse pointer is, in pixels from the upper left corner of the picture. |
| `Input.Devices(): list of InputDevice` | Connected devices with Id, Name, Guid, Type and Player. Zero means shared keyboard or unassigned gamepad. |
| `Input.AssignDevice(device: integer, player: integer): string` | Give a connected gamepad to a player, or zero to unassign. |
| `Input.ControlDisplayName(control: string, device: integer): string` | Button label for a recognized gamepad, otherwise the control name. |
| `Input.CanRebind(action: string, player?: integer): boolean` | Whether the action allows binding changes. |
| `Input.DeadZone(action: string, player?: integer): number` | Stick dead zone of the action as of this step. |
| `Input.SetDeadZone(action: string, zone: number, player?: integer): string` | Set the dead zone from 0 to 0.9 in the current profile. |
| `Input.Bindings(action: string, player?: integer): list of InputBinding` | Slots of the selected profile. Use Id to change one. Disabled slots can be filled again. |
| `Input.BeginRebind(options: RebindOptions): string` | Listen before menus and gameplay. Give Action, Binding (slot Id), optionally Player, Device and Timeout in seconds (default: no timeout). |
| `Input.RebindState(): RebindResult` | Status: Idle, Listening, InvalidInput (Message explains, still listening), Conflict, Completed, Cancelled, TimedOut, Rejected or DeviceDisconnected. |
| `Input.CancelRebind()` | Keep the previous binding and stop listening. |
| `Input.ResolveConflict(choice: string): string` | Swap or Replace the OtherBinding of OtherAction; use CancelRebind to keep both unchanged. |
| `Input.Bind(options: RebindOptions, control: string, direction?: string): string` | Choose a control directly. Same rules as BeginRebind; check RebindState for Conflict. Direction: Both, Positive or Negative. |
| `Input.ClearBinding(options: RebindOptions): string` | Disable one slot if allowed. |
| `Input.ResetBindings(player: integer, action?: string): string` | Restore the project's defaults for one action or the entire selected profile. |
| `Input.Profiles(player: integer): list of string` | Names of this player's control profiles. |
| `Input.Profile(player: integer): string` | Name of the selected profile. |
| `Input.SelectProfile(player: integer, name: string): string` | Select a profile, creating it from project defaults if new. |
| `Input.SaveBindings(): string` | Save profiles and selections for the next run. The project defaults are unchanged. |

## Game

The game as a whole.

| | |
|---|---|
| `Game.Seconds(): number` | How long it has been played, in its own time. |
| `Game.Step(): integer` | Which step this is, from 1. |
| `Game.StepSeconds(): number` | How long a step is. It is always the same. |
| `Game.IsPaused(): boolean` | Whether it stands still because a Canvas with the Purpose PauseMenu is open. Until that is closed only the scripts on the open menu go on, and all others hear of nothing but clicks. |
| `Game.Quit()` | Ends the game after this step. |

## Log

Lines for the Output Log. print(...) writes there too.

| | |
|---|---|
| `Log.Info(what: any)` | Any value; a table is not looked into. |
| `Log.Warning(what: any)` | The same as a warning. |
| `Log.Error(what: any)` | Only a line. error("...") is what stops the script. |

## Plugins

What the plugins of the project have for scripts, by their ids: Plugins["example.wind"].Blow{ Strength = 3 }. Each function takes one table with names, of which any may be left out, and gives back one or nothing. Which there are is told by the plugins, by Script.Api and by the text editor.

## Shared

A table for what all scripts know together: Shared.Score = 3. It stays when another scene begins, and goes when the game ends.

## Asset

A mesh, a sound, a texture or another asset. Wherever one is wanted its path does as well.

| | |
|---|---|
| `asset.Path: string` | Of its file, from the project's folder. |
| `asset.Name: string` | Of its file without the ending, or of the part in it. |
| `asset.Kind: string` | "Mesh", "Sound", ... |
| `asset.Id: string` | Stays the same when its file is moved, as 16 digits. |

## Assets

What the project has.

| | |
|---|---|
| `Assets.Get(path: string, kind?: string): Asset` | The asset with this path, "Models/Crate.glb", or a part of a file, "Models/Crate.glb/Lid". With a kind, "Mesh", also the only one of that kind in a file. The engine's own have a name: "Cube". |
| `Assets.All(kind?: string): list of Asset` | A list of all assets, or of those of one kind. |

## Physics

What is where, as of the last step of the physics.

| | |
|---|---|
| `Physics.CastRay(from: Vec3, direction: Vec3, length: number, options?: PhysicsOptions): Hit?` | The first thing that lies along the way, or nil. What it starts in is not hit. |
| `Physics.CastShape(shape: Collider, from: Vec3, direction: Vec3, length: number, options?: PhysicsOptions): Hit?` | The same for a shape that is moved along: { Shape = "Sphere", Radius = 0.5 }, as in a Collider. What it lies in at the start is hit at a Distance of 0. |
| `Physics.Overlap(shape: Collider, at: Vec3, options?: PhysicsOptions): list of Entity` | A list of everything that a shape would touch there. |

## Sound

Sounds that are played by themselves. What an entity always has with it is a SoundSource.

| | |
|---|---|
| `Sound.Play(sound: Sound, options?: SoundOptions): PlayingSound` | The same everywhere: the click of a button. |
| `Sound.PlayAt(sound: Sound, place: Vec3, options?: SoundOptions): PlayingSound` | At a place in the world: a shot, a step. |
| `Sound.Prepare(sound: Sound)` | Reads it now, so that it need not be read when it is played first. |
| `Sound.SetGroupVolume(group: string, volume: number, fadeSeconds?: number)` | Of one of the project's Audio.Groups, or of "Master", which is everything. |
| `Sound.GroupVolume(group: string): number` | As it is now. |

## PlayingSound

What Sound.Play gives back. When the sound is over nothing happens any more with it.

| | |
|---|---|
| `playingSound:IsPlaying(): boolean` | Whether it is not over yet. |
| `playingSound:Seconds(): number` | How far into it. 0 when it is over. |
| `playingSound:Stop(fadeSeconds?: number)` | Ends it, at once or slowly. |
| `playingSound:SetVolume(volume: number, fadeSeconds?: number)` | 1 is as it was recorded. |
| `playingSound:SetPitch(pitch: number)` | 2 is twice as fast and an octave higher. |
| `playingSound:Move(place: Vec3)` | One that was begun with Sound.PlayAt. |

## Interface

What the player sees on the screen and points at. What it consists of are entities with a Canvas, a Box, a Picture, a Label or a Button, and those are changed like any others: self.Entity.Label.Text = "3".

| | |
|---|---|
| `Interface.Pixels(): Vec2` | How large the picture of the game is. |
| `Interface.SizeOf(entity: Entity): Vec2` | How large a Box is now, in units of its Canvas, or how much room a Canvas has: its Size, or more to one side. |
| `Interface.FromPixels(pixels: Vec2, entity: Entity): Vec2` | Where a place in the picture lies in a Canvas or a Box, in its units from its upper left corner: Interface.FromPixels(Input.Pointer(), self.Entity) for something that is dragged, or a slider. |
| `Interface.FromWorld(place: Vec3, entity: Entity): Vec2?` | The same of a place in the world, or nil if it is behind the camera: for a name over somebody's head. A Box with the Anchor TopLeft gets it as its Position. |
| `Interface.At(pixels: Vec2): Entity?` | The Box on top that is seen at a place in the picture, or nil: onto which something was let go. |
| `Interface.IsPointerOver(): boolean` | Whether the mouse is over a button, over a Box that BlocksPointer, or a menu is shown: then clicks do not reach the game. |
| `Interface.Chosen(): Entity?` | The entity with the button that the mouse is over or that keys have chosen, or nil. |
| `Interface.Choose(button?: Entity): boolean` | Chooses a button, as keys do; nil: none. False if it cannot be chosen, because it is not seen or not enabled. |

## Names of their own

They belong to no table. Vectors and colours are like numbers: never changed, only replaced.

| | |
|---|---|
| `Wait(seconds?: number)` | In a function begun with self:Run: goes on after this time. |
| `WaitUntil(isTrue: function)` | In a function begun with self:Run: goes on when isTrue() is true. |
| `Vec2(x?: number, y?: number): Vec2` | Two numbers. Vec2(1) is Vec2(1, 1), Vec2() is Vec2(0, 0). |
| `Vec3(x?: number, y?: number, z?: number): Vec3` | Three numbers: a place or a direction. +y is up, -z is ahead. |
| `Vec4(x?: number, y?: number, z?: number, w?: number): Vec4` | Four numbers. |
| `Color(r: number, g: number, b: number, a?: number): Vector` | Linear red, green and blue from 0 to 1, and opacity if a fourth number is given: a Vec3 or a Vec4 that Details shows as a colour. |

## Vector

Vec2, Vec3 and Vec4. Their numbers are x, y, z and w, or r, g, b and a. They are added and subtracted, multiplied and divided number by number, or by one number for all; -v and == work too.

| | |
|---|---|
| `vector:With(changes: table): Vector` | The same with some numbers replaced: position:With{ y = 0 }. |
| `vector:Length(): number` | How long it is. |
| `vector:Normalized(): Vector` | The same direction with a length of 1. Of no length it stays as it is. |
| `vector:Distance(other: Vector): number` | How far it is to another place. |
| `vector:Dot(other: Vector): number` | The dot product. |
| `vector:Cross(other: Vec3): Vec3` | The cross product of two Vec3: at right angles to both. |
| `vector:Mix(other: Vector, share: number): Vector` | What lies between the two: 0 is this one, 1 the other. |
| `vector:Towards(other: Vector, step: number): Vector` | Moved this far towards the other, but not beyond it. |
| `vector:Limited(length: number): Vector` | The same, but no longer than this. |

## Rotation

How something is turned. a * b turns by b first and then by a; rotation * Vec3 turns a direction. All angles are in degrees.

| | |
|---|---|
| `Rotation.Degrees(x: number, y: number, z: number): Rotation` | Around x (up and down), y (to the left) and z (tilt), as Details shows it. |
| `Rotation.Around(axis: Vec3, degrees: number): Rotation` | Around an axis of any length. |
| `Rotation.Look(direction: Vec3): Rotation` | So that what looks ahead, along -z, looks into this direction. |
| `rotation:ToDegrees(): Vec3` | The three angles, as Rotation.Degrees takes them. |
| `rotation:Inverse(): Rotation` | The way back. |
| `rotation:Angle(other: Rotation): number` | How many degrees lie between the two. |
| `rotation:Mix(other: Rotation, share: number): Rotation` | What lies between the two, the shorter way round: 0 is this one, 1 the other. |
| `rotation:Towards(other: Rotation, degrees: number): Rotation` | Turned this far towards the other, but not beyond it. |

## math

Lua's own, and these.

| | |
|---|---|
| `math.clamp(value: number, least: number, most: number): number` | The value, but not less and not more than these. |
| `math.mix(from: number, to: number, share: number): number` | What lies between the two: 0 is the first, 1 the second. |
| `math.towards(from: number, to: number, step: number): number` | Moved this far towards the second, but not beyond it. |
| `math.round(value: number): integer` | The nearest whole number. |
| `math.sign(value: number): integer` | -1, 0 or 1. |

## Tables

What some functions take or give. All fields of what they take may be left out.

### Touch

Two things that touch, seen from the one whose script is told.

| Field | Type | |
|---|---|---|
| `Other` | Entity | Nil if it is gone already |
| `Part` | Entity | With the Collider that touches, if a body has several |
| `OtherPart` | Entity | The same of the other one |
| `IsTrigger` | boolean | One of the two is a trigger, so nothing is stopped |
| `Position` | Vec3 | Where, in the world |
| `Normal` | Vec3 | Of the other's surface, towards this one |
| `Speed` | number in m/s | How fast they came together |

### JointBreak

A joint that had to hold more than it can.

| Field | Type | |
|---|---|---|
| `Position` | Vec3 | Where it held, in the world |
| `Force` | number in N | What it had to hold |
| `Torque` | number in N m |  |

### AnimationEvent

Something that a clip told while it was played.

| Field | Type | |
|---|---|---|
| `Name` | string | As the clip calls it: "Step" |
| `Motion` | string | Which motion or clip it was |

### InputDevice

| Field | Type | |
|---|---|---|
| `Id` | integer |  |
| `Player` | integer |  |
| `Type` | string |  |
| `Name` | string |  |
| `Guid` | string |  |

### InputBinding

| Field | Type | |
|---|---|---|
| `Control` | "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z", "Digit0", "Digit1", "Digit2", "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8", "Digit9", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12", "Escape", "Enter", "Tab", "Space", "Backspace", "Insert", "Delete", "Home", "End", "PageUp", "PageDown", "Left", "Right", "Up", "Down", "CapsLock", "ScrollLock", "NumLock", "PrintScreen", "Pause", "Menu", "LeftShift", "LeftControl", "LeftAlt", "LeftSuper", "RightShift", "RightControl", "RightAlt", "RightSuper", "Apostrophe", "Comma", "Minus", "Period", "Slash", "Semicolon", "Equal", "LeftBracket", "Backslash", "RightBracket", "Backquote", "IntlBackslash", "Keypad0", "Keypad1", "Keypad2", "Keypad3", "Keypad4", "Keypad5", "Keypad6", "Keypad7", "Keypad8", "Keypad9", "KeypadDecimal", "KeypadDivide", "KeypadMultiply", "KeypadSubtract", "KeypadAdd", "KeypadEnter", "KeypadEqual", "MouseLeft", "MouseRight", "MouseMiddle", "MouseBack", "MouseForward", "GamepadSouth", "GamepadEast", "GamepadWest", "GamepadNorth", "GamepadLeftBumper", "GamepadRightBumper", "GamepadBack", "GamepadStart", "GamepadGuide", "GamepadLeftStick", "GamepadRightStick", "GamepadUp", "GamepadRight", "GamepadDown", "GamepadLeft", "GamepadLeftX", "GamepadLeftY", "GamepadRightX", "GamepadRightY", "GamepadLeftTrigger", "GamepadRightTrigger", "MouseX", "MouseY", "WheelX" or "WheelY" |  |
| `Scale` | number | -1 turns it around |
| `Part` | "X" or "Y" | Of a vector: which of its two numbers it is added to |
| `Direction` | "Both", "Positive" or "Negative" |  |
| `Player` | integer, 0 to 16 | 0 for all local players |
| `Id` | string |  |
| `Disabled` | boolean |  |

### RebindOptions

| Field | Type | |
|---|---|---|
| `Action` | string |  |
| `Binding` | string | Id from Input.Bindings |
| `Player` | integer, at least 1 |  |
| `Device` | integer, at least 0 |  |
| `Timeout` | number, at least 0 | Seconds, zero waits indefinitely |
| `AxisThreshold` | number, 0 to 1 |  |
| `ReleaseThreshold` | number, 0 to 1 |  |

### RebindResult

| Field | Type | |
|---|---|---|
| `Status` | string |  |
| `Error` | string |  |
| `Message` | string |  |
| `Control` | string |  |
| `Category` | string |  |
| `OtherAction` | string |  |
| `OtherBinding` | string |  |

### PhysicsOptions

What counts when the physics are asked something.

| Field | Type | |
|---|---|---|
| `Layers` | list of string | Only colliders in one of these. Empty: all |
| `SeesTriggers` | boolean |  |
| `Except` | Entity | Mostly self.Entity: who asks does not look for itself |
| `Rotation` | Rotation | Of a shape |

### Hit

Something that lies in the way.

| Field | Type | |
|---|---|---|
| `Entity` | Entity | With the Body or the Character; of what has neither, the one with the Collider |
| `Part` | Entity | With the Collider |
| `Position` | Vec3 | Where, in the world |
| `Normal` | Vec3 | Of the surface, towards who asks |
| `Distance` | number in m |  |

### SoundOptions

How a sound is played: as in a SoundSource.

| Field | Type | |
|---|---|---|
| `Group` | string | One of the project's Audio.Groups |
| `Volume` | number, 0 to 16 |  |
| `Pitch` | number, 0.01 to 100 | 2 is twice as fast and an octave higher |
| `Loops` | boolean |  |
| `Near` | number, at least 0 m | Up to here it is as loud as it can be |
| `Far` | number, at least 0 m | From here on it is not heard |
| `Falloff` | "Natural" or "Linear" |  |
| `FadeSeconds` | number, at least 0 s | How long it takes to come |
| `Start` | number, at least 0 s | How far into it |
| `Priority` | integer | Which are heard when there are too many: the higher ones |

## Components

What an entity has is there by its name, `entity.Body`, or `nil`. All of it can be read and set, unless it stands among what is there while a game is played and does not say that it can be.

### Animator

Moves the joints of a skeleton. The meshes below it that are bound to joints follow.

| Field | Type | |
|---|---|---|
| `Skeleton` | Skeleton |  |
| `Motions` | list of Motion | What it can do |
| `Playing` | string | The name of the motion it is in. Naming another fades it in. Empty: it stands as its skeleton rests |
| `FadeSeconds` | number, at least 0 s | How long it takes from one motion to the next |
| `Speed` | number, at least 0 | Of everything it does. 0 holds it |
| `Start` | number, at least 0 s | How far into the first motion it begins, so that not all of a crowd move alike. Before the game is played it stands like that |
| `Graph` | AnimationGraph | Says what it does by its parameters, in place of Motions, Playing and FadeSeconds. Empty: those count |
| `Parameters` | list of AnimatorParameter | Those of its Graph that are something else than the graph says. Meant to be changed while the game is played |

While a game is played:

| | |
|---|---|
| `animator:Play(motion: string)` | One of its Motions from its beginning, also if it is being played already. |
| `animator:Set(parameter: string, value: any)` | Sets a parameter of its Animation Graph: a number, true and false, a Vec3 such as the WorldPosition of what a Look At follows, or for a Quat a Rotation such as the WorldRotation of what a foot stands on. |
| `animator:Fire(trigger: string)` | Sets off a trigger of its Animation Graph. |
| `animator:Progress(motion: string): number?` | How far through a motion, or a state of its Animation Graph, it is: from 0 to 1, or nil if that is not played now. |
| `animator:State(machine?: string): string?` | The name of the state that a State Machine of its Animation Graph is in. Without the machine's name the first one. |

### Atmosphere

A sky from a place, a date and a time: sun, moon, stars, thin clouds and haze, and all light that comes from them. It takes the place of a DirectionalLight and a Sky. A scene needs only one.

| Field | Type | |
|---|---|---|
| `Time` | number, 0 to 24 hours | Of the day, by the sun of the place: at 12 it stands about at its highest |
| `Speed` | number, -1440 to 1440 min/s | How many minutes of the day pass in a second while the game runs. 0: the time stands still; 0.0167: as in the world outside |
| `Year` | integer, 1 to 9999 | The moon is right from 1900 to 2100 |
| `Month` | integer, 1 to 12 |  |
| `Day` | integer, 1 to 31 | Of the month |
| `Latitude` | number, -90 to 90 degrees | How far north of the equator the place is; south of it: below 0. With the date it decides how high the sun gets and how long the day is |
| `North` | number in degrees | Where north is, around the vertical, counter-clockwise from above. 0: along -Z, so that the sun rises toward +X |
| `Air` | number, 0 to 8 | How dense the clear air is. More: a deeper blue and redder evenings |
| `Haze` | number, 0 to 30 | Dust and droplets. More: a pale horizon, a glow around the sun, and less to see of what is far away. 0.1: the air of high mountains; 1: a clear day, on which one sees 60 km; 5: a hazy one, 16 km; 30: mist, 3 km. For fog raise Distance too: 30 and a Distance of 20 leave 150 m |
| `HazeColor` | Vec3, 0 to 1 | Linear |
| `HazeGlow` | number, 0 to 0.95 | How closely the glow keeps to the sun. 0: the haze is as bright all round |
| `Ozone` | number, 0 to 8 | It keeps the sky above blue when the sun is down |
| `Distance` | number, 0 to 1000 | How much air lies between here and what is far away, against how much there would be. More makes a small landscape look large. The sky stays as it is |
| `GroundColor` | Vec3, 0 to 1 | Linear. Of the ground beyond the scene: seen below the horizon, and in the light that comes from below |
| `SunIntensity` | number, at least 0 lux | Of sunlight before it comes through the air. All else follows: the sky, the moon and the night |
| `SunSize` | number, 0.1 to 50 | Against its real one |
| `MoonIntensity` | number, 0 to 100 | Of moonlight, against how strong it is by the moon's phase |
| `MoonSize` | number, 0.1 to 50 | Against its real one |
| `MoonFollowsDate` | boolean | The moon stands where it really does on that date, lit as it is then. If not, MoonPhase and MoonBehind say it |
| `MoonPhase` | number, 0 to 1 | How much of its face lies in shadow. 0: all, 0.12: all but a crescent, 0.25: one half, 0.5: nothing, 0.75: the other half, 1: all again |
| `MoonBehind` | number, 0 to 360 degrees | How far the moon is behind the sun on its way. 0: beside it, up by day; 90: up in the evening; 180: opposite, up all night; 270: up in the morning |
| `Stars` | number, 0 to 20 | How bright they are. 0: none |
| `MilkyWay` | number, 0 to 20 | How bright it is. 0: none |
| `Clouds` | number, 0 to 1 | Thin ones, high up: how much of the sky they cover. They move with the time |
| `Color` | Vec3, at least 0 | Linear. All light from the sky is multiplied with it |
| `Adaptation` | number, 0 to 1 | How far the eye is used to the light of the hour. 1: a moonlit night is dim but can be seen, so PostEffects needs no other Exposure for it, and lamps outshine the moon. 0: as bright as it is, less than a hundred thousandth of the day |
| `CastsShadows` | boolean | Of the sun, or the moon at night |
| `ShadowSoftness` | number, 0 to 1 m | How far the edge of a shadow is blurred |
| `ShadowDistance` | number, 1 to 10000 m | Beyond it there are no shadows from the sky. Less makes the near ones sharper |

### Body

Lets the entity move by the laws of physics, together with all Colliders on it and below it. In a flat scene it moves in the plane of X and Y and turns around Z only.

| Field | Type | |
|---|---|---|
| `Kind` | "Dynamic", "Kinematic" or "Static" |  |
| `Mass` | number, 0.001 to 1000000 kg |  |
| `GravityScale` | number | 0: it floats, below 0 it rises |
| `Damping` | number, 0 to 100 | What slows it down everywhere, like air. 0: nothing |
| `AngularDamping` | number, 0 to 100 | The same for its turning |
| `CanTurn` | boolean | False: it always stands as it does, whatever hits it |
| `IsFast` | boolean | For bullets: it is stopped also by what is thinner than the way it goes in one step. Costs more |
| `Velocity` | Vec3 in m/s | What it begins with, and in a game what it has |
| `AngularVelocity` | Vec3 in degrees/s | How it turns around each axis of the world. In a flat scene only Z counts |

While a game is played:

| | |
|---|---|
| `body:Push(impulse: Vec3)` | A kick: changes its velocity at once, by impulse / Mass. In kg m/s, with the next step of the physics. |
| `body:PushAt(impulse: Vec3, place: Vec3)` | The same at a place in the world, so that it also turns. |
| `body:Force(force: Vec3)` | In newtons, for one step: an engine calls it in every FixedUpdate. |
| `body:ForceAt(force: Vec3, place: Vec3)` | The same at a place in the world. |
| `body:Turn(impulse: Vec3)` | A kick around an axis: its length says how much, in kg m²/s. |
| `body.IsAsleep: boolean` | It has come to rest, and costs nothing until something touches it. |

### Box

A rectangle on the screen, below an entity with a Canvas or in another Box. A child of a Stack gets its place from the Stack; Anchor and Position do not count for it then.

| Field | Type | |
|---|---|---|
| `Anchor` | "TopLeft", "Top", "TopRight", "Left", "Middle", "Right", "BottomLeft", "Bottom", "BottomRight", "TopEdge", "MiddleRow", "BottomEdge", "LeftEdge", "MiddleColumn", "RightEdge" or "Everything" | Where it holds on to what is around it |
| `Position` | Vec2 | How far its own corner, edge or middle of that name is from there, to the right and down. In a direction in which it is stretched it does not count |
| `Size` | Vec2, at least 0 | In a direction in which it is stretched, or that Fits decides, it does not count |
| `Left` | number | So much is kept free there |
| `Top` | number | So much is kept free there |
| `Right` | number | So much is kept free there |
| `Bottom` | number | So much is kept free there |
| `Fits` | "Nothing", "Width", "Height" or "Both" | Whether it is as large as what is in it: its Label or its Stack |
| `Grow` | number, at least 0 | In a Stack: which share of the room that is left over it takes. Two with 1 take half each |
| `Turn` | number in degrees | Clockwise, about its Pivot, with all that is in it |
| `Scale` | Vec2 | From its Pivot, with all that is in it. Its place in a Stack stays |
| `Pivot` | Vec2 | What stays where it is when it is turned: 0, 0 is the upper left corner |
| `Opacity` | number, 0 to 1 | Of all that is in it |
| `IsShown` | boolean | With all that is in it. What is not shown takes no room in a Stack and cannot be clicked |
| `Clips` | boolean | What is in it ends at its edges |
| `BlocksPointer` | boolean | What the mouse does on it does not reach the game: for windows. Buttons always do that |

### Button

Makes its Box something that is clicked, or chosen with keys or a gamepad and pressed. Scripts on it and on the entities above it get OnClick. It has no looks of its own: those are its Picture and what is in it, such as a Label, and the colours here are multiplied with all of that.

| Field | Type | |
|---|---|---|
| `IsEnabled` | boolean |  |
| `IsFirst` | boolean | In a Canvas that IsMenu: it is chosen when the menu is opened with keys or a gamepad. Without one that is it is the first |
| `ChosenColor` | Vec4, at least 0 | While the mouse is over it, or keys have chosen it. Above 1 it gets brighter |
| `PressedColor` | Vec4, at least 0 | While it is held down |
| `DisabledColor` | Vec4, at least 0 | While it is not enabled |
| `ChosenScale` | number, 0 to 10 | How large it is while it is chosen |
| `PressedScale` | number, 0 to 10 | And while it is held down |
| `ChosenFrame` | integer, at least -1 | Another frame of its Picture for that. -1: the same |
| `PressedFrame` | integer, at least -1 |  |
| `DisabledFrame` | integer, at least -1 |  |
| `FadeSeconds` | number, 0 to 10 s | How long it takes from one look to another |

While a game is played:

| | |
|---|---|
| `button:WasClicked(): boolean` | Whether that happened since the last step, with the mouse, keys or a gamepad. |
| `button:IsHeld(): boolean` | Whether it is held down. |
| `button:IsChosen(): boolean` | Whether the mouse is over it or keys have chosen it. |

### Camera

The game is seen through the camera with the highest Priority. It looks along -Z.

| Field | Type | |
|---|---|---|
| `Projection` | "Perspective" or "Orthographic" |  |
| `FieldOfView` | number, 1 to 170 degrees | From top to bottom, of a perspective camera |
| `Height` | number, at least 0.001 m | How much an orthographic camera sees from top to bottom |
| `PixelsPerMetre` | number, at least 0 | For pixel art, with an orthographic camera: that of the pictures' Sheet. Height and place are then rounded so that each of their pixels covers whole pixels of the screen. 0: off |
| `Near` | number, at least 0.001 m | Nothing closer than this is seen |
| `Priority` | integer |  |

### Canvas

What lies below this entity is seen on the screen and not in the world: a menu, or what shows health and points. The entities below it have a Box.

| Field | Type | |
|---|---|---|
| `Size` | Vec2, 16 to 16384 | In its own units, in which everything below it is measured. A room of this size always fits onto the screen as a whole; on a screen of another shape there is more of it at two sides |
| `Color` | Vec4, at least 0 | Linear, and how much it covers. Behind everything on it, over the whole screen |
| `Purpose` | "NotSet", "StartScreen", "MainMenu", "PauseMenu", "Settings", "Inventory", "Dialogue", "HeadsUpDisplay", "GameOver" or "Custom" | What it is for. Interface.Use sets it together with IsShown, IsMenu and Layer as they are usual for it |
| `HasWholeSteps` | boolean | For pixel art: a unit is always one, two, three or more whole pixels. Then there is more room at the sides |
| `Layer` | integer | Higher ones cover lower ones. In the same layer, later ones in the outliner cover earlier ones |
| `IsShown` | boolean |  |
| `IsMenu` | boolean | While it is shown, the mouse and the keys that choose and press buttons (arrows, Tab, Enter, Space; D-pad, left stick and lower button of a gamepad) are for it alone, and not for the game or for Canvases below it. Other keys still reach the game, and so does Escape unless it closes a menu that a link has opened, or a Pause Menu |
| `Place` | Vec2, -10000000 to 10000000 | Where its upper left corner lies on the editor's Interface page, to the right and down, if it IsPlaced. The game does not care |
| `IsPlaced` | boolean | Without, the page puts it to the right of the others |
| `Links` | list of CanvasLink | Which Canvases its buttons open. A link that leads back closes them again, and so do Esc and the right button of a gamepad if they are menus. Interface.Link makes one with all it takes |

### CanvasFolder

Keeps the Canvases below this entity together on the editor's Interface page. The game does not care.

| Field | Type | |
|---|---|---|
| `Color` | Vec3, at least 0 | Linear. Of its frame on the page |

### Character

A figure that is steered by its Velocity: it walks, climbs steps, slides along walls, rides on what moves under it and never falls over. Its shape is the Collider beside it, a Box, Sphere or Capsule. It needs no Body.

| Field | Type | |
|---|---|---|
| `Velocity` | Vec3 in m/s | Where it goes, seen from what it stands on. A script sets X to walk and, when it is on the ground, Y to jump; gravity and what is in its way change it |
| `GravityScale` | number | 0: it flies |
| `MaxSlope` | number, 0 to 89 degrees | Slides down what is steeper |
| `StepHeight` | number, at least 0 m | Walks up and down steps of this height without a jump |
| `Mass` | number, 0 to 1000000 kg | Weighs down on what it stands on |
| `Strength` | number, at least 0 N | How hard it pushes bodies that are in its way. 0: they are walls to it |

While a game is played:

| | |
|---|---|
| `character.FallsThrough: boolean` | While it is true it lets go of colliders that are IsOneWay. Can be set. |
| `character.IsOnGround: boolean` | It stands on something it can stand on. |
| `character.IsAtWall: boolean` | Something stops it at a side. |
| `character.IsAtCeiling: boolean` | Something above stops it. |
| `character.GroundNormal: Vec3` | Of what is under it, even if that is too steep to stand on. All 0 in the air. |
| `character.GroundVelocity: Vec3` | What it stands on carries it along with this, in m/s. |
| `character.Ground: Entity?` | What it stands on, or nil. |

### Collider

Makes the entity solid. It is a part of the Body on it or above it; without one it is a part of the world that others bump into. Collider.Fit makes it as large as what the entity shows.

| Field | Type | |
|---|---|---|
| `Shape` | "Box", "Sphere", "Capsule", "Polygon", "Tiles", "Convex" or "Mesh" |  |
| `Center` | Vec3 in m | From the entity |
| `Size` | Vec3, at least 0.001 m | From side to side of a Box. Of a Polygon and of Tiles only Z counts: how thick they are. A flat scene does not ask for Z |
| `Radius` | number, at least 0.001 m |  |
| `Height` | number, at least 0.001 m | Along Y, with its round ends. Less than twice the Radius makes it a Sphere |
| `Points` | list of Vec2 in m | Its corners one after the other, 3 to 32, without a dent. For another shape take several colliders on entities below the body |
| `Mesh` | Mesh | What it is made from: a simple mesh can stand in for a detailed one. Null: what the entity shows, together with all below it that has no Collider, Body or Character of its own, so that one collider makes a whole model solid. What bones move is left out |
| `Friction` | number, 0 to 10 | 0: like ice, 1: like rubber. Of two that touch, the root of both multiplied counts |
| `Bounce` | number, 0 to 1 | 0: it stays down, 1: it springs back as fast as it came. Of two that touch, the greater one counts |
| `IsTrigger` | boolean | It stops nothing and only tells what is in it: for coins, doors and the ends of levels. A Mesh tells only what touches its triangles, not what is inside |
| `IsOneWay` | boolean | It carries what comes from above, the way of its Y, and lets everything else through: for platforms that one can jump up to from below |
| `Layer` | string | One of the project's CollisionLayers, which say what passes through what. Empty: it meets everything |

### DirectionalLight

A sun: shines along -Z, everywhere alike.

| Field | Type | |
|---|---|---|
| `Color` | Vec3, at least 0 | Linear |
| `Intensity` | number, at least 0 lx | A white surface lit by 3.14 is as bright as white can be on a screen, at exposure 0 |
| `CastsShadows` | boolean |  |
| `ShadowSoftness` | number, 0 to 10 m | How far the edge of a shadow is blurred to each side |
| `ShadowDistance` | number, 1 to 10000 m | No shadows farther from the camera than this. The shorter, the sharper they are |

### EditableMesh

A mesh that is made and changed in the editor's Modelling Mode. A MeshRenderer without a Mesh on the same entity draws it.

| Field | Type | |
|---|---|---|
| `Content` | table | Changed only as a whole, best by the Mesh commands |

### Joint

Holds the Body on this entity, or on the nearest one above it, to another body or to the world. An entity that is held in several places has more of them on entities below it. What counts as 0 is how the two stand when the game begins, so place them as they belong together. In a flat scene it holds in the plane of X and Y.

| Field | Type | |
|---|---|---|
| `Kind` | "Fixed", "Hinge", "Slider", "Ball" or "Distance" |  |
| `Other` | Entity | What it is held to: an entity with a Body, or below one, or with a Collider alone. Null: the world |
| `Position` | Vec3 in m | Where it holds, from its entity: at the edge of a door, in the middle of a wheel |
| `Axis` | Vec3 | What a Hinge turns around, a Slider goes along and the cone of a Ball is around, from its entity. In a flat scene a Hinge always turns around Z, counter-clockwise, or clockwise if the Z of its Axis is below 0 |
| `OtherPosition` | Vec3 in m | Its other end, from the Other or, without one, in the world |
| `HasLimits` | boolean | It goes no farther than Least and Most |
| `Least` | number | In degrees, or in metres for a Slider and a Distance. 0 or below, of a Distance 0 or above |
| `Most` | number | In degrees, or in metres for a Slider and a Distance. Of a Ball how far it can bend away from its Axis. Of a Distance 0 means as far apart as they are when the game begins: a rope that is just taut |
| `Frequency` | number, 0 to 30 Hz | 0: its limits, or the length of a Distance, are hard. Above: they give way like a spring that swings so often in a second. 1 is soft, 5 firm. A Slider with limits of 0 and 0 is the suspension of a wheel |
| `Damping` | number, 0 to 10 | Of that spring. 0: it swings on and on, 1: it comes back without swinging |
| `Motor` | "Off", "Speed" or "Target" |  |
| `Speed` | number | In degrees/s, or in m/s for a Slider. Below 0 the other way. With a Target how fast it goes there at most; 0: as fast as it can |
| `Target` | number | In degrees, or in metres for a Slider. A script opens a door or calls a lift by changing it |
| `Strength` | number, 0 to 1000000000 | What the motor can do at most, in N m, or in N for a Slider. To lift something it takes more than 10 N for each kg |
| `BreakForce` | number, at least 0 N | It breaks when it has to hold more than this. 0: never. Physics.Read tells how much it holds in a game |
| `BreakTorque` | number, at least 0 N m | The same for what bends or twists it. 0: never |
| `Collides` | boolean | True: the two bump into each other. Otherwise they pass through each other, as a door does with the frame that it is held to |

While a game is played:

| | |
|---|---|
| `joint.IsBroken: boolean` | Set to true it lets go. Set back to false it holds again, as the two stand then. Can be set. |
| `joint.Travel: number` | How far it has turned or gone, in degrees or metres. Of a Distance how long it is. |
| `joint.Force: number` | With how much it holds, in N. |
| `joint.Torque: number` | The same around its axes, in N m. |

### JointAttachment

Keeps the entity where a joint of an Animator is. That sets its Transform.

| Field | Type | |
|---|---|---|
| `Target` | Entity | The entity whose Animator has the joint, wherever it is. None: the nearest above it that has one |
| `Joint` | string | Its name in the skeleton |
| `SkipRotation` | boolean | Only its position is the joint's. Rotation and Scale stay those of its own Transform |

### Label

Writes a text into its Box, over its Picture if it has one.

| Field | Type | |
|---|---|---|
| `Text` | string |  |
| `Font` | Font | None: Inter, which the engine brings |
| `Size` | number, 1 to 2000 | Of the letters |
| `Color` | Vec4, at least 0 | Linear, with the opacity last |
| `Align` | "Left", "Middle" or "Right" | Where its lines begin or end |
| `Place` | "Top", "Middle" or "Bottom" | Where it lies in its Box if there is more room than it needs |
| `Wraps` | boolean | Whether a line that is longer than its Box goes on in the next |
| `LineHeight` | number, 0.5 to 5 | From one line to the next, in sizes of the letters |
| `Spacing` | number | More room between letters, or less, in hundredths of their size |
| `HasEvenDigits` | boolean | All digits are as wide as the widest: for a number that changes, so that nothing jumps |
| `Outline` | number, 0 to 100 | How wide the line around the letters is |
| `OutlineColor` | Vec4, at least 0 | Linear, with the opacity last |
| `ShadowOffset` | Vec2 | To the right and down. 0, 0: it has no shadow |
| `ShadowColor` | Vec4, at least 0 | Linear, with the opacity last |

### MeshRenderer

Draws a mesh where the entity is.

| Field | Type | |
|---|---|---|
| `Mesh` | Mesh | Without one it draws the EditableMesh on the same entity, if there is one |
| `Materials` | list of Material | For the parts of the mesh in their order. Where one is null or missing, the mesh brings its own |
| `CastsShadows` | boolean |  |

### ParticleSource

Plays an effect made of particles where the entity is: fire, smoke, sparks.

| Field | Type | |
|---|---|---|
| `Effect` | ParticleEffect |  |
| `IsPlaying` | boolean | In a scene: it plays from the beginning of the game. In a game: setting it begins it, and clearing it makes no more particles, while those there are live on. When all of it is over it is cleared |
| `Speed` | number, 0 to 100 | Of its time. 0 holds it |
| `Start` | number, 0 to 60 s | How far into it it begins, so that a fire burns already and not all flicker alike |
| `Seed` | integer | Chance goes by it: with the same one the same particles come. 0: another one for each entity |
| `Layer` | integer | Among sprites: what has a higher one covers what has a lower one, wherever they are |
| `RemovesEntity` | boolean | When it is over the entity goes, with everything below it: for effects that a script puts there |
| `Parameters` | list of ParticleParameterValue | Those of its Effect that are something else than the effect says. Meant to be changed while the game is played |

While a game is played:

| | |
|---|---|
| `particleSource:Play()` | From its beginning, also when it is being played already. What is still in the air from before is gone. Setting IsPlaying keeps it. |
| `particleSource:Set(parameter: string, value: any)` | Sets a parameter of its effect, for this source alone: a number, a Vec3 or a Color. |
| `particleSource.Seconds: number` | How long it has been playing, by its own time. Below 0: it has not begun. |

### PhysicsRules

How bodies move in this scene. One is enough; without one gravity is that of the earth.

| Field | Type | |
|---|---|---|
| `Gravity` | Vec3 in m/s² | 0, 0, 0 for a game that is seen from above |
| `IsFlat` | boolean | For a 2D game. Everything collides as if it lay in the plane of X and Y at Z = 0, wherever its Z is, and turns around Z only |

### Picture

Fills its Box: with a texture or a frame of it, or without one with a plain colour, which with Radius, Border, Gradient and Shadow makes panels, bars and buttons.

| Field | Type | |
|---|---|---|
| `IsFilled` | boolean | Whether its area is seen. Without, there are only its Border and its shadows |
| `Texture` | Texture | None: it is a plain area |
| `Frame` | integer, at least 0 | Its number in the texture's Sheet |
| `Fill` | "Stretched", "Sliced" or "Tiled" | What happens when the Box is not as large as the frame |
| `PixelSize` | number, at least 0.01 | How large a pixel of the texture is where it is not stretched |
| `Color` | Vec4, at least 0 | Linear, with the opacity last. Multiplied with the texture |
| `Gradient` | "Plain", "Down", "Right" or "Outward" |  |
| `SecondColor` | Vec4, at least 0 | Linear, with the opacity last |
| `Radius` | number, at least 0 | Of its corners. More than half its height makes it round |
| `Border` | number, at least 0 | How wide the line along its edge is |
| `BorderColor` | Vec4, at least 0 | Linear, with the opacity last |
| `BorderPlace` | "Inside", "Middle" or "Outside" |  |
| `Shadow` | number, at least 0 | How soft its shadow is, in units. 0: it has none. With a bright colour and no offset it glows |
| `ShadowOffset` | Vec2 | To the right and down |
| `ShadowSpread` | number | How much farther than itself the shadow reaches on every side. Below 0: less far |
| `ShadowColor` | Vec4, at least 0 | Linear, with the opacity last |
| `InnerShadow` | number, at least 0 | How soft a shadow is that its edge throws into it, as if it were sunk in. 0: there is none |
| `InnerShadowOffset` | Vec2 | To the right and down |
| `InnerShadowColor` | Vec4, at least 0 | Linear, with the opacity last |
| `Part` | number, 0 to 1 | How much of it is seen, from 0 to 1, while its shape stays the same: for health and for loading |
| `PartFrom` | "FromLeft", "FromRight", "FromTop", "FromBottom" or "Around" | Where the part that is seen begins |

### PointLight

Shines in all directions.

| Field | Type | |
|---|---|---|
| `Color` | Vec3, at least 0 | Linear |
| `Intensity` | number, at least 0 cd |  |
| `Range` | number, at least 0.01 m | It fades to nothing at this distance |
| `CastsShadows` | boolean | Costs as much as six spot lights with shadows |
| `ShadowSoftness` | number, 0 to 10 m | How far the edge of a shadow is blurred to each side |

### PostEffects

How light becomes a picture. A scene needs only one.

| Field | Type | |
|---|---|---|
| `Exposure` | number, -30 to 30 EV | Each step up is twice as bright. With AutoExposure: how much brighter than it would choose |
| `AutoExposure` | boolean | Follows how bright the scene is, as an eye does |
| `DarkestExposure` | number, -30 to 30 EV | AutoExposure goes no lower |
| `BrightestExposure` | number, -30 to 30 EV | AutoExposure goes no higher |
| `AdaptationSpeed` | number, 0.01 to 100 per second | How fast AutoExposure follows |
| `Tonemapper` | "Filmic", "Neutral" or "None" | How bright light is fitted into what a screen can show. Filmic: soft highlights and more contrast; Neutral: colours stay as they are; None: everything too bright is cut off |
| `Bloom` | number, 0 to 1 | Glow around what is bright |
| `Occlusion` | number, 0 to 1 | Shade in corners and where things stand on each other. 0: none |
| `OcclusionRadius` | number, 0.01 to 20 m | How far away something may be to give such shade |
| `AntiAliasing` | boolean | Smooth edges |

### Scripts

What the entity does while the game is played.

| Field | Type | |
|---|---|---|
| `List` | list of ScriptUse | They are called in this order |

### Sky

What is behind everything, and the light that comes from there. A scene needs only one.

| Field | Type | |
|---|---|---|
| `Texture` | Texture | A picture of the whole surroundings, twice as wide as high (.hdr). Without one the sky has one colour |
| `Color` | Vec3, at least 0 | Linear. Of the sky without a texture |
| `Intensity` | number, at least 0 |  |
| `Turn` | number in degrees | Around the vertical, counter-clockwise from above |
| `IsVisible` | boolean | If not, it only gives light and the background is black |

### SoundListener

The game is heard from here, facing along -Z. One is enough: of several the first in the outliner counts. Without one the game is heard from its camera.

### SoundSource

Plays a sound while the game is played, from where the entity is or everywhere.

| Field | Type | |
|---|---|---|
| `Sound` | Sound |  |
| `IsPlaying` | boolean | In a scene: it is played from the beginning of the game. In a game: setting it plays the sound, clearing it ends it, and when the sound is over it is cleared |
| `Loops` | boolean | Begins again without a gap whenever it is over |
| `Volume` | number, at least 0 | 1: as loud as the file. 0.5 is 6 dB less |
| `Pitch` | number, 0.05 to 16 | 2: twice as fast and an octave higher. 0.5: half as fast and an octave lower |
| `Group` | string | One of the project's Audio.Groups, with which its volume is changed. Empty: only that of everything counts |
| `IsInSpace` | boolean | It comes from where the entity is and gets weaker with its distance. False: it is the same everywhere, for music, menus and games without places |
| `Near` | number, at least 0.01 m | Up to here it is at its full volume. Only if it IsInSpace |
| `Far` | number, at least 0.01 m | From here on it is not heard any more. Only if it IsInSpace |
| `Falloff` | "Natural" or "Linear" | How it gets weaker between Near and Far |
| `FadeSeconds` | number, at least 0 s | How long it takes to come and to go when IsPlaying is changed, and to go over into another Sound. 0: at once, without a click |
| `Start` | number, at least 0 s | How far into the sound it begins, so that not all torches crackle alike |
| `Priority` | integer | When there are more sounds than the project's Audio.MostSounds, those with a lower one are left out first, and of equal ones the softest. Music wants a higher one |

While a game is played:

| | |
|---|---|
| `soundSource:Play()` | From its beginning, also when it is being played already. |
| `soundSource.Seconds: number` | How far into the sound it is. |

### Splines

Lines through knots, seen only in the editor. Meshes are made of them, and a game may follow them.

| Field | Type | |
|---|---|---|
| `Lines` | list of Spline |  |

### SpotLight

Shines along -Z, in a cone.

| Field | Type | |
|---|---|---|
| `Color` | Vec3, at least 0 | Linear |
| `Intensity` | number, at least 0 cd |  |
| `Range` | number, at least 0.01 m | It fades to nothing at this distance |
| `InnerAngle` | number, 0 to 89 degrees | From the middle to where it begins to fade |
| `OuterAngle` | number, 0.1 to 89 degrees | From the middle to where nothing of it is left |
| `CastsShadows` | boolean |  |
| `ShadowSoftness` | number, 0 to 10 m | How far the edge of a shadow is blurred to each side |

### SpriteAnimator

Plays the clips of the texture of the SpriteRenderer beside it, while the game is played.

| Field | Type | |
|---|---|---|
| `Playing` | string | The name of a clip in the texture's Sheet. Naming another begins that one. Empty: nothing moves |
| `Speed` | number, at least 0 | 1: at the clip's Rate. 0 holds it |
| `Start` | number, at least 0 s | How far into the first clip it begins, so that not all torches flicker alike |

While a game is played:

| | |
|---|---|
| `spriteAnimator:Play(clip: string)` | A clip of its texture from its beginning, also if it is being played already. |
| `spriteAnimator.HasEnded: boolean` | The clip came to its end: one that does not loop and has none to follow. |
| `spriteAnimator.Seconds: number` | How far into the clip it is. |

### SpriteRenderer

Draws a picture, or a frame of it, flat in the entity's plane of X and Y. How large it is and how it is cut is in the texture's Sheet.

| Field | Type | |
|---|---|---|
| `Texture` | Texture |  |
| `Frame` | integer, at least 0 | Its number in the texture's Sheet |
| `Color` | Vec4, at least 0 | Linear, with the opacity last. Multiplied with the picture. Above 1 it glows, with PostEffects.Bloom |
| `IsFlippedX` | boolean | Looks the other way, mirrored at its pivot |
| `IsFlippedY` | boolean | Upside down, mirrored at its pivot |
| `Size` | Vec2, at least 0 m | Width and height. Where one is 0: as large as the frame's pixels make it |
| `Fill` | "Stretched", "Sliced" or "Tiled" | What happens when Size is not that of the frame |
| `Layer` | integer | Higher ones cover lower ones, whatever is nearer. Meshes are in layer 0 |
| `SortsByHeight` | boolean | For games seen from above: what stands lower in the picture covers what stands higher. In its layer it covers all that does not sort by height |
| `IsLit` | boolean | Whether lights shine on it. If not, it shows its colours as they are |
| `AddsLight` | boolean | Makes what is behind it brighter instead of covering it: for fire, beams and sparks |

### Stack

Puts the Boxes right below this one side by side or one below the other, in the order of the outliner: for the buttons of a menu, or, with PerLine, for the squares of an inventory.

| Field | Type | |
|---|---|---|
| `Direction` | "Row" or "Column" |  |
| `Gap` | number | Between them |
| `Padding` | Vec2 | Between them and the edges: left and right, top and bottom |
| `Align` | "Start", "Middle", "End" or "Stretched" | Where they lie across the direction |
| `Spread` | "Start", "Middle", "End" or "Apart" | Where they lie along the direction if there is room left over |
| `PerLine` | integer, 0 to 1000 | After so many the next line begins. 0: all are in one |

### TileMap

Draws frames of a texture in cells beside each other: the ground and the walls of a level. TileMap.Write, Paint, Fill and Flood put them there, TileMap.Read tells what is there.

| Field | Type | |
|---|---|---|
| `Texture` | Texture | Its Sheet says what the frames are. Null: every tile is a plain square |
| `CellSize` | Vec2, at least 0 m | Where one is 0: as large as the pixels of the texture's first frame make it. Others are stretched |
| `Color` | Vec4, at least 0 | Linear, with the opacity last. Multiplied with the picture. Above 1 it glows, with PostEffects.Bloom |
| `Layer` | integer | Higher ones cover lower ones, whatever is nearer. Meshes are in layer 0 |
| `IsLit` | boolean | Whether lights shine on it. If not, it shows its colours as they are |
| `Chunks` | list of TileChunk | Squares of cells, only those with something in them, in the order of their Y and then X |

While a game is played:

| | |
|---|---|
| `tileMap:Get(x: integer, y: integer): integer?` | The number of the picture in a cell, from 0, or nil for an empty one. Cell 0, 0 lies right above and to the right of the entity. |
| `tileMap:Put(x: integer, y: integer, tile?: integer)` | Puts a picture into a cell, by its number from 0. Nil empties it. |
| `tileMap:CellAt(place: Vec3): integer, integer` | The two numbers of the cell in which a place in the world lies. |

### Transform

Where the entity is, relative to its parent.

| Field | Type | |
|---|---|---|
| `Position` | Vec3 in m |  |
| `Rotation` | Rotation |  |
| `Scale` | Vec3 |  |

## Parts of components

What lies in a component, or in a list of one.

### Motion

| Field | Type | |
|---|---|---|
| `Name` | string | What Playing calls it |
| `Clips` | list of MotionClip | One, or several to go between, such as walking At 1.5 and running At 5. They are kept in step, so each has to be one round of the same movement |
| `Blend` | number | Between which of the clips it is, by their At values: a speed, for example. Meant to be changed while the game is played |
| `Speed` | number, at least 0 | 1: as fast as its clips |
| `Loops` | boolean |  |
| `Next` | string | The motion that follows when one that doesn't loop has ended. Empty: it stays as it ended |

### MotionClip

| Field | Type | |
|---|---|---|
| `Clip` | Animation |  |
| `At` | number | Where the motion's Blend has to be for this clip alone to be played |

### AnimatorParameter

As in ["Speed", 1.4], of a Vec3 ["LookAtTarget", 0, 1.6, 2], or of a Quat its x, y, z and w: ["FootRotation", 0, 0.7071, 0, 0.7071].

| Field | Type | |
|---|---|---|
| `Name` | string | Of a parameter of the graph |
| `Value` | number | Of a switch or a trigger 1 for on and 0 for off. Of a Vec3 or a Quat its X |
| `Y` | number | Of a Vec3 or a Quat |
| `Z` | number | Of a Vec3 or a Quat |
| `W` | number | Of a Quat |

### CanvasLink

| Field | Type | |
|---|---|---|
| `To` | Entity | The Canvas that is opened |
| `By` | Entity | What is clicked for that: something with a Button on the Canvas that has this link. Null: nothing yet |
| `Opens` | "InItsPlace" or "OnTop" |  |

### ParticleParameterValue

As in ["Rate", 40], of a vector ["Wind", 1, 0, 2], and of a colour ["Tint", 1, 0.5, 0, 1].

| Field | Type | |
|---|---|---|
| `Name` | string | Of a parameter of the effect |
| `X` | number | Of a number the only one; of a colour red |
| `Y` | number | Of a colour green |
| `Z` | number | Of a colour blue |
| `W` | number | Of a colour its opacity |

### ScriptUse

| Field | Type | |
|---|---|---|
| `Script` | Script |  |
| `IsOn` | boolean | False: as if it were not there |
| `Values` | list of ScriptValue | Those that are something else than the script says |

### ScriptValue

Script.SetValues writes them.

| Field | Type | |
|---|---|---|
| `Name` | string | Of one of the script's Values |
| `Value` | any | Null, if it is an entity or an asset |
| `Entity` | Entity |  |
| `Asset` | Asset |  |

### Spline

| Field | Type | |
|---|---|---|
| `Knots` | list of SplineKnot |  |
| `IsClosed` | boolean | It goes on from the last knot to the first |

### SplineKnot

| Field | Type | |
|---|---|---|
| `At` | Point |  |
| `In` | Point | The handle towards the knot before, counted from the knot. 0, 0, 0: the line is straight there |
| `Out` | Point | The handle towards the next one, counted from the knot |
| `Corner` | boolean | The line may have a kink here, also when the handles are set anew to make it round |

### Point

| Field | Type | |
|---|---|---|
| `X` | number in m |  |
| `Y` | number in m |  |
| `Z` | number in m |  |

### TileChunk

| Field | Type | |
|---|---|---|
| `X` | integer, -100000 to 100000 |  |
| `Y` | integer, -100000 to 100000 |  |
| `Tiles` | list of integer, -1 to 134217727 | 16 rows of 16, from the lowest. -1: nothing; else the frame's number, plus 16777216 if it is flipped to the side, 33554432 upside down and 67108864 if turned by a quarter |

## Lua's own

These are there as [Lua's manual](https://www.lua.org/manual/5.4/manual.html#6) tells. What is not named here is not there: files, programs, modules of the system.

- `assert`, `error`, `getmetatable`, `ipairs`, `next`, `pairs`, `pcall`, `print`, `rawequal`, `rawget`, `rawlen`, `rawset`, `require`, `select`, `setmetatable`, `tonumber`, `tostring`, `type`, `xpcall`, `_VERSION`, `coroutine`, `math`, `string`, `table`, `utf8`
