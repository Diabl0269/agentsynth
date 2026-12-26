// The song's tempo and meter map: converting beats, bars and seconds through every change, the transport setters and
// readouts that use it, saving, and the things that lay clips and snap against it.

#include "../App/MainComponent/MainComponentTestFixture.h"
#include "../TestWait.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/RecordTapModule.h"
#include "Timeline/MidiClipFile.h"
#include "Timeline/TakeComp.h"
#include "Timeline/TakePlacement.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/TempoMap.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/TimelineViewState.h"
#include <atomic>
#include <gtest/gtest.h>
#include <thread>

using synth::TempoChange;
using synth::TempoChangeList;
using synth::TempoMapData;
using synth::TransportDoc;
using synth::TransportService;

namespace {
TempoChangeList changesOf(std::initializer_list<TempoChange> items) {
    TempoChangeList list;
    for (const auto& item : items)
        list.put(item);
    return list;
}

// Records `seconds` of the whole mix over the loop beats 0-loopEnd of a song with `changes`, feeding the master tap by
// hand, and returns the takes the recording was cut into.
void recordLoopTakes(const juce::File& bundleDir, double loopEnd, const TempoChangeList& changes, double seconds,
                     std::vector<synth::Take>& takes) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    ASSERT_TRUE(mc.saveProjectForTest(bundleDir));

    auto& doc = mc.getTimelineDoc();
    const auto track = doc.addTrack(synth::TrackKind::Audio, "Audio 1");
    ASSERT_TRUE(doc.setTrackAudioInput(track, {synth::AudioInputChoice::Kind::WholeMix}));
    ASSERT_TRUE(doc.setTrackArmed(track, true));
    auto& transport = mc.getAudioEngine().getTransport();
    ASSERT_TRUE(transport.setTempoChanges(changes));
    ASSERT_TRUE(transport.setLoop(0.0, loopEnd, true));
    transport.tick(512);

    auto& bar = mc.getTimelinePanel().getTransportBar();
    bar.setCountInBars(0);
    bar.getRecordButton().onClick();
    RecordTapModule* tap = nullptr;
    for (auto* node : mc.getAudioEngine().getGraph().getNodes())
        if (auto* found = dynamic_cast<RecordTapModule*>(node->getProcessor()))
            tap = found;
    ASSERT_NE(tap, nullptr);
    ASSERT_TRUE(tap->isCapturing());

    const double rate = transport.getPositionSnapshot().sampleRate;
    ASSERT_GT(rate, 0.0);
    const auto frames = (juce::int64)std::llround(seconds * rate);
    juce::MidiBuffer midi;
    std::vector<std::pair<float, float>> peaks;
    for (juce::int64 pushed = 0; pushed < frames;) {
        juce::AudioBuffer<float> buffer(2, (int)std::min((juce::int64)512, frames - pushed));
        buffer.clear();
        tap->processBlock(buffer, midi);
        pushed += buffer.getNumSamples();
        // Faster than real time: let the writer drain before the ring can fill.
        if (pushed % (64 * 512) == 0)
            ASSERT_TRUE(synth::test::waitUntil([&] {
                tap->copyLivePeaks(peaks);
                return (juce::int64)(peaks.size() / 2) * RecordTapModule::kPeakBucketSize >= pushed - 512;
            }));
    }
    ASSERT_FALSE(tap->hadOverrun());
    bar.getRecordButton().onClick();

    const auto* recorded = doc.getTrack(track);
    ASSERT_NE(recorded, nullptr);
    ASSERT_FALSE(recorded->takeLanes.empty());
    takes.clear();
    for (const auto& lane : recorded->takeLanes) // one pass per lane, the first at the top
        for (const auto& clip : lane.clips)
            takes.push_back({clip.assetRef, clip.sourceStartSeconds, clip.startBeat, clip.lengthBeats, clip.name});
}

void expectWholePasses(const std::vector<synth::Take>& takes, std::size_t count, double passSeconds, double loopEnd) {
    ASSERT_EQ(takes.size(), count);
    for (std::size_t i = 0; i < count; ++i) {
        EXPECT_NEAR(takes[i].sourceStartSeconds, (double)i * passSeconds, 0.02) << "take " << i;
        EXPECT_NEAR(takes[i].lengthBeats, loopEnd, 0.05) << "take " << i;
    }
}
} // namespace

// Regression test for FRO3292: a slower tempo after the loop lost the last pass of a loop recording.
TEST_F(MainComponentTest, ASlowerTempoAfterTheLoopKeepsEveryRecordedPass) {
    std::vector<synth::Take> takes;
    recordLoopTakes(tempRoot.getChildFile("Slow.agsproj"), 4.0, changesOf({{2, 60.0, 0, 0}}), 8.0, takes);
    expectWholePasses(takes, 4, 2.0, 4.0);
}

// Regression test for FRO3292: a faster tempo after the loop cut takes past the end of the recording.
TEST_F(MainComponentTest, AFasterTempoAfterTheLoopAddsNoTakesPastTheRecording) {
    std::vector<synth::Take> takes;
    recordLoopTakes(tempRoot.getChildFile("Fast.agsproj"), 4.0, changesOf({{2, 240.0, 0, 0}}), 8.0, takes);
    expectWholePasses(takes, 4, 2.0, 4.0);
}

// Regression test for FRO3292: a tempo change inside the loop cut the last pass short.
TEST_F(MainComponentTest, ATempoChangeInsideTheLoopCutsWholePasses) {
    std::vector<synth::Take> takes;
    recordLoopTakes(tempRoot.getChildFile("Inside.agsproj"), 8.0, changesOf({{1, 60.0, 0, 0}}), 12.0, takes);
    expectWholePasses(takes, 2, 6.0, 8.0);
}

TEST(TempoMapDataTest, BeatsSecondsAndBarsRunThroughEveryChange) {
    const TempoMapData map(120.0, 4, 4, changesOf({{8, 60.0, 0, 0}, {10, 0.0, 3, 4}}));
    EXPECT_DOUBLE_EQ(map.secondsFromBeat(32.0), 16.0);
    EXPECT_DOUBLE_EQ(map.secondsFromBeat(36.0), 20.0);
    EXPECT_DOUBLE_EQ(map.beatFromSeconds(20.0), 36.0);
    EXPECT_DOUBLE_EQ(map.beatOfBar(10), 40.0);
    EXPECT_DOUBLE_EQ(map.beatOfBar(11), 43.0);
    EXPECT_EQ(map.barAtBeat(42.9), 10);
    EXPECT_EQ(map.barAtBeat(43.0), 11);
    EXPECT_DOUBLE_EQ(map.averageBpm(28.0, 36.0), 80.0); // 2 s and 4 s for eight beats
    EXPECT_FALSE(map.singleTempoIn(28.0, 36.0));
    EXPECT_TRUE(map.singleTempoIn(32.0, 48.0));
}

TEST(TempoMapDataTest, AMapWithoutChangesMatchesTheSingleTempoMapExactly) {
    synth::PiecewiseTempoMap piecewise;
    piecewise.setSampleRate(44100.0);
    piecewise.setData(133.7, 4, 4, {});
    const synth::ConstantTempoMap constant(133.7, 44100.0);
    for (double beat : {0.0, 0.25, 3.75, 999.5})
        EXPECT_EQ(piecewise.sampleFromBeat(beat), constant.sampleFromBeat(beat));
    for (std::int64_t sample : {0, 441, 123456789})
        EXPECT_DOUBLE_EQ(piecewise.beatFromSample(sample), constant.beatFromSample(sample));
}

TEST(TempoChangeSaveTest, RoundTripsAndOldOrBrokenProjectsKeepTheirOneTempo) {
    TransportDoc doc;
    EXPECT_FALSE(doc.toVar().getDynamicObject()->hasProperty("tempoChanges"));
    doc.changes = changesOf({{8, 90.0, 0, 0}, {12, 0.0, 6, 8}});
    TransportDoc loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(juce::JSON::toString(doc.toVar()))));
    EXPECT_EQ(loaded, doc);

    auto broken = TransportDoc{}.toVar();
    broken.getDynamicObject()->setProperty("tempoChanges", juce::JSON::parse(R"([{"bar": 0, "bpm": 5000}])"));
    ASSERT_TRUE(loaded.fromVar(broken));
    EXPECT_EQ(loaded.changes.count, 0);
}

TEST(TempoChangeTransportTest, EditingAtTheCursorChangesTheStretchItIsIn) {
    TransportService transport;
    transport.prepare(48000.0, 512);
    ASSERT_TRUE(transport.setTempoChanges(changesOf({{8, 90.0, 0, 0}})));

    ASSERT_TRUE(transport.setBpmAt(40.0, 70.0));
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 120.0);
    EXPECT_DOUBLE_EQ(transport.getDocumentState().changes.items[0].bpm, 70.0);
    ASSERT_TRUE(transport.setBpmAt(2.0, 100.0));
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 100.0);
    EXPECT_EQ(transport.getDocumentState().changes.count, 1);
}

TEST(TempoChangeTransportTest, TheReadoutCountsBarsThroughAMeterChangeAndAnEditKeepsTheBeat) {
    TransportService transport;
    transport.prepare(48000.0, 512);
    ASSERT_TRUE(transport.setTempoChanges(changesOf({{2, 60.0, 3, 4}})));
    ASSERT_TRUE(transport.locateBeat(11.5));
    transport.tick(512);

    auto position = transport.getPositionSnapshot();
    EXPECT_NEAR(position.ppq, 11.5, 1.0e-4);
    EXPECT_EQ(position.barIndex, 3);
    EXPECT_DOUBLE_EQ(position.barStartPpq, 11.0);
    EXPECT_DOUBLE_EQ(position.bpm, 60.0);
    EXPECT_EQ(position.timeSigNumerator, 3);

    ASSERT_TRUE(transport.setTempoChanges(changesOf({{2, 30.0, 3, 4}})));
    transport.tick(512);
    EXPECT_NEAR(transport.getPositionSnapshot().ppq, 11.5, 1.0e-3);
}

TEST(TempoChangeClipTest, AnUnstretchedRecordingDoesNotJumpAtAChange) {
    const TempoMapData map(120.0, 4, 4, changesOf({{1, 60.0, 0, 0}}));
    double previous = -1.0;
    for (double beat = 0.0; beat <= 8.0; beat += 0.125) {
        const double frame =
            synth::sourcePositionForClipBeat(0.0, 0.0, 0.0, beat, map.segmentAtBeat(beat).bpm, 48000.0, &map);
        EXPECT_NEAR(frame, map.secondsFromBeat(beat) * 48000.0, 1.0e-6);
        EXPECT_GT(frame, previous);
        previous = frame;
    }
}

TEST(TempoChangeClipTest, ARecordedTakeIsPlacedThroughTheMap) {
    const TempoMapData map(120.0, 4, 4, changesOf({{1, 60.0, 0, 0}}));
    synth::TakePlacementInput input;
    input.takeLengthSamples = 48000 * 2;
    input.punchInBeat = 6.0; // 2 s of bar 1, then 2 beats at 60 bpm
    input.sampleRate = 48000.0;
    input.bpm = 60.0;
    input.tempoMap = &map;
    const auto placement = synth::computeTakePlacement(input);
    EXPECT_NEAR(placement.clipStartBeat, 6.0, 1.0e-9);
    EXPECT_NEAR(placement.clipLengthBeats, 2.0, 1.0e-9);
}

TEST(TempoChangeClipTest, TheMidiExportCarriesEveryChange) {
    synth::TimelineDoc doc;
    const auto track = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    const auto clip = doc.addClip(track, 0.0, 64.0, "Clip");
    synth::MidiNote note;
    note.startBeat = 0.0;
    note.lengthBeats = 1.0;
    note.pitch = 60;
    note.velocity = 100;
    note.channel = 1;
    ASSERT_TRUE(doc.addNote(clip, note).isValid());

    synth::MidiClipFile::ArrangementExportOptions options;
    options.tempoEvents = {{32.0, 60.0, 3, 4}};
    const auto file = juce::File::createTempFile(".mid");
    ASSERT_TRUE(synth::MidiClipFile::exportArrangementToFile(doc, options, file));

    juce::MidiFile midi;
    juce::FileInputStream stream(file);
    ASSERT_TRUE(midi.readFrom(stream));
    int slowTempoAt = -1;
    for (const auto* event : *midi.getTrack(0))
        if (event->message.isTempoMetaEvent() && event->message.getTempoSecondsPerQuarterNote() > 0.99)
            slowTempoAt = (int)event->message.getTimeStamp();
    EXPECT_EQ(slowTempoAt, 32 * midi.getTimeFormat());
    file.deleteFile();
}

TEST(TempoChangeSnapTest, TheGridRestartsAtEveryBarLineAfterAMeterChange) {
    const TempoMapData map(120.0, 4, 4, changesOf({{1, 0.0, 7, 8}}));
    synth::ui::TimelineViewState view;
    view.meter = &map;
    view.snap = synth::ui::TimelineViewState::Snap::Bar;
    view.snapEnabled = true;
    EXPECT_DOUBLE_EQ(view.snapBeat(7.4, 4.0), 7.5); // bars start at 0, 4, 7.5, 11
    EXPECT_DOUBLE_EQ(view.snapBeat(9.0, 4.0), 7.5);
    view.snap = synth::ui::TimelineViewState::Snap::Quarter;
    EXPECT_DOUBLE_EQ(view.snapBeat(8.4, 4.0), 8.5);
}

// The message thread hands lists to the audio thread while it ticks and another thread reads the position.
TEST(TempoChangeTransportTest, EditsWhileTheTransportTicksStayConsistent) {
    TransportService transport;
    transport.prepare(48000.0, 256);
    ASSERT_TRUE(transport.play());
    std::atomic<bool> running{true};
    std::thread audio([&] {
        while (running.load()) {
            const auto& info = transport.tick(256);
            EXPECT_GT(info.bpm, 0.0);
            EXPECT_GE(info.endPpq, info.startPpq);
        }
    });
    std::thread reader([&] {
        while (running.load())
            EXPECT_GE(transport.getPositionSnapshot().barIndex, 0);
    });
    for (int i = 1; i <= 400; ++i) {
        // Every other list ramps into its tempo, so the audio thread also rebuilds and reads ramping maps.
        TempoChange change{1 + i % 5, 60.0 + i % 90, 3, 4};
        change.ramp = i % 2 == 0;
        transport.setTempoChanges(changesOf({change}));
        EXPECT_EQ(transport.getTempoMap().segmentCount(), 2);
        std::this_thread::yield();
    }
    running.store(false);
    audio.join();
    reader.join();
}
