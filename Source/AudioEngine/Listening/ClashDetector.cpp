// ClashDetector.cpp -- where two tracks fight for the same frequencies. docs/architecture/channel-listening.md.
//
// A band clashes when both tracks are loud in it and it stands out of each track's own sound: two full mixes of
// harmonics are loud together nearly everywhere, and marking all of it would say nothing. "Loud" is judged against each
// track's own recent peak, so a quiet track's presence range still counts, with an absolute floor so noise never does.
// Every limit is a ramp, not a step: a level that hovers around one moves the strength a little, and the smoothing plus
// the two mark thresholds then keep the mark still.
#include "ClashDetector.h"

#include <algorithm>
#include <cmath>

namespace synth {

namespace {
constexpr float kLowestHz = 20.0f;
constexpr double kMainLobeBins = 3.0; // a Hann peak reaches two bins; one more for a tone between two bands

float edgeHz(float bandEdge) noexcept { return kLowestHz * std::pow(2.0f, bandEdge / (float)kListenBandsPerOctave); }

using Bands = std::array<float, kNumListenBands>;

float loudest(const BandLevels& levels) noexcept { return *std::max_element(levels.db.begin(), levels.db.end()); }

// Below about 150 Hz a band is no wider than a bin, so a loud tone shows in the bands beside it too. Two tracks a third
// apart down there would then seem to meet in the middle.
bool isLeakage(const BandLevels& levels, int band, float leakageDb) noexcept {
    const double reach = kMainLobeBins * levels.binHz;
    const float centre = ListenBand::centreHz(band);
    const auto louderWithin = [&](int step) {
        for (int other = band + step; other >= 0 && other < kNumListenBands; other += step) {
            if (std::abs(ListenBand::centreHz(other) - centre) > reach)
                return false;
            if (levels.db[(size_t)other] - levels.db[(size_t)band] > leakageDb)
                return true;
        }
        return false;
    };
    return louderWithin(-1) || louderWithin(1);
}

/** 0 where the band sits in a dip of the track's own sound, 1 where it is clearly a peak of it. */
float standingOut(const BandLevels& levels, int band, float limitDb, const ClashSettings& s) noexcept {
    const int first = std::max(0, band - kListenBandsPerOctave);
    const int last = std::min(kNumListenBands - 1, band + kListenBandsPerOctave);
    float sum = 0.0f;
    for (int other = first; other <= last; ++other)
        sum += std::max(levels.db[(size_t)other], limitDb - s.rampDb); // silence around a peak counts only so far
    const float over = levels.db[(size_t)band] - sum / (float)(last - first + 1);
    return std::clamp((over - s.standsOutFromDb) / s.standsOutRampDb, 0.0f, 1.0f);
}

/** 0 where the track is not loud in the band or does not stand out there, 1 where it clearly does both. */
float loudness(const BandLevels& levels, int band, float peakDb, const ClashSettings& s) noexcept {
    const float limit = std::max(s.floorDb, peakDb - s.underOwnPeakDb);
    const float amount = std::clamp((levels.db[(size_t)band] - limit) / s.rampDb, 0.0f, 1.0f);
    if (amount <= 0.0f || isLeakage(levels, band, s.leakageDb))
        return 0.0f;
    return amount * standingOut(levels, band, limit, s);
}

Clash clashOver(const Bands& strength, int first, int last) {
    const auto top = std::max_element(strength.begin() + first, strength.begin() + last + 1);
    float weight = 0.0f, position = 0.0f;
    // The centre of the peak, not of the whole stretch: a long tail must not pull it away.
    for (int b = first; b <= last; ++b)
        if (const float w = strength[(size_t)b]; w > 0.8f * *top) {
            weight += w;
            position += w * ((float)b + 0.5f);
        }
    return {edgeHz(position / weight), ListenBand::lowHz(first), ListenBand::highHz(last), *top};
}

/** The deepest dip between two peaks of the stretch, or -1 where it is one hill. */
int deepestDip(const Bands& strength, int first, int last, float splitBelow) noexcept {
    int dip = -1;
    float deepest = splitBelow, peakBefore = 0.0f;
    for (int b = first; b <= last; ++b) {
        const float here = strength[(size_t)b];
        peakBefore = std::max(peakBefore, here);
        const float peakAfter = *std::max_element(strength.begin() + b, strength.begin() + last + 1);
        if (const float share = here / std::min(peakBefore, peakAfter); share < deepest) {
            deepest = share;
            dip = b;
        }
    }
    return dip;
}

/** One clash per hill of the stretch; the band at the bottom of a dip belongs to neither side. */
void addClashes(std::vector<Clash>& clashes, const Bands& strength, int first, int last, float splitBelow) {
    const int dip = deepestDip(strength, first, last, splitBelow);
    if (dip < 0) {
        clashes.push_back(clashOver(strength, first, last));
        return;
    }
    addClashes(clashes, strength, first, dip - 1, splitBelow);
    addClashes(clashes, strength, dip + 1, last, splitBelow);
}
} // namespace

float ListenBand::centreHz(int band) noexcept { return edgeHz((float)band + 0.5f); }
float ListenBand::lowHz(int band) noexcept { return edgeHz((float)band); }
float ListenBand::highHz(int band) noexcept { return edgeHz((float)band + 1.0f); }

ClashStep stepClashes(const ClashState& before, const BandLevels& edited, const BandLevels& other, double dtSeconds,
                      const ClashSettings& s) {
    ClashStep step{before, {}};
    auto& state = step.state;
    const double dt = std::max(0.0, dtSeconds);
    const float fall = s.peakFallDbPerSecond * (float)dt;
    state.editedPeakDb = std::max(loudest(edited), before.editedPeakDb - fall);
    state.otherPeakDb = std::max(loudest(other), before.otherPeakDb - fall);
    const float rise = (float)(1.0 - std::exp(-dt / s.riseSeconds));
    const float drop = (float)(1.0 - std::exp(-dt / s.fallSeconds));

    for (int b = 0; b < kNumListenBands; ++b) {
        const auto i = (size_t)b;
        const float apart = std::abs(edited.db[i] - other.db[i]);
        const float level = std::clamp((s.apartDb - apart) / s.rampDb, 0.0f, 1.0f);
        const float now = level <= 0.0f ? 0.0f
                                        : level * std::min(loudness(edited, b, state.editedPeakDb, s),
                                                           loudness(other, b, state.otherPeakDb, s));
        auto& strength = state.strength[i];
        strength += (now > strength ? rise : drop) * (now - strength);
        state.marked[i] = strength >= (before.marked[i] ? s.unmarkAt : s.markAt);
    }

    for (int first = 0; first < kNumListenBands; ++first) {
        if (!state.marked[(size_t)first])
            continue;
        int last = first;
        while (last + 1 < kNumListenBands && state.marked[(size_t)last + 1])
            ++last;
        addClashes(step.clashes, state.strength, first, last, s.splitBelow);
        first = last;
    }
    std::stable_sort(step.clashes.begin(), step.clashes.end(),
                     [](const Clash& a, const Clash& b) { return a.strength > b.strength; });
    return step;
}

} // namespace synth
