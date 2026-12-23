#pragma once

// What "Make a sound" turns a flattened clip into (docs/timeline/take-comping.md#make-a-sound): the panel's ways, the
// Sampler set up for grains and the looped instrument, and that Sampler heard offline for the panel's Listen and for
// the render tests. Message thread only.

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <vector>

class SamplerModule;

namespace synth::makeasound {

/** In the panel's tile order. NewClip is a plain audio track: no Sampler. */
enum class Kind { Grains, Looped, Slices, NewClip };

/** The note the flattened sound plays at as recorded: MIDI 60, C3 in the app's note names. */
inline constexpr int kRootKey = 60;

/** Loads `wav` into `sampler` and sets its mode: Granular with a slow scan through the sound for Grains, Instrument
 *  with the whole file looped on every key for Looped. False when the file cannot be read. Call before the module
 *  joins a graph, so an undo snapshot already holds the file. False for Slices (MakeASoundSlices) and NewClip. */
bool configureSampler(SamplerModule& sampler, const juce::File& wav, Kind kind);

/** The words the panel and the track use for each way. */
juce::String title(Kind kind);
juce::String trackNameSuffix(Kind kind);

/** A stereo run of `pitches` (MIDI notes), each held `holdSeconds` and followed by `tailSeconds`, played by a Sampler
 *  set up as `kind` from `wav`, at `sampleRate`. Empty when the file cannot be read. */
juce::AudioBuffer<float> renderNotes(const juce::File& wav, Kind kind, const std::vector<int>& pitches,
                                     double sampleRate, double holdSeconds = 1.0, double tailSeconds = 0.5);

} // namespace synth::makeasound
