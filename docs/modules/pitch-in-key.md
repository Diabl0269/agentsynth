# Pitch in key: the Song key switch

The Oscillator, the Wavetable, the Sampler, Pluck and Mallet have a **Song key** switch beside the name of their Pitch lane. While it is
on, whatever moves the pitch by itself lands on a note of the song key (or of the module's own key), so any random or
moving source stays in tune. The song key itself: [`song-key.md`](../timeline/song-key.md).

Code: `Source/Music/PitchMovementSnap.h` (the maths), `Source/Modules/PitchKey/PitchKeySwitch.{h,cpp}` (the parameters
and the key a block plays in), `Source/UI/Graph/CardWidgets/PitchKeyPill.{h,cpp}` (the pill),
`PitchLandingMarks.{h,cpp}` (the marks), `Source/UI/Graph/ModuleComponent/CardKeyPickers.{h,cpp}` (undo, preview, poll).

## What lands and what does not

The order is: held note, plus what moves by itself, landed on the key, plus what is set by hand.

| Lands on the key | Added after, never landed |
|---|---|
| A cable into Pitch (Sampler), into Octave and Coarse (Oscillator, Wavetable), or into Tune (Pluck, Mallet) | The Pitch, Octave, Coarse, Tune, Fine and Detune knobs, moved by hand or by automation |
| The Sampler's Spread, summed with the cable and landed once | A cable into Fine, and the copies Unison detunes |

- **Allowed notes** are the notes of the key and the held note itself. A held F# in D Dorian stays F# while nothing moves
  it; moved up 3.4 semitones it plays A. A tie goes down.
- **Once, unrounded.** Coarse's cable is not rounded to a semitone first: the landing is what rounds it.
- **The held note** is the MIDI note, or on a poly voice the note read off its Pitch cable (`HeldPitch`). While that cable
  slides between two notes, the note it left stays the held one, so Glide still slides.
- **Pluck and Mallet** read their pitch once, at the strike, so that is where it lands (`PitchKeySwitch::landStrike`).
- **No key, no change.** With no song key and no own key the switch does nothing. Off, the render path is the one from
  before the switch.
- **Fixed rate** (Oscillator) has no note, so the switch does nothing there: it reads "No key", its tooltip says why and
  no mark shows (`PitchKeySwitch::onlyWhile`). In mono the Oscillator's Pitch jack does
  nothing, with or without the switch.
- A changed song key applies from the next block; a sounding note moves the way a stepped cable moves it.

## Parameters

Appended after every older parameter of the module, off for a project saved before them:

| Id | Kind | Meaning |
|---|---|---|
| `songKey` | bool, default off | The switch. |
| `followSongKey` | bool, default on | Follow the song key; off = the own key below. |
| `scaleRoot`, `scale` | choices | The own key. |
| `scaleNotes` | int | The notes of an own scale the list does not have. |

A node stored with a `scale` but no `followSongKey` keeps that scale as its own key.

## The switch

- **Words.** "Song key" while it follows (and while it is off), "Own key" with a key of its own, "No key" (an outline, not
  filled) when it is on and there is no key. The tooltip and the picker name the key.
- **The arrow** fades in inside the pill while the switch is on and opens the key picker with the Follow song key row
  (`FollowKeyPicker`, shared with `FollowKeyField`). A pick is one undo step. With Reduce Motion nothing fades.
- **Where it stands.** On the title of the lane that holds the module's pitch knob, at the right end, the title at the
  left (`attachPitchKey` in `CardBodyPlan.cpp`, `cardbody::laneChromeRectsOf`). It is part of the pitch control, not a cell
  of the layout, so a layout saved before it has it too. The default cards keep their size but for the Mallet, whose one-knob-wide Pitch lane makes it 44 px wider; a custom lane narrower than its title and the pill widens the same way. The titles of that lane grid stand
  4 px higher, so the pill clears the rule. With no lane title to stand on, or a Sync button already there, it is in
  the More row, or in the cell where a layout names it.
- **The marks.** A dashed track round the pitch knob (none on a pitch shown as a fader) while there is a key to land on. The modulation ring runs along it
  and shows the landed pitch at the knob's own scale (`modRingTravel`: a full cable into Coarse moves half its travel),
  measured from the last held note (middle C before the first).
- **Keyboard.** Tab goes switch, arrow, then the lane's first knob. Return presses either; Esc closes the picker and keeps
  the key.
- On a folded macro's face the switch is an ordinary toggle.

## Adding it to a module

Call `addPitchKey(<pitch parameter id>, <semitones per CV unit>)` last in the constructor, `beginBlock` at the top of the
render, pass `activeKey()` to the pitch maths, and `restorePitchKey` after a load. The card needs nothing.

Tests: `PitchMovementSnapTests`, `PitchKeySwitchTests`, `PitchKeyRenderTests`, `PitchKeyPillCardTests`.
