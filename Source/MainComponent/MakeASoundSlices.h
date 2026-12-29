#pragma once

// Make a sound's "Cut into slices" (docs/timeline/take-comping.md#make-a-sound): where to cut the flattened file, the
// per-slice audio, and the Sampler that holds one slice per key. Each slice file runs kBlendFrames into the next one:
// the Sampler's end fade on one and its attack on the next are the same length and add up to the original, so playing
// the slices back in order sounds like the file they came from. Message thread only.

#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <vector>

class SamplerModule;

namespace synth::makeasound {

/** Frames two neighbouring slices share: the Sampler's fixed fade at the end of a file. */
inline constexpr int kBlendFrames = 64;
/** The first slice's key (C1); slice i sits on kFirstSliceKey + i. */
inline constexpr int kFirstSliceKey = 36;
/** One per key from kFirstSliceKey to the top of the keyboard. */
inline constexpr int kMaxSlices = 128 - kFirstSliceKey;

struct Slice {
    std::int64_t start = 0; // frames in the flattened file
    std::int64_t end = 0;
    bool operator==(const Slice&) const = default;
};

/** The whole of `file`; false when it cannot be read. */
bool readSound(const juce::File& file, juce::AudioBuffer<float>& audio, double& sampleRate);
/** `audio` as a 24-bit WAV at `file`, replacing it. */
bool writeSound(const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate);

/** The frames where a hit starts: a sharp rise in level over what came just before. */
std::vector<std::int64_t> findOnsets(const juce::AudioBuffer<float>& audio, double sampleRate);

/** The slices of `audio`, in order: cut at `edges` (a comp's segment edges), else at its onsets, else at `fallback`
 *  (the beats). Also cut where sound comes back after a long silence, which the Sampler would otherwise end the slice
 *  on. Silent pieces are left out, and neighbours are joined until at most kMaxSlices remain. */
std::vector<Slice> planSlices(const juce::AudioBuffer<float>& audio, double sampleRate,
                              const std::vector<std::int64_t>& edges, const std::vector<std::int64_t>& fallback);

/** What `slice`'s file holds: its frames, then the first kBlendFrames of what follows (silence past the end). */
juce::AudioBuffer<float> sliceAudio(const juce::AudioBuffer<float>& audio, const Slice& slice);

/** The slices one after another with a short gap between: what Listen plays. */
juce::AudioBuffer<float> previewSlices(const juce::AudioBuffer<float>& audio, const std::vector<Slice>& slices,
                                       double sampleRate);

/** Puts `files` (one per slice, in order) on a key each in Instrument mode, set so that velocity 127 notes replay them
 *  at their recorded level and timing. False when they cannot be loaded. */
bool configureSliceSampler(SamplerModule& sampler, const juce::StringArray& files, double sampleRate);

} // namespace synth::makeasound
