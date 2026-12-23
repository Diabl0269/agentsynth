#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>

namespace synth {

/** The rendered copy of a frozen track, played into the channel strip that owns this (docs/timeline/freeze.md).
 *
 *  It is a Track Audio node's own playback (`TimelineAudioSourceModule`) running outside the graph: the same clip
 *  reading, tempo following and fades, the same streamer, so a frozen track is one more audio track to everything that
 *  renders audio. It finds its track in the snapshot by the strip's node uuid, which the doc stores as the freeze's
 *  `stripUuid`. With no such track in the snapshot it adds nothing. */
class FrozenPlayback {
public:
    /** `stripUuid` points at the owning strip's uuid buffer, which outlives this. Message thread. */
    explicit FrozenPlayback(const char* stripUuid);
    ~FrozenPlayback();

    /** Audio thread: adds the copy's left leg to `left` and, when given, its right leg to `right`. A block longer
     *  than kMaxBlock adds nothing. */
    void mixInto(juce::AudioPlayHead* playHead, float* left, float* right, int numSamples) noexcept;

    static constexpr int kMaxBlock = 8192;

private:
    class Source;
    std::unique_ptr<Source> source_;
    juce::AudioBuffer<float> scratch_;
    juce::MidiBuffer midi_;
};

} // namespace synth
