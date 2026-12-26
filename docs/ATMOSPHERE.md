# The atmosphere

An `Atmosphere` on an entity makes the sky of a place, a date and a time, and all light that comes from it: sun, moon with
its phase, stars, thin clouds high up, and the haze before what is far away. It takes the place of a `DirectionalLight` and
a `Sky`; while there is one, those of the scene are not used.

## Parts

| | Where | |
|---|---|---|
| `Atmosphere` | `Sky/Atmosphere.h` | The component, and its clock |
| `Heavens` | `Sky/Heavens.h` | Where sun, moon and stars stand |
| `Air` | `Sky/Air.h` | What the air does to light, in small tables on the processor |
| `DaylightMaker` | `Sky/Daylight.h` | The light that falls on the scene, the eye's adaptation, and all the graphics card needs |
| `Air.hlsli` | `Render/Shaders` | The formulas of the air, included by C++ and HLSL, so that light and picture have the same sky |
| `AtmosphereMaps` | `Render/AtmosphereMaps.h` | The tables on the card, the sky as a cube, the haze before a camera |

## Time and place

- `Time` is the hour by the sun of the place, so there are no time zones and no longitude. `Latitude` and the date say how
  high the sun gets; `North` turns the whole sky.
- `Speed` moves the clock while a game runs, in its steps. After midnight comes the next day, and with it another moon.
  Everything follows from the clock alone, also where the clouds are, so the same moment always looks the same. Only the
  twinkling of the stars goes by how long a view has been drawn; a single picture shows them still.
- Without `MoonFollowsDate` the moon's shadow and its place are two things: `MoonPhase` says how it is lit, whatever the sun
  does, and `MoonBehind` how far it is behind the sun on its way.
- `WithSunAt` is the way back, for whoever turns the sun by hand: the clock goes to when the sun is so high, on the same side of
  noon, and north turns. The latitude only moves as far as it must.
- Formulas: the short ones of the Astronomical Almanac, good to a hundredth of a degree for the sun and a third of one for
  the moon. Air does not bend the light here, so the sun sets some minutes earlier than in an almanac.
- `Atmosphere.SetSun` finds the time for a height of the sun, `Atmosphere.Read` tells where everything stands.

## How the sky is made

The method is that of Hillaire 2020, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique".

| | Table | Size | Made anew |
|---|---|---|---|
| 1 | How much light comes through the air, by height and direction | 256 x 64 | when the air changes |
| 2 | Light that was scattered more than once | 32 x 32 | when the air changes |
| 3 | The sky all round | 256 x 128 | when sun or moon move |
| 4 | That sky with its clouds as a cube, and blurred for reflections and matt surfaces (`SkyMaps`) | 128 | when sun or moon move |
| 5 | Haze: for 32 x 32 directions of a camera and 32 distances, the light it adds and how much comes through it | 32 x 32 x 32 | for each picture |

The sun, the moon, the stars and the clouds are drawn into the picture for each pixel (`AtmosphereSky.hlsl`).

- **Colours.** The numbers for air and ozone are fitted to what the whole spectrum of sunlight becomes on its way. The usual
  ones, for three single wavelengths, let ozone swallow four times too little red, and dusk turns violet.
- **Haze** of 1 is a clear day on which one sees 60 km. The more there is, the more it is made of droplets instead of dust:
  grey, not brown.
- What is far away fades into just the sky that is drawn behind it. Nearly at the horizon both are looked up two degrees
  higher, because the air alone would have a dull band there.

## The light

- One light with shadows: the sun's or the moon's, whichever is stronger, less by as much as the other one has. When one
  takes over from the other there is none, so no shadow ever jumps. Sunlight fades out over the last two degrees.
- **Adaptation.** A moonlit night has less than a hundred thousandth of the light of a day. An eye gets used to that, and so
  does this: everything is made brighter by one factor, by a curve that goes from noon to a quarter of its brightness in
  moonlight. So `PostEffects` needs no other `Exposure` at night, and lamps outshine the moon. At 0 the light is what it is,
  for scenes with `AutoExposure` or lamps in real units.
- At night the sky is drawn darker than the light that comes from it, or it would look like a sky of the day.

## Limits

| | |
|---|---|
| Atmospheres | One. Of several the first one in the outliner is used |
| Haze | Up to mist, 3 km. The method becomes too dark in thicker air. For fog raise `Distance`, which brings the haze closer |
| Height | Everything is seen from the ground. A camera may go up some kilometres: its haze gets thinner, its sky stays |
| Shadows | Mountains and towers throw none through the haze, so there are no shafts of light |
| Clouds | One thin layer. They throw no shadows and do not dim the sun |

Not there: thick clouds one can fly through, rain, eclipses, planets, the real constellations.

## Speed

With a clock that runs, so that the whole sky is made anew for each picture, in the Showcase at 1920 x 1080 on 23 December
2026 (`RENDERER.md` says how to measure; other programs kept the computer busy, which the times of the card hardly notice):

| | GeForce RTX 5070 | The processor's Radeon |
|---|---|---|
| Tables, cube and blurring | 0.13 ms | 2.6 ms |
| Haze | 0.02 ms | 0.05 ms |
| Drawing the sky, more than a picture of one | 0.01 ms | 0.5 ms |

It adds about 0.1 ms to the processor's work. When the clock stands, only the last two are left. A change of the air itself
costs four milliseconds of processor time, once.

## Tests

- `UnitTests.Sky`: sun and moon against dates of the almanac (solstices, an equinox, three eclipses), the clock over the ends
  of months, years and a leap day; that the air adds no light; that no light jumps through whole days at four latitudes.
- `RenderTests.Atmosphere`: the sky on the card against the one computed on the processor; haze against its formula; sun and
  moon by their place, size and lit side; a clock that runs from sunset into moonlight, picture by picture; every setting at
  its limits; and seven references, from noon to stars.
- `UnitTests.AtmosphereCommands`: the commands, saving, and the clock in a game.
