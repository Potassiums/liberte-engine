# Physics

What is solid, what moves by itself, and what a figure that somebody steers can do. The same components serve games in space and
flat ones. The work is done by Jolt; its types stay inside `Engine/Physics`.

## Parts

| | Where | |
|---|---|---|
| `Collider`, `Body`, `Character`, `PhysicsRules` | `Physics/PhysicsComponents.h` | The components |
| `CollisionLayer` | the same | What passes through what: a list in the project's settings |
| `PhysicsWorld` | `Physics/PhysicsWorld.h` | Moves everything, one step at a time. The only part that knows Jolt's world |
| `PhysicsView` | `PluginApi/PhysicsView.h` | What can be asked: rays, shapes, touches. Systems and plugins get it in every step |
| `SolidShape` | `Physics/SolidShape.h` | How large a collider is and where, without Jolt |
| `SolidTiles` | `Physics/SolidTiles.h` | Which tiles of a map are solid, put together into few large pieces |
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
platform carries on. `Physics.CastRay` and `Physics.Overlap` tell what is where, also without playing.

A game's code works through the components as well. It changes a `Transform` to put something elsewhere, a `Velocity` to send it
off, calls `Body::Push` or `Force`, and after the step reads there what became of it. Physics is the last system of a step, so what
the others set has its effect at once.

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
4. Everything else moves. A step longer than 1/60 s is cut into several, because stacks shake otherwise.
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
| Threads | one |

**Still missing**: colliders from meshes, convex or as they are, and joints. They come with the rest of milestone 5, and so does
Lua. Between two steps nothing is moved on smoothly yet; that comes with the editor's viewport.

## Tests

`UnitTests.Physics` mostly compares with what can be worked out: how far something falls, how high it bounces, where a figure
stands on a slope, how fast a lift carries it. One test changes the tree at random for a while and compares with a world made
afresh from the same scene. `UnitTests.PhysicsCommands` has the commands, and compares the drawn lines with where something is
solid. `RenderTests.Overlay` has two pictures of the lines, `Colliders.png` and `CollidersFlat.png`, which were looked at.

## Speed

A build for release, `TestStarter UnitTests --test-case="What physics costs" --no-skip`, on 23 December 2026, on a Ryzen 7 7800X3D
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

All of it on one thread. A step has 16.7 ms, together with everything else that a game does.
