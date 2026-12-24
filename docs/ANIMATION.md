# Skeletal animation

A model's file brings a skeleton, meshes bound to its joints, and clips. An `Animator` on an entity says what the character
does; the meshes below it follow its joints.

## Parts

| | Where | |
|---|---|---|
| `Skeleton` | `Animation/Skeleton.h` | The joints by name, each with its parent and how it rests. An asset, part of a model's file |
| `Animation` | `Animation/Animation.h` | A clip as it is played: for each joint its position, rotation and scale over time, and events. An asset |
| `AnimationCurves` | `Animation/AnimationCurves.h` | A clip as it is edited: a curve with keys and handles for each number of a joint. The file `.animation`; baked into an `Animation` when it is loaded |
| `Animator` | `Animation/Animator.h` | The component: skeleton, motions, which one is `Playing` |
| `JointAttachment` | the same | The component that hangs an entity on a joint: a sword in a hand |
| `AnimationPlayer` | `Animation/AnimationPlayer.h` | Moves animators on, and says where joints are |
| `Skin.hlsl` | `Render/Shaders` | Moves the vertices on the graphics card (`RENDERER.md`, step 3) |

`Asset.Place` makes the whole of it from a glTF file: an Animator with a motion for each clip, the first one playing.

## Playing

- A **motion** is a clip, or several at places on a line. `Blend` says where on that line the character is: with Walk at 1.4
  and Run at 4, a `Blend` of 2.7 is halfway. Mixed clips go through their round together, so that the feet stay in step, and
  the round takes as long as the mixture of their lengths.
- **Fading**: whoever sets `Playing` gets that motion faded in over `FadeSeconds`, whatever is being played. Up to four
  motions are in one fade. `Next` follows by itself when a motion that does not loop has ended.
- **Events** are told once, in the step in which the clip gets to them: by the newest motion only, and of mixed clips by the
  heavier one. An animator remembers the latest 32 with the number of their step, for whoever looks.
- All of it moves in the steps of the game, so the same game played twice stands the same. How a character stands follows
  from its Animator and the assets alone: the renderer asks a player of its own, also in a scene that is not played.
- What cannot be read, or fits nothing, leaves the character as it rests. The log says so once.

## Editing

A clip that is part of a model's file cannot be changed. `Asset.Create` with `From` makes an `.animation` out of it, which
can. `Animation.Read`, `Animation.SetKeys` and `Animation.RemoveKeys` work on keys, `Animation.SetCurves` on whole curves,
`Asset.Set` on everything else in the file; each is a step that can be undone.

- Positions are in metres from the joint above. Rotations are in degrees from how the joint rests, in its own axes, in the
  engine's order (Z, then X, then Y).
- `Way` says how a curve goes on from a key: `Linear`, `Constant`, `Curve` (Bézier with the handles) or `Turn`, which takes
  all three angles together the shortest way round. Clips from glTF come as `Turn`, so that they look exactly as before.
- Curves are baked at 60 places a second, straight pieces and jumps at their keys.

## The Timeline

A panel of the page Animation (the buttons at the lower left of the window, or Shift+F12). It shows the character that is
selected, or a model from the project, and one clip: those the character plays, then all others that fit it.

- A clip with a lock belongs to its model's file. It can be played and looked at; `Make Editable` makes a file of the project
  out of it, and the character plays that one from then on.
- At the top: the frame, the range that is played, loop, speed, and the red button for auto key. Without auto key, a number
  or a joint that is changed is orange and held by no key until `I` sets one; Ctrl+Z lets go of it.
- The rows below have the keys of the chosen joints, the curves below that the same with their values. Keys are chosen by a
  click, with Shift for more, or by a box. They are dragged, or moved with `G` and scaled with `S` until a click, and a
  number can be typed meanwhile. X and Y, or Shift with the mouse, keep to the frames or to the values.
- At the right the character in this pose. A click on a joint chooses it. Below are its numbers, each with a mark: full where
  a key is, hollow where the curve only passes.

| | |
|---|---|
| Space, Left and Right, Shift with them | Play, one frame, the ends of the range |
| Up, Down | The next key, the one before |
| I, K | A key for what moves already; a menu of what gets one |
| G, S, Shift+D | Move, scale, copy the chosen keys |
| T, V | How it goes on from a key; the handles |
| A, Alt+A, Del, Ctrl+C, Ctrl+V | All, none, delete, copy, paste |
| Home, F | Everything into view; the chosen keys |
| Wheel, with Ctrl, with Shift, middle button | Nearer, sideways, up and down, both |

`Thin Out` makes few keys out of the many that a recorded clip has, as close to it as one says.

In the code, `ClipDoc` (`Editor/Animation`) is a clip while it is edited, without a window: choosing, moving, copying, handles
and thinning. `AnimationDesk` holds one that runs ahead of the asset while something is dragged; when the mouse is let go, the
curves that became others go through `Animation.SetCurves` in one step.

## Limits

| | |
|---|---|
| Joints that move a vertex | 4, the heaviest. More in a file are left out, and the rest made up to a whole |
| Fades | 4 motions at once; the oldest is let go |
| Skeletons | A clip plays on any whose joints have the same names. Different proportions are not evened out |
| Movement | Clips move the joints, not the entity. A clip that walks away does so inside its entity |

Not there: layers for a part of the body, clips that are added on top, inverse kinematics, cloth, morph targets. Characters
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

- *Unit*: `Animation` (files, curves, baking) and `Animator` (loops, fades, mixtures, events, what hangs on joints).
- *Editor*: `AnimationCommands`; `ClipDoc`, what is done to keys; `Timeline`, the panel, with a made-up mouse.
- *Drawn*: `Characters`. The character is `tests/Assets/Mannequin`, 60 joints and four clips, made by
  `tools/MakeMannequin.py`. The page itself is in suite `Interface`. One test needs no picture: a mesh moved by a joint looks exactly like one moved by its entity.
