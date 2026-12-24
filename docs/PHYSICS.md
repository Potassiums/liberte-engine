# Physics

What is solid, what moves by itself, and what a figure that somebody steers can do. The same components serve games in space and
flat ones. The work is done by Jolt; its types stay inside `Engine/Physics`.

## Parts

| | Where | |
|---|---|---|
| `Collider`, `Body`, `Character`, `Joint`, `PhysicsRules` | `Physics/PhysicsComponents.h` | The components |
| `CollisionLayer` | the same | What passes through what: a list in the project's settings |
| `PhysicsWorld` | `Physics/PhysicsWorld.h` | Moves everything, one step at a time. The only part that knows Jolt's world |
| `PhysicsJoints` | `Physics/PhysicsJoints.h` | Its part that holds bodies together |
| `PhysicsView` | `PluginApi/PhysicsView.h` | What can be asked: rays, shapes, touches, breaks. Systems and plugins get it in every step |
| `SolidShape` | `Physics/SolidShape.h` | How large a collider is and where, without Jolt |
| `SolidTiles` | `Physics/SolidTiles.h` | Which tiles of a map are solid, put together into few large pieces |
| `SolidMeshes` | `Physics/SolidMeshes.h` | The hulls around meshes and their triangles, made once and shared |
| `JointShape` | `Physics/JointShape.h` | Whom a joint holds, where, and how far it can go, without Jolt |
| `ColliderLines` | `Editor/View/ColliderLines.h` | The lines that show all of it |

## To make something solid

- **A `Collider` alone** is a part of the world that others bump into: ground, walls.
- **With a `Body`** beside it or above it in the tree it is moved: `Dynamic` by what pulls and hits it, `Kinematic` only by its
  velocity or by whoever changes its place, through everything (a lift). Several colliders below one `Body` move as one.
- **A `Character`** beside a Box, Sphere or Capsule is a figure that is steered: it walks, climbs steps and slopes, slides along
  walls, rides on lifts, pushes what is light and never falls over.
- **`PhysicsRules`** says for the whole scene where things fall, and whether it is flat.

An agent does it with `Component.Add`, then `Collider.Fit`, which gives a collider the size of what is drawn of its entity.
`Render.Screenshot` with `Colliders` shows the result: green is solid, yellow is a trigger, an arrow is the side that a one-way
platform carries on, blue are the joints. `Physics.CastRay` and `Physics.Overlap` tell what is where, also without playing.

A game's code works through the components as well. It changes a `Transform` to put something elsewhere, a `Velocity` to send it
off, calls `Body::Push` or `Force`, and after the step reads there what became of it. Physics is the last system of a step, so what
the others set has its effect at once.

## Colliders from meshes

| Shape | What is solid | For |
|---|---|---|
| `Convex` | The hull around the mesh, as if it were wrapped tightly in paper. Its dents are filled | What moves: crates, stones, furniture |
| `Mesh` | Its triangles as they are, from the side they face | What stands still or is `Kinematic`: ground, houses, whole levels |

A box, a ball or a capsule costs less than either, so `Collider.Fit` takes those by itself.

- **Which mesh**: what the entity shows, imported or modelled, together with all below it that has no collider or body of its
  own. So a model placed from a file with many parts becomes solid by one collider on its topmost entity. Or the one that
  `Collider.Mesh` names, to let a simple one stand in for a detailed one; an entity that shows nothing can have it too.
- **`Collider.Fit` with `EachPart`** gives every part of a model a collider of its own. That is the way to make a table that falls:
  a `Body` on the model and a `Convex` on each leg. Nothing here cuts one mesh into several hulls by itself: that takes
  another library.
- **Triangles cannot fall.** A `Dynamic` body with a `Mesh` does nothing, and the log and `Collider.Fit` say what would be right.
  Two things of triangles pass through each other, for example a `Kinematic` one through the level.
- **Size, turn and mirroring** of the entities count, uneven ones as well.
- **What moves over triangles does not catch on the edges between them.** Only the edges that stick out push to the side.
- A `Mesh` is not filled: who is inside of it is not touched by it. As a trigger it notices only what goes through its
  triangles; a trigger should be a simple shape.
- **In a flat scene** `Convex` is the outline of what one sees from the front, with at most 32 corners, and `Mesh` is the lines
  around it, with dents and holes.
- Bones move no collider. `Collider.Fit` says so, and takes no part of a mesh that hangs on them.

`SolidMeshes` works out each hull and each set of triangles once, without the place and size of who has it, and keeps it beside
the assets: a hundred equal crates share one, and a game that is begun again finds it there. It is found by all that it was made
from, so a mesh that has changed has another one at once. What nobody uses any more goes when too much has piled up.

## Joints

A `Joint` holds the `Body` of its entity to another one, or to the world when it has no `Other`.

| Kind | Holds | For |
|---|---|---|
| `Fixed` | everything | What breaks off, what is hung on something |
| `Hinge` | all but the turning around `Axis` | Doors, wheels, the planks of a bridge |
| `Slider` | all but the way along `Axis` | Lifts, drawers, and with limits of 0 and 0 and a `Frequency` the suspension of a wheel |
| `Ball` | the point only | Chains, lamps, limbs |
| `Distance` | how far two points are from each other | Rods; with limits ropes, which hold only when they are taut; with a `Frequency` springs |

- **How things stand when the game begins is 0** for its limits and its motor. So one places a door closed, not at an angle that has
  to be worked out. `Physics.Read` and `Joint.Travel` tell how far it has gone from there.
- **An entity has one joint.** What is held in several places has the others on entities below it: the last plank of a bridge has
  one at each end.
- **A motor** turns or drives with a `Speed`, or goes to a `Target` and stays there. It does no more than its `Strength`. With a
  speed of 0 it is a brake. A script opens a door by changing `Target`.
- **`Frequency` makes it soft**: limits, or the length of a `Distance`, give way like a spring.
- **It breaks** when it holds more than `BreakForce` or `BreakTorque`. `Breaks()` lists those of the last step, as `Touches()` does the
  touches. A script can break one by setting `IsBroken`, and mend it by taking that back; then how the two stand at that
  moment is the new 0. When what it is held to is destroyed, it is broken as well.
- **The two that it holds pass through each other**, as a door has to with its frame, unless `Collides` is set.
- **In a flat scene** a `Hinge` and a `Ball` turn around Z, and a `Slider` needs an `Axis` in the plane.
- One that holds nothing, because it has no body, no dynamic one or nothing at the other end, is said once in the log and drawn in
  red, and `Physics.Read` tells its `Problem`.

**A bridge or a rope between two shores should hang through.** Built straight and taut it pulls at its ends many times harder than it
weighs, as a real one would, and breaks under little.

**Chains stretch a little**, the more the heavier what they carry is than their links, and the faster it swings. Of thirty links with
1 kg each, 9 m long:

| It carries | At rest | Pushed to 4 m/s | To 8 m/s |
|---|---|---|---|
| 5 kg | 0.5 % | 1.0 % | 1.6 % |
| 20 kg | 1.1 % | 3.0 % | 5.7 % |
| 50 kg | 2.3 % | 8.5 % | 11 % |

A ball of 2 kg that hits the first one in the middle with 5 m/s stretches it by 2 %. Let go from level, with nothing at its end, it
stretches by 6 % for moments, and one of a hundred links by 17 %.

**For more than about ten times the weight of a link, put a rope beside the chain**: an entity below the weight with a `Distance` that
`HasLimits`, to where the chain hangs. With it the chain that carries 50 kg stays as long as it is to 3 mm. Heavier links help as well.

**What several joints hold far outside itself turns more heavily than it would.** A small ball with a long arm on each side weighs next
to nothing to turn, and a chain of such would tear. So it resists being turned at least like a fifth of its mass would, as far from its
middle as it is held. Boxes, balls and capsules that are held within themselves are not touched by this, nor is what only one joint
holds: a pendulum swings as it should. A car whose wheels are held beside it rolls to the side somewhat more slowly.

**What hangs together sleeps and wakes together.** `Force` is that of the last step before it fell asleep; what has only just been
hung up may show some percent too little there.

**What is held to a third one collides with the first**: a wheel is held to its hub and the hub to the car, so the wheel bumps into
the car. Leave room between them, or put them on layers that ignore each other.

## Flat scenes

With `PhysicsRules.IsFlat` everything collides as if it lay in the plane of X and Y, wherever its Z is. Nothing leaves the
plane or tilts out of it. Z stays what it is and only decides what covers what. Shapes are as thick as they need to be, so a
ball and a box always meet. A new flat scene has these rules.

**Tile maps**: a `Collider` with the shape `Tiles` beside a `TileMap`. Every tile is solid as a whole square, unless the sheet's
`TileShapes` give its frame another outline, or none, for grass and flowers. They turn and flip with the tile. Squares beside each
other become one piece, so nothing catches on the seams between them.

`IsOneWay` lets through what comes from below and from the sides. A figure drops through while its `FallsThrough` is set.

A game seen from above sets `Gravity` to 0: a figure then goes everywhere and slides along walls.

## A step

1. What has changed in the components is taken in. The world keeps a list of the entities that came, went or moved in the tree,
   so only those are put together anew.
2. Figures walk. They go first, so that they push what they walk into, and stand on what has not moved yet.
3. What a figure carries follows it.
4. Everything else moves, and the joints hold it. A step longer than 1/60 s is cut into several, because stacks shake
   otherwise. What a joint held too hard breaks.
5. Figures are put back onto what they stand on, if that went up or down. Everything else is written into its components.
6. What touches what is compared with the step before: a touch begins, stays or ends. Each is listed twice, once from either side.

It runs on one thread, in an order that comes from the scene alone. The same game with the same input is the same to the last
bit; a test compares two runs.

## Limits

| | |
|---|---|
| Bodies at once | 65,536. What is too much does nothing, and the log says so |
| Pairs that are near each other, and that touch | 65,536 and 20,480 in one step. Beyond that things go through each other, and the log says so |
| Layers | 63 |
| Corners of a Polygon | 32, without a dent |
| Smallest size | 1 mm |
| Largest size, farthest place | 1,000 km. Things are exact to a millimetre up to 10 km from the middle of the world, to a centimetre up to 100 km |
| Numbers that make no sense | in a component, like a speed that was divided by zero, are put back to what they were, and the log says so |
| Corners | of boxes and polygons are rounded by up to 5 cm, a tenth of the smallest half side at most. Things roll and slide better so. A corner reaches 2 cm less far than it is drawn, more where it is pointed |
| Steps | a figure with a round lower end climbs a little more than its `StepHeight` |
| A box that is tilted out of the plane of a flat scene | is as wide as it looks from the front |
| Corners of a Convex | 256. A round mesh with more loses those that count the least |
| Thinnest Convex | 1 mm. What is flat has no hull; it is a Mesh or a Box |
| Threads | one |

**Scripts** find everything in the components, are told of touches and breaks by `OnTouch`, `OnTouchEnd` and `OnJointBreak`, and
ask with `Physics.CastRay` and what stands beside it (`LUA_API.md`).

**Still missing**: cutting a mesh into several hulls needs a library that the brief does not name. Between two steps nothing is moved on
smoothly yet; that comes with the editor's viewport.

## Tests

`UnitTests.Physics` mostly compares with what can be worked out: how far something falls, how high it bounces, where a figure
stands on a slope, how fast a lift carries it. One test changes the tree at random for a while and compares with a world made
afresh from the same scene. `UnitTests.PhysicsCommands` has the commands, and compares the drawn lines with where something is
solid, and where a joint's lines end with where the thing gets to. `UnitTests.SolidMeshes` and `UnitTests.Joints` do the same for
meshes and joints, each with a game that is played twice and compared to the last bit. `UnitTests.Automation` has an agent that
builds a door, a chain, a bridge, a lift and a car through MCP and plays them. `RenderTests.Overlay` has five pictures of the lines:
`Colliders.png`, `CollidersFlat.png`, `CollidersOfMeshes.png`, `Joints.png` and `JointsFlat.png`, which were looked at.

## Speed

A build for release, `TestStarter UnitTests --test-case="What * cost*" --no-skip`, on 23 December 2026, on a Ryzen 7 7800X3D
that had other work to do as well:

| Scene | |
|---|---|
| The first body of a game | 0.6 ms |
| 10,000 things that stand still: to make them | 15 ms |
| A step beside them, with a figure that walks | 0.9 ms |
| The same with a bullet that is made and taken away in every step | 0.9 ms |
| 1000 boxes and balls that fall on a heap, a step | 3.3 ms, at most 6.5 |
| The same in a flat scene | 1.9 ms, at most 3.0 |
| A flat map of 400,000 cells, a fifth of them holes: to make it | 5 ms |
| A step beside it | 0.06 ms |
| A step in which one of its tiles changes | 0.5 ms |

Meshes and joints, on 24 December 2026, the middle of five runs. Other programs were being compiled and tested meanwhile, which kept
the processor at 65 to 90 %:

| Scene | |
|---|---|
| A level of 2,000,000 triangles as one `Mesh`, for the first time | 2.5 s |
| To begin a game again beside it | 0.8 ms |
| 1000 balls that roll on it and a figure that walks, a step | 3.1 ms, at most 7.4 |
| A ray down to it | 0.001 ms |
| 1000 barrels of the same mesh as `Convex`: to make them, the hull with them | 5 ms |
| They fall on a heap, a step | 3.4 ms, at most 12 |
| A chain of 100 links that swings, a step | 0.25 ms |
| The same with hinges | 0.35 ms |
| 100 doors that turn by motors, a step | 0.38 ms |

The program from before there were meshes and joints and the one with them were run in turn, ten times each: scenes that have none
take as long as they did.

All of it on one thread. A step has 16.7 ms, together with everything else that a game does.
