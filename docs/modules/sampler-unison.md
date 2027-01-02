# Sampler: unison and glide

The Sampler's Unison, Detune, Blend, Width and Glide wait in the card's **More controls** row. They use the
Oscillator's unison laws (`UnisonVoicing.h`, `UnisonMix.h`); the module itself is in
[`modules.md`](modules.md#sampler-module).

Code: `Source/Modules/Sampler/SamplerUnison.h` (shared maths), `SamplerModuleUnison.cpp` (the knobs, Sample mode and
what a grain copies), `SamplerGrainCloud.cpp` and `SamplerVoicePool.cpp`.

## Controls

| Control | Id | Range | What it does |
|---|---|---|---|
| Unison | `unison` | 1-8 (default 1) | Copies of the sound. 1 is the Sampler without unison, sample for sample. |
| Detune | `detune` | 0-100 cents | How far apart the copies are tuned. |
| Blend | `blend` | 0-100 % | The outer copies' level against the centre. |
| Width | `width` | 0-100 % | How far the copies spread across left and right. |
| Note Glide (captioned Glide) | `sampleGlide` | 0-2000 ms (default 0) | Slides from the last note to the new one. Sample mode, and Granular with Chords off. |

Detune, Blend and Width dim at one copy. Instrument mode has its own Glide (`glide`) on the card, so More controls
does not show this one there. In Granular it dims while Chords is on.

## How each mode copies

- **Sample**: each copy is its own read position. A one-shot copy that reaches its end fades out while the others play.
- **Instrument**: the copies are read positions inside one voice, so Unison does not use up Voices.
- **Granular**: the copies of a grain start together, read the same place and count toward the 24 grains of a cloud.
  A set that does not fit is skipped whole. Grains keep the Unison settings they were born with.

## Level

Copies of one recording start in step, so they add up like one louder copy, then drift apart. The module divides by
the in-step sum at first and moves towards the power sum as they drift: turning Unison up is not a volume knob. A
grain keeps the level it was born with: how much its copies add or cancel is averaged over its whole length and its
first four partials. It is an estimate, so some recordings and settings still come out a few dB off.

## CV inputs

ch19 Unison, ch20 Detune (100 cents per unit), ch21 Blend, ch22 Width, ch23 Note Glide, each read once per block. They
are reached through their knobs; there are no jacks on the card's edge.

## In key

With the Song key switch on, the note is landed first and the copies are detuned around it, so Detune sounds the same
([`pitch-in-key.md`](pitch-in-key.md)).

## Saved projects

A project saved before these controls loads with Unison 1 and Note Glide 0 and plays as it did.
