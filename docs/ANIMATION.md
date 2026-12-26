# Skeletal animation

A model's file brings a skeleton, meshes bound to its joints, and clips. An `Animator` on an entity says what the character
does; the meshes below it follow its joints.

## Parts

| | Where | |
|---|---|---|
| `Skeleton` | `Animation/Skeleton.h` | The joints by name, each with its parent and how it rests. An asset, part of a model's file |
| `Animation` | `Animation/Animation.h` | A clip as it is played: for each joint its position, rotation and scale over time, and events. An asset |
| `AnimationCurves` | `Animation/AnimationCurves.h` | A clip as it is edited: a curve with keys and handles for each number of a joint. The file `.animation`; baked into an `Animation` when it is loaded |
| `Animator` | `Animation/Animator.h` | The component: skeleton, motions, which one is `Playing`, or a `Graph` with its `Parameters` |
| `AnimationGraph` | `Animation/AnimationGraph.h` | What a character does, as nodes and states. The file `.animationgraph` |
| `GraphNodes` | `Animation/GraphNodes.h` | The table of the kinds of nodes: what goes into each and what can be set |
| `Formula` | `Animation/Formula.h` | The conditions of transitions and the Expression node |
| `GraphPlayer` | `Animation/GraphPlayer.h` | Goes through a graph step by step; what comes of it lies in `Animator::InGraph` (`GraphPlay.h`) |
| `JointAttachment` | the same | The component that hangs an entity on a joint: a sword in a hand (see below) |
| `AnimationPlayer` | `Animation/AnimationPlayer.h` | Moves animators on, and says where joints are |
| `AimJoint`, `ReachWithLimb` | `Animation/LookAt.h`, `Animation/TwoBoneIK.h` | What Look At and Two Bone IK do to a pose |
| `Skin.hlsl` | `Render/Shaders` | Moves the vertices on the graphics card (`RENDERER.md`, step 3) |

`Model.Place` makes the whole of it from a glTF file: an Animator with a motion for each clip, the first one playing.

## Playing

- A **motion** is a clip, or several at places on a line. `Blend` says where on that line the character is: with Walk at 1.4
  and Run at 4, a `Blend` of 2.7 is halfway. Mixed clips go through their round together, so that the feet stay in step, and
  the round takes as long as the mixture of their lengths.
- **Fading**: whoever sets `Playing` gets that motion faded in over `FadeSeconds`, whatever is being played. Up to four
  motions are in one fade. `Next` follows by itself when a motion that does not loop has ended.
- **Events** are told once, in the step in which the clip gets to them: by the newest motion only, and of mixed clips by the
  heavier one. An animator remembers the latest 32 with the number of their step, for whoever looks. A system that comes
  after "Animation" finds those of its own step in `Animator::Events`, where `Step` is the context's `Step`: a footstep is
  heard in the step in which the foot comes down.
- All of it moves in the steps of the game, so the same game played twice stands the same. How a character stands follows
  from its Animator and the assets alone: the renderer asks a player of its own, also in a scene that is not played.
- What cannot be read, or fits nothing, leaves the character as it rests. The log says so once.

## What hangs on a joint

A `JointAttachment` keeps its entity where a joint is, in the editor as in a game, where it also sets the Transform.

- `Target` is the entity whose Animator has the joint. It can be anywhere in the scene. Without one it is the nearest above the
  entity that has an Animator, as for a sword below its character.
- `Joint` is the name of the joint. Details lists those of the skeleton.
- With `SkipRotation` only the position is the joint's. Rotation and Scale are those of its own Transform, so it still turns with
  what it lies below, as anything does. The rings of the viewport turn it and `Entity.Place` does, but neither can move it.
- A Target that is not there, has no Animator or itself goes where the entity is (they would lead each other in a circle) is told
  once in the log. Then the Transform counts, as if it hung on nothing.

## Graphs

An Animator with a `Graph` plays that in place of its motions. The graph is an asset, so many characters can share one; each
has its own `Parameters`, and those are all a game sets:

```cpp
animator.Set("Speed", 3.5f);
animator.Set("OnGround", true);
animator.Fire("Jump"); // On for one step.
animator.Set("LookAtTarget", vec3(0, 1.6f, 2));
animator.Set("FootRotation", FromEulerDegrees({-20, 0, 0}));
```

In Details an Animator lists every parameter of its graph, by the name that scripts write. The value is the graph's own start value
until it is given another one there; the arrow beside it goes back. Only what is different is kept in `Parameters`, so the rest
follows the graph when that is changed. In Lua it is `self.Entity.Animator:Set("Speed", 3.5)` and `:Fire("Jump")`; a
Vec3 is `:Set("LookAtTarget", other.WorldPosition)`, and a Quat `:Set("FootRotation", other.WorldRotation)` or
`Rotation.Degrees(-20, 0, 0)`.

A pose goes from node to node until it reaches the **Output**. Numbers go along wires as well.

| Node | |
|---|---|
| Clip | One clip, round and round or once. `Offset` is where in its round it begins |
| Blend 1D | Clips at places on a line, mixed by where `Position` is |
| Blend 2D | The same on a plane. The places are joined to triangles; inside of one its three corners count |
| State Machine | Is in one of its states at a time. A state is a graph of its own, in which there can be machines again |
| Switch | One pose or another, with a fade |
| One Shot | Something played once over what goes on, when its trigger goes on |
| Sequence | Poses one after the other, in turn or at random |
| Speed | Makes what comes in faster or slower |
| Look At | Turns one joint until an axis of it points at a place in the world |
| Two Bone IK | Bends a leg or an arm until its end is at a place in the world, and turns that end |
| Parameter, Expression | Numbers for all of these, and parameters of the kinds Vec3 and Quat for a Look At and a Two Bone IK |

- A **Look At** turns its `Joint` until its `AimAxis` points at `LookAtTarget`, with its `UpAxis` as far up as that allows. The
  target is a place in the world, such as the `WorldPosition` of an entity, and up is that of the world, however the character
  stands. `Weight` says how much of the turn is made: 0 leaves the joint as the clips have it. It has no limit for the angle. What hangs on
  the joint turns along. Several can follow each other: a neck that turns by 0.4, then the head all the way. Which axes a joint
  has depends on the program the skeleton was made in; the character at the side shows at once whether they are right.
- A **Two Bone IK** moves three joints, each below the one before. `Joint`, the Start Bone, is the first: a thigh or an upper arm.
  Where a joint has several others below it, the limb goes on with the one that has the longest chain below it, and at the same
  length with the one that is farther away: so twist joints are passed over. The side says which joints it found.
  - `TargetPosition` is where the last joint is to be. If it is too far away the limb is stretched out towards it: bones keep
    their lengths. `PoleTarget` is where the knee or the elbow points. It counts by its direction from the limb, so it is best
    well in front of the knee, and moves with the character: left at 0, 0, 0 the knee points to the middle of the world. On the
    line from the start to the target it says nothing, and the limb bends as the pose has it.
  - `TargetRotation` is how the last joint is turned in the world, in its own axes: what `WorldRotation` says of an entity that
    hangs on that joint with a `JointAttachment`.
  - `PositionWeight` is how far the end goes from where the pose has it to the target: at 0.5 it is halfway. The knee comes round
    to the pole with it. `RotationWeight` is the same for the rotation of the end, by itself: at 0 the foot stays on the shin
    as the pose has it. With both at 0 the pose stays as it is, at no cost.
  - One for each limb, one after the other. A Look At can come before or after them.
- What a Look At or a Two Bone IK does is mixed afterwards: in a state or a blend it comes and goes with the pose it belongs to.
- A **Vec3** goes only into an input for one, and so does a **Quat**, a rotation. Formulas and conditions cannot use them. A Quat is
  shown and typed as degrees around X, Y and Z. A file has x, y, z and w; a graph's `StartQuat` and the commands also take the
  three angles, an Animator's list of `Parameters` does not.
- **Transitions** wait for a condition, or for the state to be finished, which can mean that they begin so early that the fade
  is over when the clip ends. In each step a machine takes one at most: of those that can be taken the one with the lowest
  `Priority`, and at the same priority those of the state itself before those from any state. Up to four states are in one
  fade.
- **Formulas** know the parameters, `+ - * / % ^`, `== ~= < <= > >=`, `and or not`, `if ... then ... else ...` and
  functions such as `clamp` and `sin` (in degrees). In a condition `time` is the seconds since the state was entered. Numbers
  and switches are kept apart, so that `Speed and OnGround` is a mistake that is told, with its place. What comes to no
  number, as 1 / 0 does, is 0.
- **Clips in a blend** go through their round together, as the mixed clips of a motion do. `Phase` set to `Free` lets each run
  on its own.
- A clip begins anew when it comes in after it was not to be seen. A state with `StartsAgain` off goes on where it was left.
- **Events** are told by what the character does now: by the newest state and the heaviest clip of a blend. `Motion` of the
  event is the name of the state.
- Which pose comes next at random follows from the Animator's `Start` alone: the same game goes the same way, and a crowd whose
  Starts differ does not move alike.
- A graph that is changed while it is played goes on where it was, as far as its nodes and states are still there.
- `CheckAnimationGraph` refuses what makes no sense, as a wire in a circle. `ProblemsOf` lists what does not work yet, as a node
  without a clip or a condition with a mistake in it. The rest of the graph plays nevertheless.

An agent makes a graph with `AnimationGraph.Create`, `Add`, `Connect`, `Set`, `SetParameters`, `Remove`, `Disconnect` and
`Arrange`; `AnimationGraph.Kinds` lists the nodes with their inputs and choices, and `AnimationGraph.Read` tells the problems.
A state with a `Clip` in `Add` gets the node that plays it as well. An Animator plays the graph once its `Graph` names it:
`Component.Set`. In a game `Play.SetParameter` does what the game's code would, and `Animator.Read` says which states and clips
are played, for how long and with which share.

**A new kind of node** needs a value of `GraphNodeKind`, a row in the table of `GraphNodes.cpp` and a case in
`GraphPlayer::RunGraph`. The commands, the menus and the canvas follow from the table. One that changes a pose after it is mixed, as
Look At and Two Bone IK do, also gives out a `GraphAimPlay`: the graph player knows no joints, and `AnimationPlayer::FindPose` does it. A
node with a joint to choose has a `JointTitle` in the table.

## Editing

A model's file never changes. For the commands `Asset.Create` with `From` makes an `.animation` out of a clip that is part of
one; the Timeline does that by itself. `Animation.Read`, `Animation.SetKeys` and `Animation.RemoveKeys` work on keys,
`Animation.SetCurves` on whole curves, `Asset.Set` on everything else in the file; each is a step that can be undone.

- With `IsLocked` in its file a clip refuses all of these, until `Asset.Set` takes that away again. Whoever moves, copies or
  deletes the file is not asked. A clip in a model's file has no place for it, so those that are locked in the Timeline are in
  the user's own `Preferences`, as `LockedClips`, each with its project: a copy of that has the same clips.
- Positions are in metres from the joint above. Rotations are in degrees from how the joint rests, in its own axes, in the
  engine's order (Z, then X, then Y).
- `Way` says how a curve goes on from a key: `Linear`, `Constant`, `Curve` (Bézier with the handles) or `Turn`, which takes
  all three angles together the shortest way round. Clips from glTF come as `Turn`, so that they look exactly as before.
- Seven more are eased, the weakest first: `Sinusoidal`, `Quadratic`, `Cubic`, `Quartic`, `Quintic`, `Exponential` and
  `Circular`; and `Back`, `Bounce` and `Elastic` go too far, bounce or swing. `Ease` says at which end they are slow, or do
  that: `In` at this key, `Out` at the next one, `InOut` at both. `Automatic` is `Out` for the last three and `In` for the
  others.
- Curves are baked at 60 places a second, eased pieces at 24 places at least and those of the last three at 160, straight
  pieces and jumps at their keys.

## The Timeline

A panel of the page Animation (the buttons at the lower left of the window, or Shift+F12). It shows the character that is
selected, or a model from the project, and one clip: those the character plays, then all others that fit it. A character
without one has an empty one, `New Clip`: its first key makes the file in the folder `Animations`, and if the character did
nothing so far, neither by motions nor by a graph, it does this from then on.

- Every clip can be changed at once. With the first change one that is part of a model's file gets a file of its own in the
  folder Animations, and the character plays that one from then on, in its motions and in its graph: all of it is one step.
  Undoing it shows the model's clip again. The file stays, as every file does that a step has made; the next change makes
  another one.
- Beside the clip's name are the lock, `Duplicate`, `Edit` (its name and its length) and `Delete`, which asks first. In a narrow
  panel they go one after the other, the lock last. A right click on a clip has them all. A locked clip can be played and
  looked at only. In the list the lock is seen at locked clips, and at the one under the mouse.
- At the top: the frame, the range that is played, loop, speed, and the red button for auto key. Without auto key, a number
  or a joint that is changed is orange and held by no key until `I` sets one; Ctrl+Z lets go of it.
- The rows below have the keys of the chosen joints, the curves below that the same with their values. Keys are chosen by a
  click, with Shift for more, or by a box. They are dragged, or moved with `G` and scaled with `S` until a click, and a
  number can be typed meanwhile. X and Y, or Shift with the mouse, keep to the frames or to the values.
- A chosen key shows its handles, in amber, also where the way is straight: pulling one makes a curve of it, and the other end
  stays as straight as it was. On eased ways there are none.
- While keys are dragged, the magnet stops them on whole frames, over or under the keys of other curves (a line leads from one
  to the other), and as high as the keys beside them. The arrow at it says at which of these; Ctrl turns it round.
- A right click on a key has all that can be done to the chosen ones, in the order one knows from Blender: copy and paste,
  the type of the handles, the interpolation and its easing, insert, duplicate and delete, mirror and snap. `Paste Flipped`
  gives the keys to the joints of the other side, by their names (`LeftArm`, `arm.L`), as in a mirror.
- At the right the character in this pose. A click on a joint chooses it. Below are its numbers, each with a mark: full where
  a key is, hollow where the curve only passes.

| | |
|---|---|
| Space, Left and Right, Shift with them | Play, one frame, the ends of the range |
| Up, Down | The next key, the one before |
| I, K | A key for what moves already; a menu of what gets one |
| G, S, Shift+D | Move, scale, copy the chosen keys |
| T, Ctrl+E, V | How it goes on from a key; at which end that is slow; the handles |
| Ctrl+M, Shift+S | Mirror; put on a frame, a second, an event |
| A, Alt+A, Del, Ctrl+C, Ctrl+V, Ctrl+Shift+V | All, none, delete, copy, paste, paste flipped |
| Home, F | Everything into view; the chosen keys |
| Wheel, with Ctrl, with Shift, middle button | Nearer, sideways, up and down, both |

`Thin Out` makes few keys out of the many that a recorded clip has, as close to it as one says.

In the code, `ClipDoc` (`Editor/Animation`) is a clip while it is edited, without a window: choosing, moving, copying, handles
and thinning. `KeyMagnet` finds what a dragged key stops at, `ClipFlip` the keys for the other side. `AnimationDesk` holds one
that runs ahead of the asset while something is dragged; when the mouse is let go, the curves that became others go through
`Animation.SetCurves` in one step.

## The Animation Graph and the State Machine

The two other panels of the page. Both show one graph: that of the character that is selected, or the one that was clicked last
in the Content Browser. Without one both are empty and ready: the first has the Output, the second Entry and Any state. The
first node, state or parameter makes the graph as a file in the folder `Animations`, and the character plays it from then on. A
graph without a state machine gets one with its first state, and it goes to the Output if nothing does yet. The menu of graphs
has **New Graph**, and **New from What It Does**, which makes one with a state for each motion of the character. The first shows nodes, the second the states of a machine; a double click leads from one into the
other, Backspace and the path at the top left lead back out.

The character at the side plays the graph all the time. The box **Parameters** says what they are now: whatever is set there
tries the graph out and changes nothing. *Make This the Start Value* does. The panels show what comes of it: how much of each
node and state is seen, how long the machine has been in it, which transition is under way and whether its condition holds.
Space halts it, Right goes on by one step, Shift+Left begins anew. While a game is played they show the character of the game,
and nothing can be edited.

| | |
|---|---|
| Add | Shift+A or a right click in the open; type to search. Double-click in the State Machine. A clip can be dragged in, a parameter as well |
| Nodes | Wires, picking, moving, copying, folding and cutting go as in the Shader Editor (`SHADERS.md`) |
| Blends | The poses lie on a line or a plane in the node, where they are dragged. The point among them is where the character is now. At the side are their numbers |
| Transitions | Drag from the edge of a state to another. Into the open: a new state with it. The head of an arrow can be led elsewhere, Entry's arrow says where it begins |
| Conditions | At the side, typed or put together from the menu beside them. A parameter that is let go on an arrow is asked for as well |
| A clip on a state | The state plays it, if there is one clip in it or none. Else it becomes a state of its own |
| Try | *Go to This State Now* and *Take It Now* in the menus, and the button beside the name at the side |
| M | A transition is off, or on again |

What does not work yet is told at the bottom, with a click that leads there, and at the node or the arrow itself.

In the code, `GraphDesk` holds a copy of the graph that runs ahead of the asset, and the character that plays it. `Commit` finds
out what became different and has the commands of `AnimationGraph` do the same, all of a gesture as one step of the history.
`GraphFrame` is what both panels have around the canvas: header, path, parameters, character. The canvas is
`Canvas` (`WINDOW.md`), with nodes in `GraphPanel` and with states in `StatesPanel`. `StateArrows` works out where the arrows
run, and `GraphCopy` takes parts out of a graph and puts them into another; neither needs a window.

## Limits

| | |
|---|---|
| Joints that move a vertex | 4, the heaviest. More in a file are left out, and the rest made up to a whole |
| Fades | 4 motions at once; the oldest is let go. 4 states at once; the two oldest become one |
| Poses in a blend | 16 |
| Machines in states of machines | 8 deep |
| Skeletons | A clip plays on any whose joints have the same names. Different proportions are not evened out |
| Movement | Clips move the joints, not the entity. A clip that walks away does so inside its entity |

Not there: layers for a part of the body, clips that are added on top, inverse kinematics of more than two bones (a tail, a spine), cloth, morph targets. Characters
stand where the last step left them, as everything does (`STATUS.md`).

## Speed

```
cd build/windows/bin/Release
TestStarter RenderTests --test-case="*hundred characters*" --no-skip
```

A hundred characters between walking and running, each with something in its hand, in a sun with shadows, at 1920 x 1080.
On 23 December 2026, on a GeForce RTX 5070 and a Ryzen 7 7800X3D, while other programs kept the processor busy:

| | Processor | Card |
|---|---|---|
| A step of the game | 0.09 ms | |
| The picture: 1,494 draws, 5.9 million triangles | 0.74 ms, half of it to read the scene and place the joints | 1.5 ms, 0.09 of it for moving the vertices |
| The same picture without them | 0.13 ms | 0.9 ms |

So they cost 0.7 ms of processor time. The goal was 2 ms.

## Tests

- *Unit*: `Animation` (files, curves, baking) and `Animator` (loops, fades, mixtures, events, what hangs on joints); `Formula`,
  `AnimationGraph` (what is refused, what is told, removing, renaming) and `GraphPlayer` (every kind of node, transitions, fades,
  joints that look somewhere, limbs that reach somewhere).
- *Editor*: `AnimationCommands`, `AnimationGraphCommands`; `ClipDoc`, what is done to keys; `GraphParts`, copies and arrows;
  `Timeline`, `GraphPanels` and `StatesPanel`, the panels, with a made-up mouse.
- *Drawn*: `Characters`. The character is `tests/Assets/Mannequin`, 60 joints and four clips, made by
  `tools/MakeMannequin.py`. The page itself is in suite `Interface`. One test needs no picture: a mesh moved by a joint looks exactly like one moved by its entity.
