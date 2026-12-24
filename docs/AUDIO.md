# Sound

Sounds from files, in space and without a place, put together in volume groups. The same components serve games in space and
flat ones. miniaudio reads the files and opens the speakers; its types stay inside `Engine/Audio`. Everything between is our
own code.

## Parts

| | Where | |
|---|---|---|
| `SoundSource`, `SoundListener`, `AudioSettings` | `Audio/AudioComponents.h` | The components, and what a project says: volume, groups, how many at once |
| `Sound` | `Audio/Sound.h` | The asset: a WAV, FLAC or MP3 file |
| `AudioAccess` | `PluginApi/AudioView.h` | How a game's code plays something by itself. Systems and plugins get it in every step |
| `AudioWorld` | `Audio/AudioWorld.h` | All sounds of one game: where they are, how loud that makes them, which of too many are heard |
| `AudioMixer` | `Audio/AudioMixer.h` | Adds them up into left and right, and measures what comes out. Knows no places and no entities |
| `Speakers` | `Audio/Speakers.h` | Plays what mixers make. The only way to a device, with `AudioDevice` |
| `SoundDecoder`, `SoundStream` | `Audio/` | Read a file, and read a long one while it is played |
| `SoundDesk` | `Editor/Audio/SoundDesk.h` | What is heard of the editor |
| `SoundCheck` | `Editor/Audio/SoundCheck.h` | What a scene would sound like, in numbers |

## To make something sound

- **Files** in the project's folder are assets of the kind Sound, whatever their rate. More than two channels become two. A
  sound is read whole and held if it is short, and streamed if it is longer than 10 s; its `Reading` can say which. A
  streamed one costs next to no memory, a held one 192 KB for each second and channel.
- **A `SoundSource`** is what an entity has with it: the hum of a machine, the music of a level. It is played from the
  beginning of the game if its `IsPlaying` is set. In space it comes from where the entity is; with `IsInSpace` off it is the
  same everywhere, and needs no `Transform`.
- **What only happens**, a shot, a click, is played by the game's code with `AudioAccess::Play`, at a place or without one.
- **A `SoundListener`** is where the game is heard from. Without one it is the camera, as the picture has it.

An agent does it with `Component.Add` and hears it with `Sound.Check`, which says for a scene that is not played what it
would sound like: how loud on each side and in each group over time, when each sound begins and ends, and what is probably a
mistake. With a `Path` it saves what it heard as a WAV file. In a running game `Sound.Read` says what is played now,
`Sound.Levels` how loud it was, and `Sound.SetGroup` changes a group.

## A game's code

```cpp
SoundHandle shot = step.Audio.Play({.Sound = m_Shot, .At = muzzle, .Volume = 0.8f});
if (!step.Audio.IsPlaying(m_Alarm)) …
step.Audio.SetGroupVolume("Music", 0.3f, 2); // Within two seconds.

source.Play();             // A SoundSource, from its beginning.
source.IsPlaying = false;  // Ends it, within its FadeSeconds. The game sees it turn false when the sound is over.
```

- A handle belongs to one game. A component is the right place for it: a new game begins with a new copy of the scene, so it
  is empty then. A member of the plugin would keep it into the next game.
- **The system "Sound" is the last of a step.** What the systems before it play begins with that step. Whoever comes after it
  is heard one step later. A system of a plugin that says neither `After` nor `Before` comes at the end: give it `.Before =
  "Sound"`.
- `Prepare` reads a sound before it is needed. What the scene's sources name is read with the first step.
- Footsteps: `Animator` tells the events of its clips (`ANIMATION.md`), and a script plays a sound for each in its
  `OnEvent`, a system by reading them there. Scripts call the same functions under `Sound` (`LUA_API.md`).

## How loud

The volume of a sound is a product: its own, its fade, its group, everything (`Audio.Volume`, which a game calls "Master"),
and what its distance leaves. Up to `Near` that is all of it, from `Far` on nothing. Between them, `Natural` halves it with
each doubling of the distance, as in the open, and is led to nothing towards `Far`; `Linear` goes down evenly.

Left and right follow from the direction. The sum of their squares stays the same, so nothing gets louder or softer while it
passes; straight ahead each side has 0.71 of it. What is closer than `Near` moves towards the middle, so a sound that goes
through the listener does not jump. Only the direction to the side counts: there is no difference between front and behind,
above and below.

**Flat games**: how far things lie behind each other does not count, and right is +X. A scene is flat if its `PhysicsRules`
say so, or, without any, if its camera looks along -Z without perspective. `Near` and `Far` then begin at the middle of the
picture. A game that wants no distance at all turns `IsInSpace` off.

**Too many**: `Audio.MostSounds` (64) are heard at once. Of more, those with the lower `Priority` are left out first, and of
equal ones the softest, so mostly the farthest. They go on unheard, and come back in the right place when there is room. One
that is heard already counts for a quarter more, or two that are as loud would take turns. Sounds below -80 dB, and those
beyond their `Far`, are not mixed and take nobody's place. Music wants a higher `Priority`.

**Too loud**: when everything together would be louder than a file can be, all of it is turned down just before, only as far
as it takes, and comes back within a second. `TurnedDown` in the levels says when that happens. What is not too loud is not
changed: a sound with volume 1 and 48000 samples a second comes out bit for bit.

## A game's time

All of it goes by the steps of the game. A step of 1/60 s mixes 800 frames, whether anybody hears them or not, and what a
game is told about its sounds comes from its steps, never from the speakers. So without speakers the same game gives the same
samples to the last bit, and a test, or `Sound.Check`, needs neither time nor a device. The mixer works in blocks of 32
frames; volumes and places move in straight lines across a step.

With speakers, they do the mixing, exactly when they need more, with what the game has said by then. When the game is late,
held or too slow, its sounds go on without a gap.

- **Paused**, everything fades within 10 ms and goes on from the same place. Single steps are silent.
- **Stopped**, by the game or because an entity is gone, a sound fades within 10 ms, so it does not click.
- A game in the editor that is slower than its time sounds as it should but runs behind; sounds that its code plays come late
  then.

## What may be heard

**Nothing here opens a device unless it is told to.** `AudioWorld` and `AudioMixer` have no way to do it; only whoever makes
`Speakers` has.

| | |
|---|---|
| `editor` with its window | plays aloud: the game that is played, and what is listened to. `Play with Sound` in the menu Game turns the game off |
| `--headless`, `--mcp`, `--hidden` | silent. `--sound` allows it. Without it `Sound.Play` says so |
| Tests | silent whatever they do. `TestStarter` and the test programs set `ENGINE_NO_SOUND`, with which no device is opened, not even in the editors they start |

The speakers are only open while there is something to hear, and five seconds longer. When a device is unplugged, or there is
none, the game goes on, `Sound.Read` says why it is silent, and it is tried again every three seconds. All of that is on a
thread of its own.

A game that is simulated is heard from its own listener or camera as well, not from where the viewport flies.

Lines and icons for sources are in the viewport like those of lamps: the inner circle is `Near`, the outer one `Far`.

## Limits

| | |
|---|---|
| Files | WAV (8 to 32 bits, also floating), FLAC, MP3. **No OGG**: see below |
| Length | 24 hours streamed, 5 minutes held |
| Rate | 1,000 to 384,000 samples a second. Everything is mixed at 48,000 |
| Sounds at once | 256 heard, 4096 begun |
| Groups | 32, none inside another |
| Pitch | 0.05 to 16 |
| Output | Left and right. No surround, and no difference between front and behind |
| Delay | 2.7 ms in the mixer, and what the device takes, which was not measured |
| Damaged files | give a message or play as far as they can be read. A streamed file that is gone while it plays goes silent |

**Not there**: echo and rooms, walls that muffle, the Doppler effect, filters, recording. None of them is in the brief. The
mixer is one function for each sound and one for each group, so an effect of a group would have a clear place.

**OGG Vorbis** would need a decoder more: `stb_vorbis` (public domain or MIT, one file, from the same people as `stb_image`),
or Xiph's `libogg` and `libvorbis` (BSD, two libraries). miniaudio can use either. The work is a day at most: an entry in
`Dependencies.cmake`, one more backend in `SoundDecoder`, the ending in the importer, and tests. The user has to agree to the
library first.

**An exported game is silent for now** because `runtime` does not play games yet. It will need one `Speakers` and one call,
`Play(game.Audio().Mixer())`.

## Tests

`UnitTests.Sound` has files and the mixer, `UnitTests.Audio` whole games, `UnitTests.SoundCommands` what agents and people do
in the editor. All of them look at the samples: how loud each side is at a distance, that a loop has no seam, that nothing
clicks (no step from one sample to the next that the sound does not have itself), that the same comes out twice, however it
is cut into pieces. The tones are calculated in the tests; `tools/MakeSoundSamples.py` writes the short FLAC and MP3 files
bit by bit into `tests/Unit/SoundSamples.h`. `Speakers` are tested with a device that is only pretended.

`python tools/MakeSoundRoom.py <new folder> <editor.exe>` makes a project to listen to.

`RenderTests.Interface` has a picture of the window with a source, `WindowSound.png`, which was looked at.

## Speed

A build for release, `TestStarter UnitTests --test-case="What sound costs" --no-skip`, on 24 December 2026, on a Ryzen 7
7800X3D that had other work to do as well. A step is 1/60 s, so 16.7 ms long:

| Scene | |
|---|---|
| A step without a sound | 0.005 ms |
| 64 sounds with 48000 samples a second, at their own speed | 0.11 ms, at most 0.26 |
| 64 sounds at another speed, or with another rate, like 44100 | 2.0 ms, at most 2.8 |
| 64 sounds three times as fast | 5.1 ms, at most 7.2 |
| 1000 sounds at another speed, of which 64 are heard | 2.2 ms, at most 3.7 |
| 8 streamed WAV files, read in the step itself | 0.02 ms, at most 3.2 |

With speakers, nearly all of it is on their thread and not in the step, and so is the reading of streamed files. Whoever has
many sounds at once saves the most with files that have 48000 samples a second.
