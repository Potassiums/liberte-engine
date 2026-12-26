# The renderer

`SceneRenderer` draws a world: `GatherScene` reads its components into a `RenderScene`, a list of plain values, and `Render`
turns that into a picture. It keeps nothing about entities, so one renderer draws the edited scene, a running game or
something a tool put together. What has to live from one picture to the next (exposure, sizes, timers) is in `ViewBuffers`,
one for each viewport.

## Steps

| | Step | Where | What it does |
|---|---|---|---|
| 1 | Assets | `RenderAssets` | Takes meshes, materials and textures to the card when something first needs them, and again when their file changed. What cannot be loaded is checkered in magenta and said once in the log |
| 2 | Sky maps | `SkyMaps`, `SkyMaps.hlsl` | Only when the sky is another one: a cube, six blurred ones for rough reflections, one for matt surfaces. An atmosphere makes its own cube, when its sun or moon have moved (`ATMOSPHERE.md`) |
| 3 | Skins | `Skin.hlsl` | Moves the vertices of all characters that the camera or a light sees, once for all later steps. `ANIMATION.md` says where the joints come from |
| 4 | Shadow maps | `Cascades`, `Depth.hlsl` | Four for the brightest sun that casts shadows, 2048 pixels a side; one for each spot light, six for each point light, 1024 pixels a side |
| 5 | Depth and normals | `Depth.hlsl` | Everything solid, so that step 7 colours each pixel once |
| 5a | Particles | `ParticlePainter`, `Particle….hlsl` | Moves them, now that there is a depth to collide with, sorts them, and writes those that are bodies as instances. Their depth is added to step 5, and their shadows make step 4 wait until here (`PARTICLES.md`) |
| 6 | Ambient occlusion | `Occlusion.hlsl` | GTAO in three planes with six steps, then a blur of 4 x 4 pixels that stops at edges |
| 7 | Surfaces | `Surface.hlsl`, `Lighting.hlsli` | All light at once. The view is cut into 16 x 9 x 24 cells (`LightGrid`), and a pixel asks only the lamps of its own. Then the haze of an atmosphere before it, which `AtmosphereMaps` has worked out for the camera just before |
| 8 | Sky, transparent things | `Surface.hlsl`, `AtmosphereSky.hlsl` | Transparent parts from far to near, and among them what is flat: `FlatPainter` sorts sprites, squares of tiles, emitters of particles and transparent parts together (`2D.md`) |
| 9 | Exposure | `Exposure.hlsl` | Only with `AutoExposure`: counts how many pixels are how bright, and adapts |
| 10 | Bloom | `Bloom.hlsl` | Smaller and smaller pictures, put together again from the smallest up |
| 11 | Finish | `Finish.hlsl` | Tone curve, then FXAA, then noise of half a step against banding |
| 12 | Interface | `InterfacePainter`, `InterfaceDrawing.hlsl` | What the game shows on the screen (`RenderView::Interface`), in one draw call over the finished picture and in the display's own colours (`INTERFACE.md`). `DrawInterfaces` draws several by themselves, for the editor's paper |
| 13 | Overlay | `Overlay.hlsl` | Only for an editor (`RenderView::Overlay`): draws what is outlined into a mask, then the ground's grid, the line around it with a second colour that goes round (`OutlineClock`) and a glow (`GlowWidth`), faces (`RenderOverlay::Faces`) and any other lines (`Lines`: colliders, what a modelling tool shows) over the finished picture. Each has its own width and says how much of it is seen where something hides it (`Behind`) |

A material with a shader made of nodes (`SHADERS.md`) goes through the same steps with pipelines of its own. In step 7
`Graph.hlsl` takes the place of `Surface.hlsl`: both fill the `Surface` of `Surface.hlsli`, and everything after that is the
same code. In steps 4, 5 and 13 it does so only if the material is cut out.

Light is multiplied with the exposure as soon as it is computed (step 7), so that a sun of 100,000 lux fits into 16-bit
floats as well as a candle does.

## Light

As in glTF: a sun in lux, lamps in candela, one unit is one metre. A white surface that a sun of 3.14 lux hits straight on is
exactly as bright as white on a screen, at an exposure of 0. Each step of `Exposure` doubles that. A test computes a few of
these by hand and compares.

- Surfaces: metallic-roughness with GGX. Light that bounces between microfacets more than once is not lost: a white surface
  in a white world disappears, whatever its roughness (the "white furnace", which is a test).
- A lamp fades to nothing at its `Range`. glTF lamps without one get the distance where 0.005 lux are left.
- Shadows are blurred by `ShadowSoftness` metres, everywhere the same, by 32 comparisons, up to 8 texels of the map. The
  cascades move in whole texels and keep their size when the camera turns, so that edges stand still. What stands between
  the sun and a cascade is drawn into it too. That needs `VK_EXT_depth_clip_enable` and `VK_EXT_depth_range_unrestricted`:
  on a card without them the log warns, and parts of these shadows are missing.
- The sky lights by its picture (`.hdr`, twice as wide as high) or by one colour. Its middle is ahead, along -Z.
- An `Atmosphere` takes the place of that sky and of all suns.

## Limits

| | |
|---|---|
| Suns | 4, one of them with shadows |
| Shadow maps for lamps | 24, the nearest lamps first. The rest shine through walls, and `LampsWithoutTheirShadow` counts them |
| Textures at once | 16,384 |
| Transparent things | throw no shadows and get no ambient occlusion; they are sorted by their middle, so two that pass through each other are drawn wrong |
| Shadows | are drawn anew for each picture, also those of lamps that never move |
| Objects | the processor's time grows with their number, see below. Culling and drawing by the card are for the finish (milestone 12) |

Not there: decals, depth of field, motion blur, reflections of what is in the scene. Haze comes only with an atmosphere.
Global illumination is milestone 9, ray tracing 10 (`DECISIONS.md`, 12).

## Tests

`RenderTests` draws without a window, with Vulkan's validation layers, and fails on a single message of theirs.

- *Worked out*: what can be computed is, and no picture is needed: the furnace, light units, exposure, the order of
  transparent things, that the same scene gives the same picture twice, that odd sizes and numbers that are none do no harm.
- *Looked at*: `tests/References`, compared pixel by pixel. They are from a GeForce RTX 5070. Cards filter textures seen at a
  flat angle differently, so on others pictures with textures may differ in 5 % of their pixels (`Stage::WithTextures`).

Characters, the atmosphere, sprites and particles have their own (`ANIMATION.md`, `ATMOSPHERE.md`, `2D.md`, `PARTICLES.md`).

`tests/Assets/Showcase` has every feature of a glTF material and light once. `tools/MakeShowcase.py` makes it.

## Speed

A build for release, with nothing else running:

```
cd build/windows/bin/Release
TestStarter RenderTests --test-case="*1920*" --no-skip
```

It draws 1920 x 1080 while the camera moves. On 23 December 2026, on a GeForce RTX 5070 and a Ryzen 7 7800X3D:

| Scene | Parts in the picture | A picture | 99 of 100 within | Processor | Card |
|---|---|---|---|---|---|
| Showcase | 16 | 1.2 ms | 2.3 ms | | 1.2 ms |
| A hundred of them: 3.6 million triangles, 314 lamps, 24 of their shadow maps | 1,093 | 1.6 ms | 3.3 ms | 1.1 ms | 1.5 ms |
| With 20,000 boxes more | 11,393 | 7.7 ms | 11.8 ms | 7.6 ms | 2.3 ms |

60 pictures a second leave 16.7 ms for each. While other programs kept the processor busy, the last scene took 9 to 10 ms.

The whole of the editor's window with a project of your own, 3840 x 2160, at rest and while somebody flies through it:

```
MEASURE_PROJECT=<folder of a copy> TestStarter RenderTests --test-case="How long the window takes*" --no-skip
```

On 24 December 2026, with a scene of 60 entities, clouds, shadows and three lamps, flying:

| Build | A picture | 99 of 100 within | Of that the interface | The most on the card |
|---|---|---|---|---|
| Release | 4.1 ms | 4.5 ms | 0.3 ms | Occlusion 2.2 ms, surfaces 0.5 ms |
| Debug | 7.9 ms | 8.3 ms | 2.5 ms | the same |

## How old a picture is

A quick picture is not yet a new one. Pictures that are done before the screen wants them wait in a row, and whoever asks for
the mouse and only then finds the row full shows where the mouse was. `Swapchain::WaitForScreen` comes first instead: it waits
until the screen shows the last picture, then the mouse is asked, then the next picture is made. In a hidden window what one
sees was 84 ms old before that, five pictures of a screen with 60 of them a second, and is 16 to 18 ms old with it, with as
many pictures as before ("Whoever waits for the screen first…"). `ScreenPace` allows one or two pictures more where the
screen would otherwise show some twice, and tries again with fewer after a rest.

- It needs `VK_KHR_present_wait`. Without that it is as it was before.
- The numbers are from a hidden window, which the driver shows at a pace of its own. With a window on the desktop Windows may
  need a picture more. That has not been measured.

## How to add

- **To a material**: a field in `Material` with its line in `Describe`, one in `MaterialData` (`SharedTypes.hlsli`, which C++
  and HLSL both read), `RenderAssets::AddMaterial`, and `GetSurface` in `Surface.hlsl`. If glTF has it:
  `GltfFile::ReadMaterial` and the showcase. For nodes: an input of the Output (`ShaderNodes.cpp`, `Writer::WriteOutput`) and
  what `ShaderGraphOf` makes of it.
- **A step**: a shader with a line `AddShader` in `engine/CMakeLists.txt`, a `ComputePass` or `ScreenPass`, and its place in
  `SceneRenderer::Render` between `Timer.Begin` and `Timer.End`, so that it shows up in the measurement.
- **A kind of light**: a component, `GatherScene`, `LightFrom` in `Lighting.hlsli`, and `Cascades` if it casts shadows.

NVRHI's rules that are easy to miss: register numbers are used once in a whole pipeline, whatever their space; push constants
are set again after every `setGraphicsState`; the order of an input layout is the order of locations in the vertex shader.
