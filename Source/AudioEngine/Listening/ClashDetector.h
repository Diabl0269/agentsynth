#pragma once

#include <array>
#include <vector>

namespace synth {

/** Sixth-octave bands from 20 Hz to 20 kHz. */
inline constexpr int kNumListenBands = 60;
inline constexpr int kListenBandsPerOctave = 6;
inline constexpr float kSilentBandDb = -120.0f;

struct ListenBand {
    static float centreHz(int band) noexcept;
    static float lowHz(int band) noexcept;
    static float highHz(int band) noexcept;
};

/** One track's level in every band right now, 0 dB for a full-scale sine alone in its band. */
struct BandLevels {
    BandLevels() { db.fill(kSilentBandDb); }
    std::array<float, kNumListenBands> db;
    /** Width of one bin of the analysis behind it: tells a real low band from its loud neighbour's leakage. */
    double binHz = 0.0;
};

/** A stretch of the spectrum where two tracks are both loud and both stand out. */
struct Clash {
    float frequencyHz = 0.0f; // where it is strongest
    float lowHz = 0.0f, highHz = 0.0f;
    float strength = 0.0f; // 0 to 1, at frequencyHz
};

struct ClashSettings {
    float floorDb = -54.0f;        // quieter than this is never loud
    float underOwnPeakDb = 24.0f;  // loud: at most this far under the track's own recent loudest band
    float apartDb = 24.0f;         // the quieter of the two is masked, not clashing, beyond this
    float rampDb = 12.0f;          // strength rises from 0 to 1 over this much past each limit
    float leakageDb = 12.0f;       // a band this far under a neighbour within the window's main lobe is leakage
    float standsOutFromDb = -2.0f; // against the track's own average an octave either way; under this never counts
    float standsOutRampDb = 6.0f;
    float peakFallDbPerSecond = 3.0f;
    double riseSeconds = 0.3, fallSeconds = 1.0;
    float splitBelow = 0.8f; // a dip under this share of the peaks on both its sides parts two clashes
    float markAt = 0.3f, unmarkAt = 0.12f;
};

/** What the detector remembers about one pair of tracks from step to step. */
struct ClashState {
    std::array<float, kNumListenBands> strength{};
    std::array<bool, kNumListenBands> marked{};
    float editedPeakDb = kSilentBandDb, otherPeakDb = kSilentBandDb;
};

struct ClashStep {
    ClashState state;
    std::vector<Clash> clashes; // strongest first
};

/** Pure: `before` moved on by `dtSeconds` with both tracks' levels, and the clashes marked after it. */
ClashStep stepClashes(const ClashState& before, const BandLevels& edited, const BandLevels& other, double dtSeconds,
                      const ClashSettings& settings = {});

} // namespace synth
