# Drum Sequencer

`DrumSequencerModule` (`Source/Modules/DrumSequencer/`) plays eight drum patterns as notes into a kit's Midi In, on its
own BPM or with the transport. It is an engine without a card of its own: it loads, saves, cables and plays with the
default card, but no menu, search or AI suggestion offers it yet ([Hidden](#hidden-for-now)).

## Parameters

| id | What it does |
| :--- | :--- |
| `run` | Off is silent, also with Follow Transport on; every held note gets its note-off. |
| `bpm` | 30 to 300, used when it does not follow the transport. |
| `syncToTransport` | Follow Transport, as in the [Sequencer](modules.md#sequencer-module): beat, tempo, loop and locate come from the song, and a stopped song is silent. |
| `pattern` | 1 to 8. A new pick starts where the playing pattern ends. Starting, locating or wrapping the song's loop also takes the pick. |
| `density` | 50% plays the patterns as drawn, less thins them, more adds hits. |
| `chance` | Multiplies every hit's own chance. |
| `variation` | 0% repeats the pattern; more trades some hits for others on each pass. |
| `swing` | Added to the swing drawn in the pattern, up to a full shuffle at 100%. |

`bpm`, `density`, `chance`, `variation`, `swing` and `pattern` each take a cable on an input channel of their own
(`kModTargets`, append only). Density is one jack that moves every drum. The cables of a hit are read once, on the sample
the hit starts; Pattern's is read at the pattern's end.

## Patterns

A pattern is a `synth::Clip`: the notes with their per-hit settings, the grid, mute and solo per drum, per-drum length
and swing, humanise. The [drum grid](../timeline/drum-machine.md) can therefore edit it as it is. Beside the clip, each
pattern holds a Density and a Chance per drum (`DrumAmounts`, by pitch).

- `setPatternClip(index, clip)` stores a clip after `clipAsDrumPattern` made it fit: it starts at beat 0, belongs to no
  link group, names no file and is 1 to 256 steps long. Note ids are kept, because chance and humanise roll from them.
  A clip that a project could not load again is refused.
- A pattern counts bars of four beats, whatever the song's time signature.
- `setDrumAmounts(index, pitch, amounts)` sets one drum's own amounts.

## The same notes as a clip

`clipNoteEvents` (`Source/Timeline/ClipNoteEvents.h`) turns a clip's notes into playable events: mute, solo, per-drum
length, swing, nudge, humanise, repeat and flam. `TimelineSnapshot::buildFrom` and the Drum Sequencer both call it, and
both resolve chance and conditions with `TimelineSnapshot::notePlays`, so a pattern and a clip with the same notes send
the same events on the same samples. `DrumSequencerMatchesAClip` holds the two together through the real Track In.

## Density and Variation

The rule is in `Source/Timeline/DrumDensity.h`, free of module and clip types. `buildDrumCandidates`
(`Source/Timeline/DrumCandidates.h`) lists, on the message thread, everything a clip might play: the drawn hits, and the
hits that may be added. Each has a threshold, and it sounds when the density reaches it.

- **Drawn hits** have thresholds up to 0.48. Within a drum they are ordered by accent (velocity 120 and up), then the
  strength of their beat, then loudness, so thinning drops quiet off-beats first and accents last. Density 0 is silent.
- **Added hits** have thresholds from 0.52. They land on empty steps, the likeliest first: off-beat eighths, steps that
  echo a hit half a bar or a bar away, steps that lead into a hit. They play at 60% of the drum's average loudness for
  half a step, and at 100% fill half of the drum's empty steps. A drum with no hit that sounds gets none.
- The step they land on is read from the drawn hits (a sixteenth, or finer or triplets when the hits need it), never from
  the grid on screen, so changing the view never changes the sound. Swing on a pattern drawn straight uses the same step.
- A drum's own density is moved by the whole-beat one: `drum + (whole - 0.5)`.
- **Variation** swaps a hit's threshold to the other side of 50% for one pass, by a roll from the pattern's seed, the
  pass number and the hit's drum and place. Weak drawn hits and likely added ones trade most often.

Raising Density only ever adds hits within a pass, and every answer depends on its arguments alone, so live playback and
an offline render agree. The stored clip is never written.

## Playback

`DrumSequencerPlayer` runs on `SequencerClock` in beats. It decides each hit once, when the playhead reaches it, and
keeps the hit's events in a fixed list until they are due: a cable that moves can neither repeat a hit nor split a flam.
Changing a pattern while it plays keeps the position and the notes already decided.

Held notes get their note-off on Run off, bypass, a stopped or located transport, a loop wrap, a clock change and
the first block after `prepareToPlay`. The pass number, which chance, conditions and Variation roll on, keeps counting
through the transport's loop.

The message thread publishes all eight patterns as one table through `LockFreeHandoff`; the audio thread never
allocates, locks or frees. `getPlayback()` gives a card the playing pattern, pass, beat, density and variation, and
`getCandidates(index)` with `drumHitSounds` tells it which hits sound.

## Saved state

The node's `state`: `{"seed": n, "patterns": [{"clip": {...}, "drums": [{"pitch", "density", "chance"}]}]}`. `clip` is
the timeline's own clip format (`Source/Timeline/TimelineDoc/ClipVar.h`) and goes through the same checks. A missing or
damaged pattern loads empty and leaves the others alone.

## Hidden for now

The module is in the factory, so projects load it. The library, replace and cable-drop menus are explicit lists that do
not name it, and `kNonAuthorableModuleTypes` keeps it out of the AI's schema and catalog and refuses it in a model's
answer.
