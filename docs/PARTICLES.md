# Particles

Fire, smoke, sparks, dust and splinters, moved and sorted by the graphics card. An **effect** is an asset (`.particles`) made of
**emitters**; an emitter is a list of **modules**, each of which does one thing to its particles. A `ParticleSource` plays an
effect where its entity is. Niagara of the Unreal Engine was looked at for how such a thing is divided; the code is our own, and
much smaller.

## Parts

| | Where | |
|---|---|---|
| `ParticleEffect`, `ParticleEmitter`, `ParticleLook` | `Particles/ParticleEffect.h` | The asset, and the values that may be constant, random, a curve or a parameter |
| `ParticleModuleKind`, `InfoOf` | `Particles/ParticleModules.h` | Every kind of module: its values, where it may stand, how it is told to the card |
| `EmitterStart` | `Particles/EmitterStarters.h` | Emitters that work, to go on from |
| `ParticleSource`, `StepParticles` | `Particles/ParticleSource.h` | The component and its clock, moved by the system "Particles" |
| `ParticleProgram`, `EmitterSchedule` | `Particles/ParticleProgram.h` | An emitter as the card reads it; how many particles have been made at which time |
| `ParticlePainter` | `Render/ParticlePainter.h` | Memory, moving, sorting and drawing. `ParticleMotion.hlsl` and its neighbours are its shaders |
| `Particles.…` | `Editor/Commands/ParticleCommands.h` | What agents need beside `Asset.Set` |
| `EffectsPanel`, `EffectPictures` | `Editor/Window/Effects` | The page VFX, and the picture in which an effect plays there |

## To make an effect

**In the window** the tab **VFX** below the viewport (`Shift+F5`) shows the effect that was clicked last, in the Content Browser or
as a source in the scene; the pin holds on to one. A double click on an effect, or "Edit in VFX" in Details, goes there. While
none is open the page is empty: a click with the right mouse button, `Shift+A` or the plus adds the first emitter, and that
makes the effect as a file. **New Effect** makes one at any time, which begins with an emitter that works: Fountain, Fire, Smoke, Sparks, Explosion, Dust, Shards, or an empty one.
If a source without an effect is selected, that one gets it. **Put into Scene** adds a source that plays it.

- **At the left it plays.** Drag to look from elsewhere, with Shift to look higher or lower; the wheel goes nearer, a double click
  goes back. The buttons begin again, hold it, slow it down and take the floor away.
- **Below that is its time**: a bar for each emitter, from its delay to its end, with a line for each burst and a paler part in
  which its last particles live on. Drag a bar to let it begin later, its end to make it last longer. Drag on the numbers to look
  at a moment.
- **In the middle each emitter is a card**, with *When a Particle Begins* and *While It Lives*, two lists of modules, and *What It
  Looks Like*. Beside each module is its first value. The plus adds one, the eye switches it off. Modules are dragged along a
  list, into the other one or to another card, and cards change places; with Alt it is a copy.
- **At the right are the values** of what is chosen. The small button before a value says where it comes from: Constant, Random,
  Curve or Parameter. The names above lead back to the emitter and to the whole effect.
- With the whole effect chosen (`Esc`, or a click beside the cards) there are its **Parameters**: numbers, vectors and colours that
  each source and scripts can change. A value whose button says Parameter is taken from one of them. It goes on being so when
  that gets another name; one that is in use cannot be taken away.
- On a narrow page the values take the room of the picture; the button at the right of the header closes them and it is back.

| Keys | |
|---|---|
| `Space`, `Home` | Hold it or go on; from the beginning |
| Arrows, `Esc` | To the next module or card; from a module to its emitter, and to the whole effect |
| `Shift+A` | Add an emitter |
| `Ctrl+C`, `Ctrl+X`, `Ctrl+V`, `Ctrl+D` | Copy, cut, paste and duplicate the emitter or the module, also from one effect to another |
| `H`, `F2`, `Delete` | Switch it off, give the emitter another name, take it away |
| `Alt` and an arrow | Move it up, down, to the left or to the right |

Dragged into the scene it becomes an entity with a `ParticleSource`. While that is selected it plays in the viewport; all
others stand still, `ShownAt` seconds into the effect.

**An agent** creates it with `Asset.Create`, adds with `Particles.AddEmitter` and `Particles.AddModule`, reads with
`Asset.Read`, changes with `Asset.Set` and `Particles.SetModule`, and looks at it with `Render.Screenshot`. `Particles.Modules`
tells every kind of module with a schema of its values.

**A script** (`LUA_API.md`):

```lua
local source = self.Entity.ParticleSource
source:Play()                            -- From its beginning, with the next step.
source:Set("Rate", 40)                   -- A parameter of the effect, for this source alone.
source.IsPlaying = false                 -- Makes no more; what is in the air lives on.
```

**A plugin** has the same `Play` and `Set` in `Engine/Particles/ParticleSource.h`; the example's buoys spray with them.

An effect that happens once, such as an explosion, is a prefab with a `ParticleSource` whose `RemovesEntity` is set:
`World.Spawn` puts it there, and it goes when it is over.

## Modules

| | When a particle begins | While it lives |
|---|---|---|
| Particle | Life | |
| Place | Shape | |
| Velocity | Velocity, Velocity in a Cone, Velocity Outward, Inherit Velocity | Speed Limit |
| Look | Size, Colour, Turn, Spin, Frame | Size, Colour, Spin, Size by Speed, Play Frames |
| Forces | | Force, Drag, Turbulence, Vortex, Attraction, Collision |

They work from the first to the last. Size and Colour in the second list are multiplied with what the particle began with. A
curve there goes along the particle's life; at the start, and for the Rate, along the emitter's Duration.

- **Collision** knows only what the camera sees: the depth and the normals of the picture that is just being drawn. What flies
  behind a wall, or out of the picture, falls through. With `Ground` it is a level floor instead, wherever one looks.
- **A Rate that is random** is one for the source and not another one each second. **Bursts** come again in each round of the
  Duration if the emitter loops; one that would come after the Duration does not come.
- **`SoftDistance`** fades a sprite before it goes into something solid.
- **`MovesAlong`** ties the particles to the source; otherwise they stay behind where it was.
- A source that is scaled makes the effect larger. Gravity stays what it is.
- A lit sprite is lit as if it was round. Mesh particles have all the light, materials and shadows that other meshes have.

## The clock

The particles are not in the scene and not in the game: the game only moves a clock in the component. The renderer moves the
particles to where that clock is, in steps of 1/60 s, when it draws them. So a game without a picture costs nothing for them,
and an effect that nobody sees (`Reach`) is neither drawn nor moved.

Everything about a particle follows from its number, the seed and the time: which number it has, how many there are at a time
(`EmitterSchedule`), and every random value (a hash of number, channel and seed). So a renderer that sees an effect for the
first time begins one longest life earlier and arrives at **the same picture** as one that has been watching all along. A test
compares the two. That does not hold for what depends on where the source or the camera was (`RatePerMetre`, Inherit Velocity,
Collision with what is seen), nor after a source was switched off and on again or was given another rate on the way.

Particle *n* lies in slot *n* modulo the emitter's capacity. The processor knows which slots can be alive, so nothing has to be
counted on the card or read back.

## In a picture

1. Everything solid has drawn its depth. New particles are made, all are moved: `ParticleMotion.hlsl`, which goes through the
   modules as a list of instructions, up to 64 steps at a time.
2. All emitters that need it are sorted from far to near at once, with a radix sort of 4 bits at a time. The key is the emitter,
   then the depth.
3. Mesh particles are written as instances of the ordinary scene, and drawn by it in all later steps.
4. Sprites are drawn with the other transparent things, each emitter at the place of its source (`Layer` as in `2D.md`).

## Limits

| | |
|---|---|
| Particles | of an emitter what its rate and longest life need, or `MostParticles`; about a million at most. Four million in all, a million of them sorted |
| Longest life | 600 s |
| Catching up | 30 s of a picture that did not come; what is older is made anew |
| Order | emitters by their source, not particle by particle: two smokes that go through each other are drawn one after the other |
| Transparent meshes | are not sorted among themselves |

Not there: ribbons, particles that are lamps, emitters that answer to what happens in another one, modules written by the user,
materials made of nodes on sprites. On mesh particles these work; the colour of the particle is in their Vertex Colour node.

## How to add a module

A struct with its `Describe`, a kind in `ParticleModuleKind`, and an `Info` with a function that packs its values, all in
`ParticleModules`; a case in `ParticleMotion.hlsl`. Panel, schema and checks follow. The names of the kinds are in files, so
they stay; new ones come at the end, because the shader counts them.

## Speed

`TestStarter RenderTests "--test-case=How long 100*particles take" --no-skip`, a build for release, 1920 x 1080. On 25 December
2026, on a GeForce RTX 2080 SUPER, 100,417 particles in the picture:

| | Moving and sorting | Drawing |
|---|---|---|
| Sprites that only add light | 0.09 ms | 0.10 ms |
| Sprites, sorted | 0.17 ms | 0.09 ms |
| With turbulence, collision and soft edges | 0.13 ms | 0.18 ms |
| Cubes with shadows | | about 3.2 ms for all steps together |

The aim was 2 ms (`DECISIONS.md`, 12). Large sprites that cover each other cost more than many small ones: each covers its
pixels again.

## Tests

`UnitTests.Particles` works out what the processor knows: schedules, spans, what is refused. `UnitTests.ParticleCommands` makes
effects by commands and on the page VFX, with a mouse and keys that are made up. `RenderTests.Interface` has
pictures of that page. `RenderTests.Particles` draws: that a late viewer sees the same, seeds, order, collision,
soft edges, sheets, growth, and one accepted picture of all starters. Nodes on mesh particles are in `RenderTests.ShaderChanges`.
