#pragma once

#include "Modules/FX/ParametricEQ/ParametricEQFilterDesign.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <juce_dsp/juce_dsp.h>
#include <vector>

// The Parametric EQ's dynamic bands: what each one listens to, the gain it moves to and the filter that follows.
// docs/modules/fx-modules.md#dynamic-bands.
namespace synth::eq {

/** The filter a band listens through. */
enum class DetectorShape { BandPass, LowPass, HighPass };

/** The offset in dB from the resting gain toward the band's Gain for a signal `overDb` past the threshold. */
float dynamicAmountDb(float overDb, float ratio) noexcept;
/** What a band of `type` hears: its own range, or a band-pass when `free`. */
DetectorShape detectorShapeFor(BandType type, bool free) noexcept;
/** One detector filter into `dest[0..4]`; every shape is 0 dB where it passes. */
void writeDetector(DetectorShape shape, float hz, float q, double sampleRate, float* dest) noexcept;

/** One band's settings for a block, already smoothed or modulated where the module does so. */
struct DynamicBandSettings {
    BandType type = BandType::Peak;
    float freqHz = 1000.0f;
    float gainDb = 0.0f;
    float q = kButterworthQ;
    bool dynamic = false;
    float startDb = 0.0f;
    float thresholdDb = -24.0f;
    float ratio = 3.0f;
    float attackMs = 5.0f;
    float releaseMs = 120.0f;
    bool below = false;
    /** -1 = the EQ's own input, else the raw channel of the source's left leg (its right leg follows). */
    int sourceChannel = -1;
    bool freeRange = false;
    float detectorHz = 1000.0f;
    float detectorQ = kButterworthQ;
};

class EqDynamics {
public:
    static constexpr int kMaxBands = 24;
    static constexpr int kGridSamples = 16;
    static constexpr float kKneeDb = 6.0f;
    static constexpr float kSilenceDb = -100.0f;

    /** Not the render itself: allocates. */
    void prepare(double sampleRate, int maxBlockSize);
    /** Before a block's analyse(): `justOn` when the band played nothing in the block before; 0 samples settles the
     *  band on its settings at once. */
    void setBand(int band, const DynamicBandSettings& settings, bool justOn, int numSamples) noexcept;
    /** The band is off: it is no longer run here and forgets where it was. */
    void dropBand(int band) noexcept;
    /** What a band not run here reads as. */
    void publishStill(int band, float gainDb) noexcept;
    /** True while any band's coefficients are written here instead of once per block. */
    bool isActive() const noexcept { return numRunning_ > 0; }
    bool isRunning(int band) const noexcept { return bands_[(size_t)band].running; }
    /** The most samples one analyse() takes. */
    int maxRange() const noexcept { return maxBlock_; }

    /** Listens to samples [start, start + numSamples) of the untouched input; call it before any band filters them. */
    void analyse(const juce::AudioBuffer<float>& buffer, int numAudioCh, int start, int numSamples) noexcept;
    /** The filter `band` listens through right now, dynamic or not, for an audition of it. */
    void writeListened(int band, float* dest) const noexcept;
    /** Filters one channel of the range just analysed, moving `coefs` with the band's gain. */
    void process(int band, juce::dsp::IIR::Filter<float>& filter, float* coefs, float* data,
                 int numSamples) const noexcept;

    // ---------- live values (any thread) ----------

    float gainNowDb(int band) const noexcept { return gainNow_[(size_t)band].load(std::memory_order_relaxed); }
    float levelDb(int band) const noexcept { return level_[(size_t)band].load(std::memory_order_relaxed); }

private:
    /** The loudest sample of the last few milliseconds, long enough to hold still under a steady tone. */
    class PeakWindow {
    public:
        void setLength(int samples) noexcept { part_ = std::max(1, (samples + kParts - 2) / (kParts - 1)); }
        void reset() noexcept;
        float push(float magnitude) noexcept AS_NONBLOCKING;

    private:
        static constexpr int kParts = 5;
        std::array<float, kParts> peaks_{};
        float older_ = 0.0f; // the loudest of every part but the current one
        int current_ = 0;
        int filled_ = 0;
        int part_ = 1;
    };

    struct Biquad {
        float s1 = 0.0f, s2 = 0.0f;
        float process(const StageCoefs& c, float x) noexcept AS_NONBLOCKING {
            const float y = c[0] * x + s1;
            s1 = c[1] * x - c[3] * y + s2;
            s2 = c[2] * x - c[4] * y;
            return y;
        }
        void tidy() noexcept;
    };

    struct Band {
        DynamicBandSettings settings;
        bool running = false;
        BandType playedType = BandType::Peak;
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> startDb{0.0f};
        // The Free range glides, as the band's own Freq and Q do.
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> freeHz{1000.0f};
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> freeQ{kButterworthQ};
        float offsetDb = 0.0f; // how far the gain has moved from Start toward Gain
        float blend = 0.0f;    // 0 = the plain Gain, 1 = the dynamic gain
        float presence = 1.0f; // 0 = a straight wire, where the type may change unheard
        float rangeDb = 0.0f;  // from Start to Gain, so the furthest the offset may go
        float attack = 0.0f, release = 0.0f;
        float lastPeak = -1.0f, amountDb = 0.0f, levelDb = kSilenceDb;
        StageCoefs detector{};
        std::array<Biquad, 2> detectorState{};
        DetectorShape detectorShape = DetectorShape::BandPass;
        PeakWindow peak;
        // What `to` was designed from, so a resting band designs nothing.
        float designedGain = 1000.0f, designedFreq = 0.0f, designedQ = 0.0f;
        BandType designedType = BandType::Peak;
        StageCoefs from{}, to{};
        /** Coefficients at each grid point of the range, the one before the range first. */
        std::vector<StageCoefs> path;
    };

    void start(Band& band, BandType heardType, bool justOn, bool settle) noexcept;
    void glideFreeRange(Band& band, bool jump, int numSamples) noexcept;
    float detectorHz(const Band& band) const noexcept;
    float detectorQ(const Band& band) const noexcept;
    void setDetector(Band& band, bool sourceMoved) noexcept;
    void setLaw(Band& band) noexcept;
    float advanceGrid(Band& band) noexcept;
    void design(Band& band, float gainDb) noexcept;
    void analyseBand(Band& band, const float* left, const float* right, int numSamples) noexcept;

    std::array<Band, kMaxBands> bands_;
    std::array<BandType, kMaxBands> staticType_{};
    std::array<std::atomic<float>, kMaxBands> gainNow_{};
    std::array<std::atomic<float>, kMaxBands> level_{};
    double sampleRate_ = 44100.0;
    int maxBlock_ = 0;
    int numRunning_ = 0;
    int gridPhase_ = 0;  // samples since the last grid point, at the start of the next range
    int rangePhase_ = 0; // the same at the start of the range just analysed
    float gridStep_ = 1.0f;
    float presenceStep_ = 1.0f;
};

} // namespace synth::eq
