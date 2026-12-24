// Where two tracks clash (docs/architecture/channel-listening.md): the pure step on hand-made levels, then real tones
// through the tap and the transform, where the low end's leakage decides.

#include "AudioEngine/Listening/ChannelSpectrum.h"
#include "ListenSignals.h"

#include <gtest/gtest.h>
#include <random>

namespace {
using synth::BandLevels;
using synth::Clash;
using synth::ClashState;
using synth::ListenHandle;
using synth::stepClashes;
using synth::test::TapFeed;

BandLevels levelsWith(std::initializer_list<std::pair<int, float>> loud) {
    BandLevels levels;
    levels.binHz = 5.86;
    for (const auto& [band, db] : loud)
        levels.db[(size_t)band] = db;
    return levels;
}

std::vector<Clash> settled(const BandLevels& edited, const BandLevels& other, ClashState* out = nullptr) {
    ClashState state;
    std::vector<Clash> clashes;
    for (int i = 0; i < 60; ++i) {
        auto step = stepClashes(state, edited, other, 0.033);
        state = step.state;
        clashes = std::move(step.clashes);
    }
    if (out != nullptr)
        *out = state;
    return clashes;
}

struct Heard {
    double hz;
    float amplitude;
};

std::vector<Clash> clashesBetween(Heard edited, Heard other, double rate) {
    TapFeed feeds[2];
    const ListenHandle first(feeds[0].tap), second(feeds[1].tap);
    synth::ChannelSpectrum spectra[2] = {synth::ChannelSpectrum(feeds[0].tap), synth::ChannelSpectrum(feeds[1].tap)};
    ClashState state;
    std::vector<Clash> clashes;
    const Heard sounds[2] = {edited, other};
    for (int i = 0; i < 45; ++i) {
        for (int t = 0; t < 2; ++t) {
            feeds[t].rate = rate;
            feeds[t].tone(sounds[t].hz, sounds[t].amplitude, (int)(rate * 0.033), 256);
            spectra[t].update(0.033);
        }
        auto step = stepClashes(state, spectra[0].bands(), spectra[1].bands(), 0.033);
        state = step.state;
        clashes = std::move(step.clashes);
    }
    return clashes;
}
} // namespace

TEST(ClashDetector, OnlyABandWhereBothAreLoudClashes) {
    const auto clashes = settled(levelsWith({{30, -12.0f}, {45, -14.0f}}), levelsWith({{45, -10.0f}, {55, -12.0f}}));
    ASSERT_EQ(clashes.size(), 1u);
    EXPECT_NEAR(clashes[0].frequencyHz, synth::ListenBand::centreHz(45), 1.0f);
    EXPECT_FLOAT_EQ(clashes[0].lowHz, synth::ListenBand::lowHz(45));
    EXPECT_FLOAT_EQ(clashes[0].highHz, synth::ListenBand::highHz(45));
    EXPECT_GT(clashes[0].strength, 0.8f);
}

TEST(ClashDetector, NeighbouringBandsMakeOneClashAndTheStrongestComesFirst) {
    const auto edited = levelsWith({{40, -20.0f}, {41, -12.0f}, {42, -20.0f}, {55, -28.0f}});
    const auto clashes = settled(edited, edited);
    ASSERT_EQ(clashes.size(), 2u);
    EXPECT_FLOAT_EQ(clashes[0].lowHz, synth::ListenBand::lowHz(40));
    EXPECT_FLOAT_EQ(clashes[0].highHz, synth::ListenBand::highHz(42));
    EXPECT_GT(clashes[0].strength, clashes[1].strength);
}

TEST(ClashDetector, AQuietTrackAndAFarQuieterOneNeverClash) {
    EXPECT_TRUE(settled(levelsWith({{40, -60.0f}}), levelsWith({{40, -60.0f}})).empty());
    EXPECT_TRUE(settled(levelsWith({{40, -6.0f}}), levelsWith({{40, -34.0f}})).empty());
}

// A level that wobbles across the point where a clash is marked: one mark appears and stays, it never blinks.
TEST(ClashDetector, AWobblingLevelDoesNotFlicker) {
    std::mt19937 random(7);
    std::uniform_real_distribution<float> wobble(-5.0f, 5.0f);
    for (const float centre : {-20.0f, -24.0f, -27.0f, -30.0f}) {
        ClashState state;
        int changes = 0;
        bool marked = false;
        for (int i = 0; i < 600; ++i) {
            const auto edited = levelsWith({{20, -10.0f}, {40, centre + wobble(random)}});
            const auto other = levelsWith({{50, -10.0f}, {40, centre + wobble(random)}});
            const auto step = stepClashes(state, edited, other, 0.033);
            state = step.state;
            changes += marked != !step.clashes.empty();
            marked = !step.clashes.empty();
        }
        EXPECT_LE(changes, 1) << centre;
    }
}

TEST(ClashDetector, AClashEndsSoonAfterOneTrackStops) {
    ClashState state;
    const auto loud = levelsWith({{40, -10.0f}});
    ASSERT_FALSE(settled(loud, loud, &state).empty());
    int steps = 0;
    for (;; ++steps) {
        const auto step = stepClashes(state, loud, BandLevels{}, 0.033);
        state = step.state;
        if (step.clashes.empty() || steps > 200)
            break;
    }
    EXPECT_GT(steps * 0.033, 0.5);
    EXPECT_LT(steps * 0.033, 2.5);
}

TEST(ClashDetector, TonesInTheSameBandClashAtEveryRate) {
    for (const double rate : {44100.0, 48000.0, 96000.0})
        for (const auto& [a, b] : {std::pair{60.0, 60.0}, {60.0, 62.0}, {110.0, 112.0}, {2600.0, 2700.0}}) {
            const auto clashes = clashesBetween({a, 0.3f}, {b, 0.3f}, rate);
            ASSERT_EQ(clashes.size(), 1u) << rate << ": " << a << " and " << b;
            EXPECT_NEAR(clashes[0].frequencyHz, (a + b) * 0.5, a * 0.12) << rate << ": " << a << " and " << b;
            EXPECT_LE(clashes[0].lowHz, a);
            EXPECT_GE(clashes[0].highHz, b);
        }
}

TEST(ClashDetector, TonesInDifferentBandsDoNotClashAtAnyRate) {
    for (const double rate : {44100.0, 48000.0, 96000.0})
        for (const auto& [a, b] : {std::pair{60.0, 80.0}, {60.0, 90.0}, {60.0, 120.0}, {40.0, 60.0}, {400.0, 2600.0}})
            for (const float amplitude : {1.0f, 0.1f})
                EXPECT_TRUE(clashesBetween({a, amplitude}, {b, amplitude}, rate).empty())
                    << rate << ": " << a << " and " << b;
}
