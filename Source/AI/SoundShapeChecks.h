#pragma once

// Checks on the SHAPE of an AI response, run on its parsed JSON: not "is it valid" (validatePatch and
// the plan validator answer that) but "does it do what the words asked for". Pure functions over a
// juce::var response root (patch keys plus a sibling "timelineOps" list), so the unit tests and
// Tools/AIEvalHarness score a response without a graph or a model.

#include <juce_core/juce_core.h>

namespace synth::soundshape {

/** A verdict plus a short reason: why it passed, or the first thing that is wrong. */
struct ShapeCheck {
    bool pass = false;
    juce::String reason;
};

/** A plucky sound: some envelope (an addInstrumentTrack op's, or an ADSR node's) with sustain <= 0.01, decay <= 0.5,
 * attack <= 0.02. */
ShapeCheck checkPluck(const juce::var& response);

/** A modulation from an envelope (a track's envelope id, or an ADSR node of the response or `existingPatch`) onto a
 * Filter's cutoff. */
ShapeCheck checkFilterEnvelope(const juce::var& response, const juce::var& existingPatch = {});

/** "make the bass wobble" on a patch that already has the sound: the response adds no track and an LFO modulates the
 * cutoff of a Filter that is already in `existingPatch`. */
ShapeCheck checkWobbleExisting(const juce::var& response, const juce::var& existingPatch);

/** checkFilterEnvelope plus: the Filter is the 24 dB low-pass with resonance >= 60% of its range and the envelope's
 * sustain <= 0.3. */
ShapeCheck checkAcid(const juce::var& response, const juce::var& existingPatch = {});

/** A Sequencer or Poly Sequencer wired to an addInstrumentTrack op's `instrumentId` plays through a MIDI cable, so the
 * connection is rewritten to the MIDI sentinel (`srcPort` and `dstPort` -1) when it names a port >= 0 (the cable would
 * otherwise be dropped), and the sequencer gets `run` 1 in its params when it states none (it is silent while Run is
 * off). Returns a repaired copy and appends one plain-words line per repair to `notes`; any other response comes
 * back unchanged. */
juce::var repairSequencerWiring(const juce::var& response, juce::StringArray& notes);

/** One player per part: when a Sequencer or Poly Sequencer node is wired to an addInstrumentTrack op's `instrumentId`
 * and the same response also places clip notes (placeClips) or a MIDI clip (placeMidiClip) on that track, by name or
 * by `{"index": N}`, returns a copy of `response` without those notes (placeClips) or ops (placeMidiClip) so the part
 * plays once. `existingTrackCount` = the timeline's tracks other than Automation, which an index counts first. One
 * plain-words line per track fixed is appended to `notes`; a response that doubles no part comes back unchanged. */
juce::var dropDoubledClipNotes(const juce::var& response, juce::StringArray& notes, int existingTrackCount = 0);

/** Makes short patterns play, on a response with any "song" already expanded: a pitch no drum plays on an added Drum
 * Kit track moves to the drum named by the track or `request` (else the kick), and back-to-back sub-bar clips of one
 * placeClips are joined. Returns a copy with one plain-words `notes` line per repair, or `response` unchanged. */
juce::var repairNotePatterns(const juce::var& response, const juce::String& request, juce::StringArray& notes,
                             int existingTrackCount = 0);

/** When `request` asks for accents (accent, accented, accents, punchy, groove), every Sequencer or Poly Sequencer in
 * `response` that carries step `state` must have step velocities spanning at least 20. Fails with a plain-words
 * reason (the plan note) when one is flatter; passes when accents were not asked for or the spread is there. */
ShapeCheck checkAccents(const juce::var& response, const juce::String& request);

/** Whether a drum or bass pattern would play: the response adds at least one track, and each added track gets clip
 * notes in clips of at least one bar (4 beats) each, at least 4 notes in all, and only kit pitches on a Drum Kit
 * track. With `fourOnTheFloor`, a Drum Kit clip must also have a kick on beats 0, 1, 2 and 3. Pass the response with
 * any "song" already expanded. */
ShapeCheck checkPattern(const juce::var& response, bool fourOnTheFloor = false);

} // namespace synth::soundshape
