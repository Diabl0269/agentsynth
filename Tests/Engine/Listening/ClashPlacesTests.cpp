// From the levels of a whole song to the bars two channels clash in (docs/architecture/channel-listening.md): real
// tones through the tap and the transform, read as the scan reads them, laid out over a tempo map.

#include "AudioEngine/Listening/ChannelSpectrum.h"
#include "AudioEngine/Listening/ClashPlaces.h"
#include "ListenSignals.h"
#include "Transport/TempoMap.h"

#include <functional>
#include <gtest/gtest.h>

namespace {
using synth::BandLevels;
using synth::ClashPlace;
using synth::ScanHop;
using synth::TempoMapData;

constexpr double kRate = 48000.0;

/** Amplitude and pitch of one channel at a beat; `sinceOnset` in seconds for a sound that dies away. */
struct Sound {
    double hz = 0.0;
    float amplitude = 0.0f;
};
using Channel = std::function<Sound(double beat, double seconds)>;

struct Levels {
    std::vector<BandLevels> edited, other;
    std::vector<ScanHop> hops;
};

Levels listen(const TempoMapData& map, double endBeat, const Channel& edited, const Channel& other) {
    constexpr int kBlock = 512;
    constexpr int kBlocksPerHop = 5;
    const double half = 0.5 * synth::ListenTap::windowSizeFor(kRate) / kRate;
    const Channel* channels[2] = {&edited, &other};
    synth::test::TapFeed feeds[2];
    const synth::ListenHandle listening[2] = {synth::ListenHandle(feeds[0].tap), synth::ListenHandle(feeds[1].tap)};
    synth::ChannelSpectrum spectra[2] = {synth::ChannelSpectrum(feeds[0].tap), synth::ChannelSpectrum(feeds[1].tap)};
    for (int c = 0; c < 2; ++c) { // the first block only tells the tap its rate
        feeds[c].silence(kBlock);
        spectra[c].update(0.0);
    }
    Levels levels;
    const double endSeconds = map.secondsFromBeat(endBeat);
    const double step = kBlock * kBlocksPerHop / kRate;
    std::int64_t sample = 0;
    for (;;) {
        for (int b = 0; b < kBlocksPerHop; ++b) {
            const double seconds = (double)sample / kRate;
            const double beat = map.beatFromSeconds(seconds);
            for (int c = 0; c < 2; ++c) {
                const auto sound = beat < endBeat ? (*channels[c])(beat, seconds) : Sound{};
                feeds[c].tone(sound.hz, sound.amplitude, kBlock);
            }
            sample += kBlock; // nothing is walked: every block is made here
        }
        const double now = (double)sample / kRate;
        const double centre = now - half;
        for (auto& spectrum : spectra)
            spectrum.update(step);
        if (centre >= endSeconds)
            return levels;
        if (centre < half)
            continue;
        levels.hops.push_back({map.beatFromSeconds(centre - half), map.beatFromSeconds(centre),
                               map.beatFromSeconds(now), 2.0 * half, step});
        levels.edited.push_back(spectra[0].bands());
        levels.other.push_back(spectra[1].bands());
    }
}

std::vector<ClashPlace> placesIn(const TempoMapData& map, double endBeat, const Channel& edited, const Channel& other) {
    const auto levels = listen(map, endBeat, edited, other);
    return synth::findClashPlaces(levels.edited, levels.other, levels.hops, map);
}

Channel steady(double hz, float amplitude = 0.3f) {
    return [=](double, double) { return Sound{hz, amplitude}; };
}

/** At `hz` over [from, to) beats, out of the way at 5 kHz elsewhere. */
Channel visiting(double hz, double from, double to) {
    return [=](double beat, double) { return Sound{beat >= from && beat < to ? hz : 5000.0, 0.3f}; };
}

/** A short hit on every beat of [from, to), gone within a sixteenth. */
Channel kick(const TempoMapData& map, double hz, double from, double to) {
    return [=](double beat, double seconds) {
        if (beat < from || beat >= to)
            return Sound{hz, 0.0f};
        const double since = seconds - map.secondsFromBeat(std::floor(beat + 1.0e-9));
        return Sound{hz, since < 0.11 ? 0.8f * (float)std::exp(-since / 0.04) : 0.0f};
    };
}
} // namespace

TEST(ClashPlacesTest, AClashInBars17To24IsOnePlaceOfExactlyThoseBars) {
    const TempoMapData map(120.0, 4, 4);
    const auto places = placesIn(map, 32 * 4.0, steady(1000.0), visiting(1000.0, 64.0, 96.0));
    ASSERT_EQ(places.size(), 1u);
    EXPECT_EQ(places[0].firstBar, 17);
    EXPECT_EQ(places[0].lastBar, 24) << "the mark's slow fall and the window across the bar line add no bar";
    EXPECT_DOUBLE_EQ(places[0].startBeat, 64.0);
    EXPECT_DOUBLE_EQ(places[0].endBeat, 96.0);
    EXPECT_NEAR(places[0].frequencyHz, 1000.0f, 60.0f);
    EXPECT_GT(places[0].strength, 0.8f);
}

TEST(ClashPlacesTest, AShortKickOnEveryBeatClashesWithASustainedBass) {
    const TempoMapData map(120.0, 4, 4);
    for (const bool bassIsEdited : {true, false}) {
        const auto bass = steady(55.0, 0.4f);
        const auto drum = kick(map, 55.0, 64.0, 96.0);
        const auto places = bassIsEdited ? placesIn(map, 128.0, bass, drum) : placesIn(map, 128.0, drum, bass);
        ASSERT_EQ(places.size(), 1u) << "bass edited: " << bassIsEdited;
        EXPECT_EQ(places[0].firstBar, 17);
        EXPECT_EQ(places[0].lastBar, 24);
        EXPECT_LT(places[0].frequencyHz, 90.0f);
    }
}

TEST(ClashPlacesTest, BarsFollowTheTimeSignatureAndTempoChanges) {
    synth::TempoChangeList changes;
    synth::TempoChange waltz;
    waltz.bar = 4; // bar 5
    waltz.numerator = 3;
    waltz.denominator = 4;
    waltz.bpm = 90.0;
    ASSERT_TRUE(changes.put(waltz));
    const TempoMapData map(140.0, 4, 4, changes);
    // Bars 1-4 are 16 beats; bars 7 and 8 are beats 22 to 28.
    const auto places = placesIn(map, 40.0, steady(400.0), visiting(400.0, 22.0, 28.0));
    ASSERT_EQ(places.size(), 1u);
    EXPECT_EQ(places[0].firstBar, 7);
    EXPECT_EQ(places[0].lastBar, 8);
    EXPECT_DOUBLE_EQ(places[0].startBeat, 22.0);
    EXPECT_DOUBLE_EQ(places[0].endBeat, 28.0);
}

TEST(ClashPlacesTest, BarsWithoutAClashPartTwoPlaces) {
    const TempoMapData map(120.0, 4, 4);
    const Channel twice = [](double beat, double) {
        const bool here = (beat >= 4.0 && beat < 8.0) || (beat >= 16.0 && beat < 20.0);
        return Sound{here ? 700.0 : 6000.0, 0.3f};
    };
    const auto places = placesIn(map, 32.0, steady(700.0), twice);
    ASSERT_EQ(places.size(), 2u);
    EXPECT_EQ(places[0].firstBar, 2);
    EXPECT_EQ(places[0].lastBar, 2);
    EXPECT_EQ(places[1].firstBar, 5);
    EXPECT_EQ(places[1].lastBar, 5);
}

TEST(ClashPlacesTest, NoPlaceWithoutSharedFrequenciesOrWithASilentChannel) {
    const TempoMapData map(120.0, 4, 4);
    EXPECT_TRUE(placesIn(map, 32.0, steady(200.0), steady(2000.0)).empty());
    EXPECT_TRUE(placesIn(map, 32.0, steady(200.0), steady(200.0, 0.0f)).empty());
    EXPECT_TRUE(synth::findClashPlaces({}, {}, {}, map).empty());
}

TEST(ClashPlacesTest, AClashInTheFirstAndTheLastBarCounts) {
    const TempoMapData map(120.0, 4, 4);
    const Channel ends = [](double beat, double) { return Sound{beat < 4.0 || beat >= 12.0 ? 700.0 : 6000.0, 0.3f}; };
    const auto places = placesIn(map, 16.0, steady(700.0), ends);
    ASSERT_EQ(places.size(), 2u);
    EXPECT_EQ(places[0].firstBar, 1);
    EXPECT_EQ(places[1].lastBar, 4);
}

// A bar shorter than the analysis window never holds a whole one.
TEST(ClashPlacesTest, BarsShorterThanTheWindowStillCount) {
    const TempoMapData map(480.0, 1, 4); // a bar is an eighth of a second
    const auto places = placesIn(map, 64.0, steady(1000.0), steady(1000.0));
    ASSERT_EQ(places.size(), 1u);
    EXPECT_LE(places[0].firstBar, 3);
    EXPECT_EQ(places[0].lastBar, 64);
}
