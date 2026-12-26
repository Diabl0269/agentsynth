// Levels per drawing point and per band out of a tap (docs/architecture/channel-listening.md): what a tone reads, both
// legs counted, held across long blocks, let go when the sound stops.

#include "AudioEngine/Listening/ChannelSpectrum.h"
#include "ListenSignals.h"
#include "UI/ModuleViews/FrequencyGrid.h"

#include <gtest/gtest.h>

namespace {
using synth::ChannelSpectrum;
using synth::ListenHandle;
using synth::test::TapFeed;

int bandAt(float hz) {
    int band = 0;
    while (synth::ListenBand::highHz(band) < hz)
        ++band;
    return band;
}

int pointAt(float hz) {
    int point = 0;
    while (ChannelSpectrum::pointHz(point) < hz)
        ++point;
    return point;
}

float highestPoint(const ChannelSpectrum& spectrum) {
    return *std::max_element(spectrum.pointsDb().begin(), spectrum.pointsDb().end());
}
} // namespace

TEST(ChannelSpectrum, NamesTheSamePointsAsTheFrequencyAxis) {
    for (int i = 0; i < ChannelSpectrum::kNumPoints; ++i) {
        const float axis = synth::ui::FrequencyGrid::indexToFreq(i, ChannelSpectrum::kNumPoints);
        ASSERT_NEAR(ChannelSpectrum::pointHz(i), axis, axis * 1.0e-4f) << i;
    }
}

TEST(ChannelSpectrum, AToneReadsItsOwnLevelAtItsOwnPlace) {
    for (const double rate : {44100.0, 48000.0, 96000.0})
        for (const double hz : {60.0, 1000.0, 8000.0}) {
            TapFeed feed;
            feed.rate = rate;
            const ListenHandle handle(feed.tap);
            ChannelSpectrum spectrum(feed.tap);
            feed.tone(hz, 0.5f, 512);
            EXPECT_FALSE(spectrum.update(0.033));
            for (int i = 0; i < 20; ++i) {
                feed.tone(hz, 0.5f, 4096);
                spectrum.update(0.033);
            }
            EXPECT_TRUE(spectrum.isSounding());
            const auto& bands = spectrum.bands().db;
            const int loudest = (int)(std::max_element(bands.begin(), bands.end()) - bands.begin());
            EXPECT_LE(std::abs(loudest - bandAt((float)hz)), 1) << rate << " " << hz;
            EXPECT_NEAR(bands[(size_t)loudest], -6.0f, 3.0f) << rate << " " << hz;
            EXPECT_NEAR(highestPoint(spectrum), -6.0f, 1.5f) << rate << " " << hz;
            EXPECT_LT(spectrum.pointsDb()[(size_t)pointAt((float)hz * 2.0f)], -40.0f) << rate << " " << hz;
        }
}

TEST(ChannelSpectrum, OppositeLegsAreHeardAsLoudAsEqualOnes) {
    float level[2] = {};
    for (const int opposite : {0, 1}) {
        TapFeed feed;
        const ListenHandle handle(feed.tap);
        ChannelSpectrum spectrum(feed.tap);
        for (int i = 0; i < 20; ++i) {
            feed.tone(440.0, 0.5f, 2048, 512, opposite != 0 ? -1.0f : 1.0f);
            spectrum.update(0.033);
        }
        level[opposite] = highestPoint(spectrum);
    }
    EXPECT_NEAR(level[0], level[1], 0.1f);
    EXPECT_GT(level[0], -8.0f);
}

// A 4096-sample block lasts longer than one update; the levels must hold between two blocks, not dip.
TEST(ChannelSpectrum, HoldsAcrossBlocksLongerThanAnUpdate) {
    TapFeed feed;
    const ListenHandle handle(feed.tap);
    ChannelSpectrum spectrum(feed.tap);
    for (int i = 0; i < 12; ++i) {
        feed.tone(1000.0, 0.5f, 4096, 4096);
        spectrum.update(0.085);
    }
    const float held = highestPoint(spectrum);
    for (int i = 0; i < 6; ++i) { // 200 ms with no block at all
        EXPECT_FALSE(spectrum.update(0.033));
        EXPECT_TRUE(spectrum.isSounding());
        EXPECT_EQ(highestPoint(spectrum), held);
    }
}

TEST(ChannelSpectrum, FallsAwayWhenTheSoundStops) {
    for (const bool deviceStops : {true, false}) {
        TapFeed feed;
        const ListenHandle handle(feed.tap);
        ChannelSpectrum spectrum(feed.tap);
        for (int i = 0; i < 12; ++i) {
            feed.tone(1000.0, 0.5f, 2048);
            spectrum.update(0.033);
        }
        ASSERT_TRUE(spectrum.isSounding());
        float before = highestPoint(spectrum);
        for (int i = 0; i < 90; ++i) {
            if (!deviceStops)
                feed.silence(1600);
            EXPECT_FALSE(spectrum.update(0.033)) << "silence is not worth a transform";
            EXPECT_LE(highestPoint(spectrum), before);
            before = highestPoint(spectrum);
        }
        EXPECT_FALSE(spectrum.isSounding());
        EXPECT_EQ(before, ChannelSpectrum::kMinDb);
        EXPECT_EQ(spectrum.bands().db[(size_t)bandAt(1000.0f)], synth::kSilentBandDb);
    }
}

TEST(ChannelSpectrum, ANonFiniteSampleLeavesNoTrace) {
    TapFeed feed;
    const ListenHandle handle(feed.tap);
    ChannelSpectrum spectrum(feed.tap);
    const float bad[3] = {std::nanf(""), INFINITY, -INFINITY};
    for (int i = 0; i < 12; ++i) {
        feed.tone(1000.0, 0.5f, 2048);
        feed.tap->push(bad, bad, 3, feed.rate);
        feed.tone(1000.0, 0.5f, 1024);
        spectrum.update(0.033);
    }
    for (const float db : spectrum.pointsDb())
        ASSERT_TRUE(std::isfinite(db));
}
