// The whole-song clash scan's render (docs/architecture/channel-listening.md#scanning-the-whole-song): it hears every
// channel over the whole song, and the live engine is itself again however the scan ends. The engine runs on the silent
// audio device, so "itself again" includes the device's own thread.

#include "../TestWait.h"
#include "Listening/ScanSong.h"
#include "Transport/ClashScanRunner.h"
#include "Transport/ClashScanSession.h"
#include "Transport/Metronome.h"

#include <gtest/gtest.h>
#include <juce_events/juce_events.h>
#include <optional>

namespace {
using synth::ClashScanOptions;
using synth::ClashScanRunner;
using synth::ClashScanSession;
using synth::ScanReadings;
using synth::test::ScanSongRig;

ClashScanOptions songOf(double beats) {
    ClashScanOptions options;
    options.endBeat = beats;
    options.sampleRate = 48000.0;
    return options;
}

ScanReadings scanned(ScanSongRig& rig, double beats) {
    ClashScanSession session(rig.engine, rig.taps(), songOf(beats));
    while (!session.isDone())
        session.step(50.0);
    EXPECT_FALSE(session.lostTransport());
    session.restore();
    return session.takeReadings();
}

std::vector<synth::ClashPlace> placesBetween(const ScanReadings& readings, std::size_t a, std::size_t b) {
    return synth::findClashPlaces(readings.levels[a], readings.levels[b], readings.hops, *readings.map);
}

/** Playing at beat 6 inside an armed loop, as someone who presses Scan in the middle of listening. */
void playInALoop(ScanSongRig& rig) {
    auto& transport = rig.engine.getTransport();
    transport.setLoop(4.0, 12.0, true);
    transport.locateBeat(6.0);
    transport.play();
    synth::test::waitUntil([&] { return transport.getPositionSnapshot().ppq > 6.0; }, 60000);
    ASSERT_TRUE(transport.getPositionSnapshot().playing);
}

void expectEngineIsItselfAgain(ScanSongRig& rig, double beat) {
    EXPECT_TRUE(rig.engine.isReceivingDeviceCallbacks()) << "the audio device must drive the graph again";
    const auto now = rig.engine.getTransport().getPositionSnapshot();
    EXPECT_FALSE(now.playing);
    EXPECT_TRUE(now.looping);
    EXPECT_DOUBLE_EQ(now.loopStartPpq, 4.0);
    EXPECT_DOUBLE_EQ(now.loopEndPpq, 12.0);
    EXPECT_NEAR(now.ppq, beat, 0.5);
    for (const auto& tap : rig.taps())
        EXPECT_EQ(tap->listenerCount(), 0);
    rig.engine.getTransport().play();
    synth::test::waitUntil([&] { return rig.engine.getTransport().getPositionSnapshot().playing; }, 60000);
    EXPECT_TRUE(rig.engine.getTransport().getPositionSnapshot().playing) << "Play works";
    rig.engine.getTransport().stop();
}
} // namespace

TEST(ClashScanSessionTest, FindsAClashInBars17To24OfARenderedSong) {
    ScanSongRig rig({synth::test::steadyTone(1000.0), synth::test::toneBetween(1000.0, 64.0, 96.0),
                     synth::test::steadyTone(200.0)});
    const auto readings = scanned(rig, 128.0);
    const auto places = placesBetween(readings, 0, 1);
    ASSERT_EQ(places.size(), 1u);
    EXPECT_EQ(places[0].firstBar, 17);
    EXPECT_EQ(places[0].lastBar, 24);
    EXPECT_NEAR(places[0].frequencyHz, 1000.0f, 60.0f);
    EXPECT_TRUE(placesBetween(readings, 0, 2).empty()) << "200 Hz and 1 kHz share nothing";
    EXPECT_GT(readings.hops.front().centreBeat, 0.0);
    EXPECT_LT(readings.hops.back().centreBeat, 128.0);
}

TEST(ClashScanSessionTest, FindsAShortKickOnEveryBeatAgainstASustainedBass) {
    ScanSongRig rig({synth::test::steadyTone(55.0, 0.4f), synth::test::kickBetween(55.0, 64.0, 96.0)});
    const auto places = placesBetween(scanned(rig, 128.0), 0, 1);
    ASSERT_EQ(places.size(), 1u);
    EXPECT_EQ(places[0].firstBar, 17);
    EXPECT_EQ(places[0].lastBar, 24);
}

TEST(ClashScanSessionTest, CountsBarsOverTempoAndTimeSignatureChanges) {
    // Four bars of 4/4 at 120, then 3/4 at 90: bars 7 and 8 are beats 22 to 28.
    ScanSongRig rig({synth::test::steadyTone(400.0), synth::test::toneBetween(400.0, 22.0, 28.0)});
    synth::TempoChange waltz;
    waltz.bar = 4;
    waltz.numerator = 3;
    waltz.denominator = 4;
    waltz.bpm = 90.0;
    synth::TempoChangeList changes;
    ASSERT_TRUE(changes.put(waltz));
    ASSERT_TRUE(rig.engine.getTransport().setTempoChanges(changes));
    const auto places = placesBetween(scanned(rig, 40.0), 0, 1);
    ASSERT_EQ(places.size(), 1u);
    EXPECT_EQ(places[0].firstBar, 7);
    EXPECT_EQ(places[0].lastBar, 8);
}

TEST(ClashScanSessionTest, AMutedChannelIsSilentSoItClashesWithNothing) {
    ScanSongRig rig({synth::test::steadyTone(1000.0), synth::test::steadyTone(1000.0)});
    EXPECT_FALSE(placesBetween(scanned(rig, 16.0), 0, 1).empty());
    rig.strip(1).setMuted(true);
    EXPECT_TRUE(placesBetween(scanned(rig, 16.0), 0, 1).empty());
}

TEST(ClashScanSessionTest, WhatPlayedBeforeTheScanIsNotPartOfTheSong) {
    // Loud at beat 6, where playback is; the song's own start is silent.
    ScanSongRig rig({synth::test::toneBetween(1000.0, 4.0, 12.0),
                     [](double beat) { return synth::test::SongSound{1000.0, beat >= 4.0 ? 0.3f : 0.0f}; }});
    const synth::ListenHandle live(rig.taps()[1]);
    playInALoop(rig);
    synth::ChannelSpectrum heard(rig.taps()[1]);
    synth::test::waitUntil([&] { return heard.update(0.01); }, 60000);
    ASSERT_TRUE(heard.isSounding());
    const auto readings = scanned(rig, 8.0);
    ASSERT_FALSE(readings.hops.empty());
    for (std::size_t i = 0; i < readings.hops.size() && readings.hops[i].endBeat < 4.0; ++i)
        EXPECT_EQ(readings.levels[1][i].db, synth::BandLevels{}.db) << "at beat " << readings.hops[i].centreBeat;
    EXPECT_NE(readings.levels[1].back().db, synth::BandLevels{}.db);
}

TEST(ClashScanSessionTest, FinishingPutsTheEngineBack) {
    ScanSongRig rig({synth::test::steadyTone(1000.0)});
    playInALoop(rig);
    const double beat = rig.engine.getTransport().getPositionSnapshot().ppq;
    scanned(rig, 16.0);
    expectEngineIsItselfAgain(rig, beat);
}

TEST(ClashScanSessionTest, DestroyedMidwayPutsTheEngineBack) {
    for (const int steps : {0, 1, 5}) {
        ScanSongRig rig({synth::test::steadyTone(1000.0)});
        rig.engine.getMetronome().setEnabled(true);
        playInALoop(rig);
        const double beat = rig.engine.getTransport().getPositionSnapshot().ppq;
        {
            ClashScanSession session(rig.engine, rig.taps(), songOf(4000.0));
            EXPECT_FALSE(rig.engine.isReceivingDeviceCallbacks());
            EXPECT_FALSE(rig.engine.getMetronome().isEnabled());
            for (int i = 0; i < steps; ++i)
                session.step(1.0);
            EXPECT_FALSE(session.isDone());
        }
        EXPECT_TRUE(rig.engine.getMetronome().isEnabled());
        expectEngineIsItselfAgain(rig, beat);
    }
}

TEST(ClashScanRunnerTest, CompletesOnceWithTheEngineRestoredAndMayBeDestroyedFromItsCallback) {
    ScanSongRig rig({synth::test::steadyTone(1000.0), synth::test::steadyTone(1000.0)});
    playInALoop(rig);
    const double beat = rig.engine.getTransport().getPositionSnapshot().ppq;
    int completions = 0;
    std::optional<ScanReadings> result;
    std::unique_ptr<ClashScanRunner> runner;
    double last = 0.0;
    bool backwards = false;
    runner = std::make_unique<ClashScanRunner>(rig.engine, rig.taps(), songOf(64.0),
                                               [&](bool finished, ScanReadings readings) {
                                                   ++completions;
                                                   EXPECT_TRUE(finished);
                                                   EXPECT_TRUE(rig.engine.isReceivingDeviceCallbacks());
                                                   result = std::move(readings);
                                                   runner.reset();
                                               });
    synth::test::waitUntil(
        [&] {
            if (runner != nullptr) {
                backwards = backwards || runner->getProgress() < last;
                last = runner->getProgress();
            }
            return result.has_value();
        },
        60000);
    ASSERT_TRUE(result.has_value());
    synth::test::waitUntil([&] { return completions > 1; }, 50); // a second one would come at the next tick
    EXPECT_EQ(completions, 1);
    EXPECT_FALSE(backwards);
    EXPECT_EQ(result->levels.size(), 2u);
    EXPECT_EQ(result->levels[0].size(), result->hops.size());
    EXPECT_EQ(placesBetween(*result, 0, 1).size(), 1u);
    expectEngineIsItselfAgain(rig, beat);
}

TEST(ClashScanRunnerTest, DestroyingItCancelsAndNeverCompletes) {
    ScanSongRig rig({synth::test::steadyTone(1000.0)});
    playInALoop(rig);
    const double beat = rig.engine.getTransport().getPositionSnapshot().ppq;
    bool completed = false;
    auto runner = std::make_unique<ClashScanRunner>(rig.engine, rig.taps(), songOf(40000.0),
                                                    [&](bool, ScanReadings) { completed = true; });
    synth::test::waitUntil([&] { return runner->getProgress() > 0.0; }, 60000);
    EXPECT_GT(runner->getProgress(), 0.0);
    runner.reset();
    expectEngineIsItselfAgain(rig, beat);
    synth::test::waitUntil([&] { return completed; }, 50); // it would come at the next tick
    EXPECT_FALSE(completed);
}
