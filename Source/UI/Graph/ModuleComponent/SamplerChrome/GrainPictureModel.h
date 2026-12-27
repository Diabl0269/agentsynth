#pragma once

// What the Sampler's grain picture shows at one instant, worked out from the engine's births and voice levels. Places
// and lengths are fractions of the sample, nothing here draws: GrainPicture paints it. Message thread only.

#include "Modules/Sampler/SamplerGrainFeed.h"
#include <array>
#include <vector>

namespace synth::ui {

/** One soft lens to draw. A grain that wraps round the played region gives two. */
struct GrainLens {
    float from = 0.0f, to = 0.0f; // the part of the file it covers
    float core = -1.0f;           // where it reads now; -1 when that is on its other lens
    float semitones = 0.0f;
    float pan = 0.0f;
    float alpha = 0.0f;
    float grow = 1.0f;     // 0.5 as it appears or leaves, 1 while it sounds
    float loudness = 0.0f; // what the drawing cap keeps the largest of
    float detune = 0.0f;   // unison: semitones between the outer copies
    float spread = 0.0f;   // unison: how far to the sides the copies sit
    int copies = 1;
    int shape = 0;
    int row = 0; // -1, 0 or 1: a small step apart so overlapping grains read
};

/** One stretch of the file, `from` below `to`. */
struct GrainStretch {
    float from = 0.0f, to = 0.0f;
};

/** The read line of one held note. */
struct GrainReadLine {
    float at = 0.0f;
    float alpha = 0.0f;
};

class GrainPictureModel {
public:
    static constexpr int kPool = 512;
    static constexpr int kMaxDrawn = 96;
    static constexpr float kCapRamp = 0.25f; // how far above the cap's cut a lens reaches full strength
    static constexpr double kMinLife = 0.16, kStillMinLife = 0.25; // seconds a grain stays on screen at least
    static constexpr double kFadeIn = 0.05, kFadeOut = 0.066;
    static constexpr double kRelease = 0.11; // a voice that stops leaves no faster than this
    static constexpr double kStall = 0.3;    // the engine quiet this long (no audio running): every voice is silent

    /** What the engine says now. */
    struct Frame {
        std::array<synth::sampler::GrainVoiceState, synth::sampler::GrainFeed::kVoices> voices{};
        float regionEnd = 1.0f;
        float spray = 0.0f;
        std::int64_t clock = 0;
        int blockSamples = 0;
        double sampleRate = 44100.0;
        double seconds = 0.0; // since the last step
        bool still = false;   // Reduce Motion or Animations off: no fades, no growth
    };

    GrainPictureModel();

    void add(const synth::sampler::GrainBirth& birth);
    /** Every grain leaves over the fade-out (another mode or sample took the wave). */
    void releaseAll() noexcept;
    void clear() noexcept;
    void step(const Frame& frame);

    const std::vector<GrainLens>& lenses() const noexcept { return lenses_; }
    const std::vector<GrainReadLine>& readLines() const noexcept { return readLines_; }
    /** Spray's reach round each sounding note (overlapping stretches are one shade). */
    const std::vector<GrainStretch>& sprayBand() const noexcept { return band_; }
    /** 0 the wave as it is, 1 fully dimmed behind sounding grains. */
    float dim() const noexcept { return dim_; }
    /** True when there is nothing to draw and nothing on its way. */
    bool isIdle() const noexcept;
    int grainCount() const noexcept { return (int)grains_.size(); }

private:
    struct Grain {
        synth::sampler::GrainBirth birth;
        double shown = -1.0; // seconds since first drawn; -1 while still to come
        double leaving = 0.0;
        bool released = false;
        int row = 0;
    };

    void follow(const Frame& frame);
    void advanceGrains(const Frame& frame);
    void keepLoudest(bool still);
    void addLenses(const Grain& grain, const Frame& frame, float alpha, float grow, float loudness);
    void buildVoiceMarks(const Frame& frame);

    std::vector<Grain> grains_;
    std::vector<GrainLens> lenses_;
    std::vector<GrainReadLine> readLines_;
    std::vector<GrainStretch> band_;
    std::array<float, synth::sampler::GrainFeed::kVoices> level_{};
    double time_ = 0.0; // the sample time being drawn, about one block behind the engine
    std::int64_t lastClock_ = -1;
    double stalled_ = 0.0; // seconds since the engine's clock last moved
    float dim_ = 0.0f;
    unsigned serial_ = 0;
};

} // namespace synth::ui
