// Width pans the unison voices across Audio L and Audio R, each mirrored pair (voice u and voice count-1-u) split
// across the two legs. Which member of a pair goes left decides each leg's pitch: if one leg collects the sharp members
// and the other the flat ones, a stereo strip panned hard left sounds higher (brighter) than one panned hard right.
// These tests hold every Unison count to the least pitch skew a pair-splitting layout can reach.

#include "Modules/UnisonVoicing.h"

#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <vector>

namespace {

/** Power-weighted mean detune offset (-1..+1 of the spread) of one leg at Width 1 and Blend `blend`. */
double legMeanOffset(int count, float blend, bool left) {
    double sum = 0.0, weight = 0.0;
    for (int u = 0; u < count; ++u) {
        float gl = 0.0f, gr = 0.0f;
        synth::unisonPanGains(u, count, 1.0f, gl, gr);
        const double g = synth::unisonBlendGain(u, count, blend) * (left ? gl : gr);
        sum += g * g * synth::unisonOffsetFraction(u, count);
        weight += g * g;
    }
    return weight > 0.0 ? sum / weight : 0.0;
}

/** The smallest |sum of offsets on one leg| over every way of splitting the mirrored pairs across the legs. */
double leastReachableSkew(int count) {
    const int pairs = count / 2;
    double best = std::numeric_limits<double>::max();
    for (int mask = 0; mask < (1 << pairs); ++mask) {
        double leftSum = 0.0;
        for (int p = 0; p < pairs; ++p)
            leftSum += ((mask >> p) & 1 ? 1.0 : -1.0) * synth::unisonOffsetFraction(count - 1 - p, count);
        best = std::min(best, std::abs(leftSum));
    }
    return best;
}

} // namespace

// Every voice that is not the centre of an odd stack has a side, and each mirrored pair sits on opposite sides, so the
// legs keep the same voice count and level.
TEST(UnisonPanPitchBalance, EveryMirroredPairIsSplitAcrossTheLegs) {
    for (int count = 2; count <= synth::kMaxUnisonVoices; ++count)
        for (int u = 0; u < count; ++u) {
            const int mirror = count - 1 - u;
            if (mirror == u) {
                EXPECT_EQ(synth::unisonPanSide(u, count), 0) << "count " << count << " centre voice " << u;
                continue;
            }
            EXPECT_NE(synth::unisonPanSide(u, count), 0) << "count " << count << " voice " << u;
            EXPECT_EQ(synth::unisonPanSide(u, count), -synth::unisonPanSide(mirror, count))
                << "count " << count << " pair " << u << "/" << mirror;
        }
}

// The sum of detune offsets on the left leg is the least any pair split can give (0 for Unison 7 and 8), so neither
// leg leans sharp. Unison 7 used to put +2/3 of the spread on the left and -2/3 on the right.
TEST(UnisonPanPitchBalance, EachLegLeansAsLittleSharpOrFlatAsAPairSplitAllows) {
    for (int count = 2; count <= synth::kMaxUnisonVoices; ++count) {
        double leftSum = 0.0;
        for (int u = 0; u < count; ++u)
            if (synth::unisonPanSide(u, count) < 0)
                leftSum += synth::unisonOffsetFraction(u, count);
        EXPECT_NEAR(std::abs(leftSum), leastReachableSkew(count), 1e-6) << "count " << count;
    }
}

// Unison 7 (the outer three pairs cancel) has the same power-weighted pitch on both legs at any Blend. Unison 8 splits
// its centre pair too, whose louder voices the outer pairs can only cancel when Blend leaves them as loud: from the
// default Blend up the legs are within 5 cents of each other at a 100 cent Detune (it was 20-36 cents).
TEST(UnisonPanPitchBalance, LegsHaveTheSameMeanPitchForSevenAndEightVoices) {
    for (const float blend : {0.25f, 0.5f, synth::kDefaultUnisonBlend, 1.0f}) {
        const double l = legMeanOffset(7, blend, true), r = legMeanOffset(7, blend, false);
        EXPECT_NEAR(l, 0.0, 1e-6) << "Unison 7 blend " << blend << ": left " << l;
        EXPECT_NEAR(r, 0.0, 1e-6) << "Unison 7 blend " << blend << ": right " << r;
    }
    for (const float blend : {synth::kDefaultUnisonBlend, 1.0f}) {
        const double l = legMeanOffset(8, blend, true), r = legMeanOffset(8, blend, false);
        EXPECT_NEAR(l, -r, 1e-6) << "Unison 8 blend " << blend;
        EXPECT_LE(std::abs(l - r) * 100.0, 5.0) << "Unison 8 blend " << blend << ": left " << l << " right " << r;
    }
}

// The Wavetable's Spread fans the voices' start phases by slot. Each leg keeps the evenly spaced slots a plain
// alternation gives it (every other slot), so one leg's voices still cancel at Detune 0, and every slot is used once.
TEST(UnisonPanPitchBalance, SpreadSlotsStayEvenlySpacedOnEachLeg) {
    for (int count = 2; count <= synth::kMaxUnisonVoices; ++count) {
        std::vector<int> used((size_t)count, 0);
        for (int u = 0; u < count; ++u)
            ++used[(size_t)synth::unisonSpreadSlot(u, count)];
        for (int slot = 0; slot < count; ++slot)
            EXPECT_EQ(used[(size_t)slot], 1) << "count " << count << " slot " << slot;
    }
    // Unison 8: the right leg takes slots 0, 2, 4, 6 and the left 1, 3, 5, 7 whichever voices sit there.
    for (int u = 0; u < 8; ++u)
        EXPECT_EQ(synth::unisonSpreadSlot(u, 8) % 2, synth::unisonPanSide(u, 8) > 0 ? 0 : 1) << "voice " << u;
}
