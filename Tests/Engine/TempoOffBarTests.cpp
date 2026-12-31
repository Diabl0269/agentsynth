// Tempo changes between bar lines: the bars stay where the time signatures put them, seconds are the integral of the
// tempo, a change past the end of a shortened bar is held just inside it, and saving, the tempo field and the MIDI
// export keep each change's own place.

#include "Timeline/MidiClipFile.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/BarSpan.h"
#include "Transport/TempoMap.h"
#include "Transport/TransportService.h"
#include <cmath>
#include <gtest/gtest.h>
#include <limits>

using synth::TempoChange;
using synth::TempoChangeList;
using synth::TempoMapData;
using synth::TempoPosition;
using synth::TransportDoc;
using synth::TransportService;

namespace {
constexpr double kTick = 1.0 / synth::kTempoTicksPerBeat;

TempoChangeList changesOf(std::initializer_list<TempoChange> items) {
    TempoChangeList list;
    for (const auto& item : items)
        EXPECT_TRUE(list.put(item));
    return list;
}

TempoChange tempoAt(int bar, double offset, double bpm, bool ramp = false) { return {bar, bpm, 0, 0, ramp, offset}; }

double integratedSeconds(const TempoMapData& map, double beat) {
    constexpr int kStepsPerBeat = 8192;
    const int steps = (int)std::lround(beat * kStepsPerBeat);
    double seconds = 0.0;
    for (int i = 0; i < steps; ++i)
        seconds += beat / steps * 60.0 / map.bpmAtBeat((i + 0.5) * beat / steps);
    return seconds;
}

juce::var savedWith(const juce::String& changesJson) {
    auto saved = TransportDoc{}.toVar();
    saved.getDynamicObject()->setProperty("tempoChanges", juce::JSON::parse(changesJson));
    return saved;
}
} // namespace

// Regression test for FRO3486: every tempo change sat on a bar line.
TEST(TempoOffBarMapTest, OffBarTemposNeverMoveABarLine) {
    const std::vector<TempoChangeList> meters{
        {},
        changesOf({{3, 0.0, 3, 4}}),
        changesOf({{1, 0.0, 7, 8}, {4, 90.0, 5, 4}, {5, 0.0, 1, 32}, {9, 0.0, 64, 1}, {11, 0.0, 6, 8}})};
    for (const auto& plain : meters) {
        auto withTempos = plain;
        for (const auto& change :
             {tempoAt(0, 1.5, 90.0), tempoAt(1, 0.25, 70.0), tempoAt(1, 3.0, 140.0, true), tempoAt(3, 1.0 / 3.0, 60.0),
              tempoAt(5, 0.5, 200.0), tempoAt(9, 200.0, 50.0), tempoAt(12, 2.0, 100.0)})
            ASSERT_TRUE(withTempos.put(change));
        const TempoMapData expected(120.0, 4, 4, plain);
        const TempoMapData map(120.0, 4, 4, withTempos);
        EXPECT_EQ(map.hasMeterChanges(), expected.hasMeterChanges());
        for (int bar = 0; bar < 20; ++bar) {
            EXPECT_EQ(map.beatOfBar(bar), expected.beatOfBar(bar)) << "bar " << bar;
            EXPECT_EQ(map.segmentAtBar(bar).beatsPerBar(), expected.segmentAtBar(bar).beatsPerBar()) << "bar " << bar;
        }
        for (double beat = 0.0; beat < 330.0; beat += 0.0625)
            ASSERT_EQ(map.barAtBeat(beat), expected.barAtBeat(beat)) << "beat " << beat;
        for (int i = 1; i < map.segmentCount(); ++i)
            EXPECT_GT(map.segment(i).startBeat, map.segment(i - 1).startBeat);
    }
}

TEST(TempoOffBarMapTest, TwoChangesInOneBarAndOneInsideBarOneEachPlayFromTheirBeat) {
    const TempoMapData map(120.0, 4, 4,
                           changesOf({tempoAt(0, 2.0, 60.0), tempoAt(2, 1.0, 100.0), tempoAt(2, 3.5, 150.0)}));
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(1.99), 120.0);
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(2.0), 60.0);
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(8.0), 60.0);
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(9.0), 100.0);
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(11.5), 150.0);
    EXPECT_DOUBLE_EQ(map.secondsFromBeat(9.0), 2 * 0.5 + 7 * 1.0);
}

TEST(TempoOffBarMapTest, AnOffsetPastTheEndOfAShortenedBarIsHeldInsideItAndLosesNoTimeSignature) {
    // Bar 3 is 2/4 now, so 2.5 and 3 beats into it are both past its end; bar 4 changes the signature again.
    const auto changes = changesOf({{2, 0.0, 2, 4}, tempoAt(2, 2.5, 80.0), tempoAt(2, 3.0, 90.0), {3, 0.0, 3, 4}});
    const TempoMapData map(120.0, 4, 4, changes);
    ASSERT_EQ(map.segmentCount(), 4) << "both offsets land on one place, and the later one plays there";
    EXPECT_DOUBLE_EQ(map.beatOf({2, 2.5}), 10.0 - kTick);
    EXPECT_DOUBLE_EQ(map.beatOf({2, 3.0}), 10.0 - kTick);
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(9.9), 120.0);
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(10.0), 90.0);
    EXPECT_EQ(map.segmentAtBar(3).numerator, 3);
    EXPECT_DOUBLE_EQ(map.beatOfBar(4), 13.0);
    EXPECT_DOUBLE_EQ(changes.items[2].offset, 3.0) << "the song keeps the place it was given";
}

TEST(TempoOffBarMapTest, ARampEndingInsideABarIsTheIntegralOfItsTempo) {
    const TempoMapData map(120.0, 4, 4, changesOf({tempoAt(1, 2.0, 60.0, true), tempoAt(2, 1.5, 180.0)}));
    EXPECT_NEAR(map.bpmAtBeat(3.0), 90.0, 1e-9);
    EXPECT_NEAR(map.secondsFromBeat(6.0), 6.0 * std::log(2.0), 1e-9);
    for (double beat : {1.0, 5.75, 6.0, 9.5, 14.0}) {
        EXPECT_NEAR(map.secondsFromBeat(beat), integratedSeconds(map, beat), 1e-6) << beat;
        EXPECT_NEAR(map.beatFromSeconds(map.secondsFromBeat(beat)), beat, 1e-9) << beat;
    }
}

TEST(TempoOffBarMapTest, ABeatFindsItsBarAndTickAndNoiseAroundABarLineIsTheBarLine) {
    const TempoMapData map(120.0, 4, 4, changesOf({{2, 0.0, 7, 8}}));
    EXPECT_EQ(map.positionOf(6.0), TempoPosition(1, 2.0));
    EXPECT_EQ(map.positionOf(8.0 + 1e-7), TempoPosition(2));
    EXPECT_EQ(map.positionOf(8.0 - 1e-7), TempoPosition(2));
    EXPECT_EQ(map.positionOf(11.5 - 1e-7), TempoPosition(3)) << "the end of a 7/8 bar is the next bar's line";
    EXPECT_EQ(map.positionOf(-1.0), TempoPosition());
    for (double step : {1.0 / 3.0, 1.0 / 48.0, 3.0 / 64.0, 1.0 / 960.0})
        EXPECT_DOUBLE_EQ(TempoPosition(0, step).offsetBeats(), step) << "grid steps are exact";
}

TEST(TempoOffBarListTest, ChangesAreKeyedByBarAndTickSoNoiseNeverMakesASecondOne) {
    auto changes = changesOf({tempoAt(4, 2.0, 90.0), {4, 80.0, 3, 4}, tempoAt(4, 1.0, 70.0)});
    ASSERT_EQ(changes.count, 3);
    EXPECT_DOUBLE_EQ(changes.items[0].bpm, 80.0);
    EXPECT_DOUBLE_EQ(changes.items[1].bpm, 70.0);
    ASSERT_TRUE(changes.put(tempoAt(4, 2.0 + 1e-9, 95.0)));
    EXPECT_EQ(changes.count, 3);
    EXPECT_EQ(changes.items[2], tempoAt(4, 2.0, 95.0));
    EXPECT_DOUBLE_EQ(changes.atBar(4)->bpm, 80.0) << "a plain bar is its line";
    changes.remove(4);
    EXPECT_EQ(changes.atBar(4), nullptr);
    EXPECT_EQ(changes.count, 2) << "the changes inside the bar stay";
}

TEST(TempoOffBarListTest, OnlyAscendingPlacesOffBarOneAreValidAndASignatureNeedsABarLine) {
    const auto listOf = [](std::initializer_list<TempoChange> items) {
        TempoChangeList list;
        for (const auto& item : items)
            list.items[(std::size_t)list.count++] = item;
        return list;
    };
    EXPECT_TRUE(synth::isValidTempoChangeList(listOf({tempoAt(0, 1.0, 90.0), tempoAt(0, 2.0, 80.0)})));
    EXPECT_FALSE(synth::isValidTempoChangeList(listOf({tempoAt(0, 0.0, 90.0)})));
    EXPECT_FALSE(synth::isValidTempoChangeList(listOf({tempoAt(0, 1e-9, 90.0)}))) << "that is bar 1's line";
    EXPECT_FALSE(synth::isValidTempoChangeList(listOf({tempoAt(2, 2.0, 90.0), tempoAt(2, 2.0 + 1e-9, 80.0)})));
    EXPECT_FALSE(synth::isValidTempoChangeList(listOf({tempoAt(2, 2.0, 90.0), tempoAt(2, 1.0, 80.0)})));
    EXPECT_FALSE(synth::isValidTempoChangeList(listOf({{2, 90.0, 3, 4, false, 1.0}})));
    for (double bad : {-1.0, synth::kMaxTempoOffsetBeats, std::numeric_limits<double>::quiet_NaN(),
                       std::numeric_limits<double>::infinity()})
        EXPECT_FALSE(synth::isValidTempoChangeList(listOf({tempoAt(2, bad, 90.0)}))) << bad;
}

TEST(TempoOffBarSaveTest, AnOffBarChangeRoundTripsExactlyAndOlderProjectsSaveUnchanged) {
    TransportDoc doc;
    doc.changes = changesOf({tempoAt(0, 1.0 / 3.0, 90.0), tempoAt(2, 2.0, 60.0, true), {5, 100.0, 3, 4}});
    const auto text = juce::JSON::toString(doc.toVar());
    TransportDoc loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(text)));
    EXPECT_EQ(loaded, doc);
    EXPECT_EQ(loaded.changes.items[0].offset, doc.changes.items[0].offset);
    EXPECT_EQ(juce::JSON::toString(loaded.toVar()), text);

    const juce::String old =
        R"({"bpm": 120.0, "timeSigNum": 4, "timeSigDen": 4, "loopStartBeat": 0.0, "loopEndBeat": 4.0,)"
        R"( "loopEnabled": false, "tempoChanges": [{"bar": 8, "bpm": 90.0, "ramp": true}, {"bar": 12, "timeSigNum": 6, "timeSigDen": 8}]})";
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(old)));
    ASSERT_EQ(loaded.changes.count, 2);
    EXPECT_EQ(juce::JSON::toString(loaded.toVar(), true), juce::JSON::toString(juce::JSON::parse(old), true));
}

TEST(TempoOffBarSaveTest, AMalformedOffsetDropsTheListAndKeepsTheTempo) {
    for (const char* bad :
         {R"([{"bar": 4, "bpm": 60, "offsetBeats": "2"}])", R"([{"bar": 4, "bpm": 60, "offsetBeats": -1}])",
          R"([{"bar": 4, "bpm": 60, "offsetBeats": 256}])", R"([{"bar": 0, "bpm": 60, "offsetBeats": 0}])",
          R"([{"bar": 4, "timeSigNum": 3, "timeSigDen": 4, "offsetBeats": 1}])",
          R"([{"bar": 4, "bpm": 60, "offsetBeats": 2}, {"bar": 4, "bpm": 70, "offsetBeats": 1}])"}) {
        TransportDoc loaded;
        ASSERT_TRUE(loaded.fromVar(savedWith(bad)));
        EXPECT_EQ(loaded.changes.count, 0) << bad;
        EXPECT_DOUBLE_EQ(loaded.bpm, 120.0);
    }
}

TEST(TempoOffBarTransportTest, TheTempoFieldEditsTheChangeAtOrBeforeThePlayheadNotALaterOneInTheBar) {
    TransportService transport;
    transport.prepare(48000.0, 512);
    ASSERT_TRUE(transport.setTempoChanges(changesOf({tempoAt(2, 1.0, 90.0), tempoAt(2, 3.0, 70.0)})));
    ASSERT_TRUE(transport.setBpmAt(10.0, 100.0)); // beat 3 of bar 3, between the two
    EXPECT_DOUBLE_EQ(transport.getDocumentState().changes.items[0].bpm, 100.0);
    EXPECT_DOUBLE_EQ(transport.getDocumentState().changes.items[1].bpm, 70.0);
    ASSERT_TRUE(transport.setBpmAt(8.5, 130.0)); // the bar has begun, neither change has
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 130.0);
    ASSERT_TRUE(transport.setBpmAt(11.0, 75.0));
    EXPECT_DOUBLE_EQ(transport.getDocumentState().changes.items[1].bpm, 75.0);
}

TEST(TempoOffBarTransportTest, TheReadoutKeepsCountingItsBarsPastAChangeInsideOne) {
    TransportService transport;
    transport.prepare(48000.0, 512);
    ASSERT_TRUE(transport.setTempoChanges(changesOf({tempoAt(1, 2.0, 60.0)})));
    for (const auto& [beat, bar] : {std::pair{5.0, 1}, {6.5, 1}, {7.9, 1}, {8.5, 2}}) {
        ASSERT_TRUE(transport.locateBeat(beat));
        transport.tick(16);
        const auto position = transport.getPositionSnapshot();
        EXPECT_EQ(position.barIndex, bar) << beat;
        EXPECT_DOUBLE_EQ(position.barStartPpq, bar * 4.0) << beat;
        EXPECT_DOUBLE_EQ(position.bpm, beat < 6.0 ? 120.0 : 60.0) << beat;
    }
}

TEST(TempoOffBarTransportTest, ALoopAcrossARampEndingInsideABarLastsItsIntegral) {
    constexpr double kRate = 48000.0;
    constexpr int kBlock = 441;
    TransportService transport;
    transport.prepare(kRate, kBlock);
    ASSERT_TRUE(transport.setTempoChanges(changesOf({tempoAt(1, 2.5, 60.0, true)})));
    ASSERT_TRUE(transport.setLoop(3.0, 9.0, true));
    ASSERT_TRUE(transport.locateBeat(3.0));
    ASSERT_TRUE(transport.play());
    const auto& map = transport.getTempoMap();
    const double passSamples = (map.secondsFromBeat(9.0) - map.secondsFromBeat(3.0)) * kRate;
    std::int64_t played = 0;
    std::vector<std::int64_t> wraps;
    for (int block = 0; block < 8000 && wraps.size() < 3; ++block) {
        const auto& info = transport.tick(kBlock);
        if (info.loopWrapSample >= 0)
            wraps.push_back(played + info.loopWrapSample);
        else if (info.wrapsAtBlockEnd)
            wraps.push_back(played + kBlock);
        played += kBlock;
    }
    ASSERT_EQ(wraps.size(), 3u);
    for (int pass = 0; pass < 3; ++pass)
        EXPECT_NEAR((double)wraps[(size_t)pass], passSamples * (pass + 1), 4.0);
}

TEST(TempoOffBarExportTest, TheMidiFileHasTheTempoInsideTheBarAndNoTimeSignatureThere) {
    synth::TimelineDoc doc;
    const auto clip = doc.addClip(doc.addTrack(synth::TrackKind::Midi, "Track 1"), 0.0, 32.0, "Clip");
    synth::MidiNote note;
    note.startBeat = 0.0;
    note.lengthBeats = 1.0;
    note.pitch = 60;
    note.velocity = 100;
    note.channel = 1;
    ASSERT_TRUE(doc.addNote(clip, note).isValid());
    synth::MidiClipFile::ArrangementExportOptions options;
    const TempoMapData map(120.0, 4, 4, changesOf({tempoAt(1, 2.0, 60.0), {4, 90.0, 3, 4}}));
    synth::MidiClipFile::setTempoFromMap(options, map);
    const auto file = juce::File::createTempFile(".mid");
    ASSERT_TRUE(synth::MidiClipFile::exportArrangementToFile(doc, options, file));

    juce::MidiFile midi;
    {
        juce::FileInputStream stream(file);
        ASSERT_TRUE(midi.readFrom(stream));
    }
    std::vector<double> tempos, signatures;
    for (const auto* event : *midi.getTrack(0)) {
        const double beat = event->message.getTimeStamp() / midi.getTimeFormat();
        if (event->message.isTempoMetaEvent())
            tempos.push_back(beat);
        if (event->message.isTimeSignatureMetaEvent())
            signatures.push_back(beat);
    }
    EXPECT_EQ(tempos, (std::vector<double>{0.0, 6.0, 16.0}));
    EXPECT_EQ(signatures, (std::vector<double>{0.0, 16.0}));
    file.deleteFile();
}

TEST(TempoOffBarWordingTest, APlaceReadsAsBarBeatAndTicks) {
    const TempoMapData map;
    EXPECT_EQ(synth::bars::positionText(map, 8.0, true), "3");
    EXPECT_EQ(synth::bars::positionText(map, 10.0, true), "3.3");
    EXPECT_EQ(synth::bars::positionText(map, 9.5, true), "3.2.480");
    EXPECT_EQ(synth::bars::positionText(map, 8.0 + 1.0 / 16.0, true), "3.1.060");
    EXPECT_EQ(synth::bars::positionText(map, 9.5, false), "3.2");
}
