// Tempo ramps: a change that glides into its tempo from the one before, linear in beats. The map's beat <-> second
// conversion is the integral of 60 / bpm, a project saved before ramps opens unchanged, the MIDI export steps through
// a ramp, and the transport loops across one.

#include "Timeline/MidiClipFile.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TempoMap.h"
#include "Transport/TransportService.h"
#include <cmath>
#include <gtest/gtest.h>

using synth::TempoChange;
using synth::TempoChangeList;
using synth::TempoMapData;
using synth::TransportDoc;

namespace {
TempoChangeList changesOf(std::initializer_list<TempoChange> items) {
    TempoChangeList list;
    for (const auto& item : items)
        list.put(item);
    return list;
}

TempoChange rampTo(int bar, double bpm) {
    TempoChange change;
    change.bar = bar;
    change.bpm = bpm;
    change.ramp = true;
    return change;
}

// Seconds from beat 0 to `beat` by summing 60 / bpm over small steps: the integral the map must match. The steps
// fit whole beats, so a jump (always on a bar line) never falls inside one.
double integratedSeconds(const TempoMapData& map, double beat) {
    constexpr int kStepsPerBeat = 8192;
    const int steps = (int)std::lround(beat * kStepsPerBeat);
    const double step = beat / steps;
    double seconds = 0.0;
    for (int i = 0; i < steps; ++i)
        seconds += step * 60.0 / map.bpmAtBeat((i + 0.5) * step);
    return seconds;
}
} // namespace

TEST(TempoRampMapTest, ARampsBeatTimesAreTheIntegralOfItsTempo) {
    const TempoMapData map(120.0, 4, 4, changesOf({rampTo(4, 60.0)})); // 120 -> 60 over the first 4 bars
    EXPECT_TRUE(map.hasTempoChanges());
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(0.0), 120.0);
    EXPECT_NEAR(map.bpmAtBeat(8.0), 90.0, 1e-9);
    EXPECT_NEAR(map.bpmAtBeat(16.0), 60.0, 1e-9);
    EXPECT_NEAR(map.bpmAtBeat(30.0), 60.0, 1e-9);
    // 16 beats from 120 to 60 take 16 ln 2 seconds: between the 8 s of 120 and the 16 s of 60.
    EXPECT_NEAR(map.secondsFromBeat(16.0), 16.0 * std::log(2.0), 1e-9);
    for (double beat : {1.0, 5.5, 8.0, 13.25, 16.0, 20.0})
        EXPECT_NEAR(map.secondsFromBeat(beat), integratedSeconds(map, beat), 1e-6) << beat;
    for (double beat : {0.0, 0.75, 7.0, 15.9, 16.0, 24.0})
        EXPECT_NEAR(map.beatFromSeconds(map.secondsFromBeat(beat)), beat, 1e-9) << beat;
    EXPECT_FALSE(map.singleTempoIn(2.0, 3.0));
    EXPECT_TRUE(map.singleTempoIn(17.0, 30.0));
    EXPECT_NEAR(map.averageBpm(0.0, 16.0), 16.0 * 60.0 / (16.0 * std::log(2.0)), 1e-9);
}

TEST(TempoRampMapTest, ARampKeepsGoingThroughAMeterChangeInsideIt) {
    // 4/4 for two bars, then 2/4: bar 4 starts at beat 12, so the ramp spans 12 beats in three segments.
    const TempoMapData map(120.0, 4, 4, changesOf({{2, 0.0, 2, 4}, rampTo(4, 60.0)}));
    ASSERT_EQ(map.segmentCount(), 3);
    EXPECT_NEAR(map.bpmAtBeat(8.0), 80.0, 1e-9);
    EXPECT_NEAR(map.bpmAtBeat(10.0), 70.0, 1e-9);
    EXPECT_NEAR(map.secondsFromBeat(12.0), 12.0 * std::log(2.0), 1e-9);
    EXPECT_NEAR(map.secondsFromBeat(10.0), integratedSeconds(map, 10.0), 1e-6);
}

TEST(TempoRampMapTest, AJumpAfterARampAndARampUpBothFollowTheirPoints) {
    // 120 held to bar 3, ramp up to 180 at bar 5, jump to 100 at bar 7.
    const TempoMapData map(120.0, 4, 4, changesOf({{2, 120.0, 0, 0}, rampTo(4, 180.0), {6, 100.0, 0, 0}}));
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(4.0), 120.0);
    EXPECT_NEAR(map.bpmAtBeat(12.0), 150.0, 1e-9);
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(16.0), 180.0);
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(24.0), 100.0);
    EXPECT_NEAR(map.secondsFromBeat(28.0), integratedSeconds(map, 28.0), 1e-6);
}

TEST(TempoRampSaveTest, AProjectSavedBeforeRampsOpensAndSavesUnchanged) {
    const juce::String old =
        R"({"bpm": 120.0, "timeSigNum": 4, "timeSigDen": 4, "loopStartBeat": 0.0, "loopEndBeat": 4.0,)"
        R"( "loopEnabled": false, "tempoChanges": [{"bar": 8, "bpm": 90.0}, {"bar": 12, "timeSigNum": 6, "timeSigDen": 8}]})";
    TransportDoc doc;
    ASSERT_TRUE(doc.fromVar(juce::JSON::parse(old)));
    ASSERT_EQ(doc.changes.count, 2);
    EXPECT_FALSE(doc.changes.items[0].ramp);
    EXPECT_EQ(juce::JSON::toString(doc.toVar(), true), juce::JSON::toString(juce::JSON::parse(old), true));
    // Its map is the old constant-segment map.
    const TempoMapData map(doc.bpm, 4, 4, doc.changes);
    EXPECT_DOUBLE_EQ(map.secondsFromBeat(40.0), 32 * 0.5 + 8 * 60.0 / 90.0);
}

TEST(TempoRampSaveTest, ARampRoundTripsAndABrokenOneDropsTheList) {
    TransportDoc doc;
    doc.changes = changesOf({rampTo(4, 60.0)});
    TransportDoc loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(juce::JSON::toString(doc.toVar()))));
    EXPECT_EQ(loaded, doc);
    EXPECT_TRUE(loaded.changes.items[0].ramp);

    for (const char* bad :
         {R"([{"bar": 4, "timeSigNum": 3, "timeSigDen": 4, "ramp": true}])", R"([{"bar": 4, "bpm": 60, "ramp": 1}])"}) {
        auto saved = TransportDoc{}.toVar();
        saved.getDynamicObject()->setProperty("tempoChanges", juce::JSON::parse(bad));
        ASSERT_TRUE(loaded.fromVar(saved));
        EXPECT_EQ(loaded.changes.count, 0) << bad;
    }
}

TEST(TempoRampExportTest, TheMidiExportStepsThroughARampAndKeepsItsTime) {
    const TempoMapData map(120.0, 4, 4, changesOf({rampTo(4, 60.0)}));
    synth::MidiClipFile::ArrangementExportOptions options;
    synth::MidiClipFile::setTempoFromMap(options, map);
    // One step per sixteenth across the 16 ramping beats, then the held 60 from bar 5.
    ASSERT_EQ(options.tempoEvents.size(), 64u);
    double seconds = 0.25 * 60.0 / options.bpm;
    for (size_t i = 0; i + 1 < options.tempoEvents.size(); ++i)
        seconds += 0.25 * 60.0 / options.tempoEvents[i].bpm;
    EXPECT_NEAR(seconds, map.secondsFromBeat(16.0), 1e-9);
    EXPECT_DOUBLE_EQ(options.tempoEvents.back().beat, 16.0);
    EXPECT_DOUBLE_EQ(options.tempoEvents.back().bpm, 60.0);
    EXPECT_FALSE(options.tempoEvents.back().tempoOnly);
    EXPECT_TRUE(options.tempoEvents.front().tempoOnly);
}

// A loop from beat 4 to 20 straddles the ramp's end: each pass lasts the ramp's own time, and the position after
// every wrap is where the map says.
TEST(TempoRampTransportTest, ALoopAcrossARampLastsItsIntegralEveryPass) {
    constexpr double kRate = 48000.0;
    constexpr int kBlock = 441;
    synth::TransportService transport;
    transport.prepare(kRate, kBlock);
    ASSERT_TRUE(transport.setTempoChanges(changesOf({rampTo(4, 60.0)})));
    ASSERT_TRUE(transport.setLoop(4.0, 20.0, true));
    ASSERT_TRUE(transport.locateBeat(4.0));
    ASSERT_TRUE(transport.play());

    const auto& map = transport.getTempoMap();
    const double passSamples = (map.secondsFromBeat(20.0) - map.secondsFromBeat(4.0)) * kRate;
    std::int64_t played = 0;
    std::vector<std::int64_t> wraps;
    for (int block = 0; block < 8000 && wraps.size() < 3; ++block) {
        const auto& info = transport.tick(kBlock);
        if (info.loopWrapSample >= 0)
            wraps.push_back(played + info.loopWrapSample);
        else if (info.wrapsAtBlockEnd)
            wraps.push_back(played + kBlock);
        // A block's linear step at its own average tempo ends where the map puts its end.
        if (info.loopWrapSample < 0 && !info.wrapsAtBlockEnd)
            EXPECT_NEAR(info.startPpq + info.beatsPerSample() * kBlock, info.endPpq, 1e-9);
        played += kBlock;
    }
    ASSERT_EQ(wraps.size(), 3u);
    EXPECT_NEAR((double)wraps[0], passSamples, 1.5);
    EXPECT_NEAR((double)(wraps[1] - wraps[0]), passSamples, 1.5);
    EXPECT_NEAR((double)(wraps[2] - wraps[1]), passSamples, 1.5);
}
