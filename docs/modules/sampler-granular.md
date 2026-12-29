# Sampler: Granular mode

The Sampler's `Granular` mode reads a cloud of short windowed grains from the loaded sample. This page covers the
grain engine and its motion controls; the module itself (loading, gate precedence, persistence) is in
[`modules.md`](modules.md#sampler-module).

Code: `Source/Modules/Sampler/SamplerGrainCloud.{h,cpp}` (one cloud: the pool, the spawn clock, the windows),
`SamplerChordVoices.{h,cpp}` (one cloud per held note) and `SamplerModuleRender.cpp` (the per-sample loop).

## The cloud

- **Pool**: 24 grains per cloud, preallocated. A grain spawns every `sampleRate / density` samples while the gate is
  open or a release is still fading; when the pool is full the new grain is dropped. With Unison up each grain is a
  set of copies that counts toward the 24, and a set that does not fit is dropped whole ([unison](sampler-unison.md)).
- **Where a grain reads**: around the `start` point of the file (plus Start CV), whatever `end` is, scattered by `spray`
  over the `[0, end]` span, never from or past `end`; positions wrap rather than clamp, so spray near either end keeps
  scattering. `reverse` reads each grain backwards.
- **Level**: the cloud is scaled by `1/sqrt(density x grainSize)` so loudness stays about the same as it thickens,
  then hard-limited to [-1, 1].
- **Start and release**: a 64-sample ramp opens the gate. Closing it (Note-Off, All Notes Off, the Trigger falling)
  fades the cloud out in a straight line over 30 ms (`kGranularReleaseSeconds`), with grains still spawning under the
  fade, so the fade is the sound and not only the last grains' tails. A note during the release ramps back up from
  where the level is. The Release knob belongs to Instrument mode and does not apply.

## Motion controls

All appended after `mono` (saved projects keep their parameter order). On the card, Pitch Spread (captioned Spread) is
in the Pitch lane, Scan in the Shape lane, Chords in the mode row, and Grain Shape and Stereo Spread in the More row. All five dim unless Mode is Granular and keep their places, so a mode switch
never resizes the card.

| Control | Id | Range | What it does |
| :-- | :-- | :-- | :-- |
| Grain Shape | `grainShape` | Hann, Smooth, Sharp (default Hann) | The grain window. Smooth is a Blackman window (softer edges), Sharp rises over the first 5 % and falls away (a plucked, rhythmic grain). Each shape is scaled to Hann's energy, so switching keeps the loudness. Captured when a grain spawns. |
| Pitch Spread | `pitchSpread` | 0-12 st (default 0) | Each new grain gets a random pitch offset within +-spread. |
| Stereo Spread | `stereoSpread` | 0-100 % (default 0) | Each new grain gets a random pan within +-spread, constant power (`L = sqrt(1-p)`, `R = sqrt(1+p)`, exactly 1 / 1 at the centre). |
| Scan | `scan` | -200 to +200 % (default 0) | Moves the grains' read centre through Start..End at that fraction of the recorded speed while the note sounds, wrapping inside the region; negative runs backwards. 0 holds: sweeping back to 0 freezes the cloud wherever the scan got to. Each note starts again from Start. |
| Chords | `chords` | on/off (default on) | Each held MIDI note plays its own cloud. See below. |

Pitch Spread, Stereo Spread and Scan have CV jacks (ch16-18), reached through their knobs (`knobOnly`, no gutter
jacks): Pitch Spread and Stereo Spread are read when a grain spawns, Scan every sample.

The pitch and pan draws come from a second random generator drawn only while their spread is above 0, so with both at
0 the spray positions, and so a saved project's render, are exactly what they were before these controls existed
(`SamplerGranularGoldenTests` pins it).

## The grain picture

While Granular plays, the card's wave shows every grain as a soft lens: its place is where it reads in the file, its
length how much of the file it reads (at least 3 px), its height its pitch (an octave up or down reaches the edge,
further stays there), its brightness how loud it is now, its colour its side (violet left, text colour centre, amber
right). The wave dims behind the grains, a shade shows Spray's reach, and each held note has a read line in place of
the playhead. Under Unison one set of copies is one lens with a faint shadow above and below: apart by the detune,
tinted by how wide the copies sit. Brightness follows the grain's window and its note's envelope, not the Level knob.

- **Feed** (`SamplerGrainFeed.h`): the audio thread queues one birth per spawn (512 entries, dropped when full) while a
  view is attached, and publishes each voice's level and read centre, the region's end, Spray (both after CV) and a
  sample clock once per block. No allocation or lock, no extra random draw: the sound is the same watched or not.
- **Clock**: the picture runs one block behind the engine, so a large audio buffer's grains appear one after another.
- **Motion**: grains fade and grow in and out, and stay at least 160 ms; a note's read line and its Spray stretch ease
  in and out with it. 30 frames a second only while something
  sounds; none when silent, off screen or in another mode, and none after the engine stops publishing for 0.3 s. At
  most 96 lenses are drawn, the loudest. Under Reduce Motion (or Animations off) a grain appears at one size and
  brightness and leaves without a fade, for at least 250 ms; its reading dot still moves.
- **Painting**: the card's live layer, under the modulation rings, so a frame re-renders nothing
  ([`rendering.md`](../layout/rendering.md#modulation-rings-draw-over-the-cards-picture)). The Start and End handles
  and the Start-past-End notice are drawn again on top. The picture is display only and adds no Tab stop.

## Chords

Chords play when Mode is Granular, Chords is on, no Trigger cable has been seen and MIDI drives the module (a MIDI
cable is wired or a note has arrived). Otherwise, as before, there is one cloud: every Note-On retriggers it at the
last note's pitch.

- Up to 8 held notes, each its own 24-grain cloud with its own envelope (the same 64-sample start and 30 ms
  release), grain clock and scan. The same
  note reuses its voice; a ninth note takes a silent voice, then the oldest releasing one, then the oldest held one.
  A taken voice keeps its envelope and its sounding grains, so the steal does not click.
- Pitch, Fine, Root Note and the Pitch and Fine CV apply to every voice; the status bar counts the held voices.
- The voices sum incoherently: the sum is scaled by `1/sqrt(max(1, sum of voice envelopes))`, exactly 1 for one note
  and continuous as voices fade in and out.
- Switching Chords, the mode or patching a Trigger mid-note never clicks: the voices fade out with their own
  envelopes while the single cloud fades in on a still-held note, and the other way round.

**Old projects**: a Sampler saved before Chords existed has no `chords` key. On the trusted path (a project, undo,
a preset, a snippet, a plugin host's state blob) it restores Chords off, so it plays one cloud as it did
(`applyStoredParamDefaults` and `setStateInformation`, as the ADSR's Velocity). A model-authored patch keeps the
default, on.
