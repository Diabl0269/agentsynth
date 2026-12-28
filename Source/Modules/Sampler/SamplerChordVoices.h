#pragma once

// The Sampler's Granular chords: one grain cloud per held MIDI note.

#include "Modules/Sampler/SamplerGrainCloud.h"
#include <bitset>
#include <cstdint>

namespace synth::sampler {

class GrainFeed;

/** How long a Granular note (the one cloud or a chord voice) takes to fade out once released. */
constexpr double kGranularReleaseSeconds = 0.030;

/** What every chord voice shares for one output sample. `spawn.increment` is ignored (each voice has its own). */
struct ChordFrame {
    const float* srcL = nullptr;
    const float* srcR = nullptr;
    int sampleFrames = 0;
    GrainSpawn spawn;
    float density = 20.0f;
    double sampleRate = 44100.0;
    double semisWithoutNote = 0.0; // pitch + fine (+ CV) - root note
    double rateRatio = 1.0;        // source rate / engine rate
    bool reverse = false;
    bool emptyRegion = false;
    double scanStep = 0.0;    // frames the scan offset moves per sample while a note sounds
    float releaseStep = 1.0f; // envelope fall per sample of a released voice
};

/** Up to kMaxVoices held notes, each its own cloud, envelope, grain clock and scan offset. Audio thread only. */
class ChordVoices {
public:
    static constexpr int kMaxVoices = 8;

    /** Silences every voice at once (no fade). */
    void reset() noexcept;
    /** Starts `note` (fading in), reusing its voice if it has one, else a free voice, else stealing the oldest. */
    void noteOn(int note) noexcept;
    /** Fades out every voice whose note is not in `held`. */
    void releaseNotesNotIn(const std::bitset<128>& held) noexcept;
    /** Fades out every voice. */
    void releaseAll() noexcept;

    int heldCount() const noexcept;
    /** True when `note` has a voice that is still held (not releasing). */
    bool isHeld(int note) const noexcept;
    bool anySounding() const noexcept;
    /** Scan offset (frames) of the newest held voice, else of the newest sounding one; 0 when silent. */
    double newestScanOffset() const noexcept;

    /** Renders one sample of every sounding voice into `left`/`right`, each weighted by its envelope; returns the sum
     *  of the envelopes (the caller's loudness normaliser). */
    float render(const ChordFrame& frame, juce::Random& spray, juce::Random& motion, float& left,
                 float& right) noexcept;

    /** Voice i reports its grains to `feed` as slot i + 1. Before rendering. */
    void setReporter(GrainFeed& feed) noexcept;
    /** Publishes each voice's level and read centre; `position` and the region are in frames, `length` the sample's
     *  last frame. */
    void publish(GrainFeed& feed, double position, double regionEnd, double regionLength, double length) const noexcept;

private:
    struct Voice {
        int note = -1;
        float envelope = 0.0f;
        float target = 0.0f;
        double scanOffset = 0.0;
        double cachedSemis = 1.0e9; // the semitone offset `increment` was computed for
        double increment = 1.0;
        std::uint64_t age = 0;
        GrainCloud cloud;
        bool sounding() const noexcept { return envelope > 0.0f || target > 0.0f; }
    };

    Voice& voiceFor(int note) noexcept;
    void renderVoice(Voice& v, const ChordFrame& frame, juce::Random& spray, juce::Random& motion, float& left,
                     float& right) noexcept;

    std::array<Voice, kMaxVoices> voices{};
    std::uint64_t ageCounter = 0;
};

} // namespace synth::sampler
