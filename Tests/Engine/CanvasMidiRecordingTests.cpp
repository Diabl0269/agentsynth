// Recording a track from a module on the canvas (docs/timeline/transport.md#recording-from-a-canvas-module), at the
// engine: a step lands on its exact beat whatever the render (slices, workers, a loop, a count-in), every track on one
// source gets the same notes, and the lanes that carry them are handed out, kept and reused.
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/CanvasMidiSources.h"
#include "FourNoteSequencer.h"
#include "Modules/MidiKeyboardModule.h"
#include "Timeline/MidiRecorder.h"
#include "Timeline/MidiTakeLog.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <gtest/gtest.h>
#include <thread>
#include <tuple>
#include <vector>

namespace {

using synth::CanvasMidiLane;
using synth::CanvasMidiSources;
using synth::MidiRecorder;
using synth::TrackId;

constexpr double kRate = 44100.0; // 22050 samples a beat: no step of a 480-sample block falls on a block's edge
constexpr int kBlock = 480;
constexpr double kSamplesPerBeat = kRate / 2.0;

using Played = std::tuple<double, int, int>; // start beat, pitch, velocity

// The engine as a plug-in host runs it, with a sequencer that follows the transport.
struct Rig {
    explicit Rig(bool sliced = false, int workers = 0) {
        engine.setAutomationSlicingEnabled(sliced);
        engine.prepareForHost(kRate, kBlock, 2, 2);
        engine.setTrackWorkerCount(workers);
        engine.setMidiCaptureSink(&recorder);
        sequencer = juce::Uuid().toDashedString();
        engine.getGraph().addNode(synth::test::makeFourNoteSequencer())->properties.set("uuid", sequencer);
    }
    ~Rig() {
        engine.setMidiCaptureSink(nullptr);
        engine.releaseFromHost();
    }

    juce::AudioProcessorGraph::Node* nodeOf(const juce::String& uuid) {
        for (auto* node : engine.getGraph().getNodes())
            if (node->properties["uuid"].toString() == uuid)
                return node;
        return nullptr;
    }
    TrackId trackOn(const juce::String& uuid, int channel = 0) {
        const auto id = doc.addTrack(synth::TrackKind::Midi, "Take");
        doc.setTrackMidiInput(id, synth::canvasMidiInputId(uuid), "Sequencer", channel);
        return id;
    }
    int source(const juce::String& uuid) { return engine.getMidiInputSources().canvas().sourceFor(uuid); }
    void record(const std::vector<MidiRecorder::TakeTarget>& targets, double punchIn = 0.0) {
        engine.publishTimeline(doc);
        recorder.startRecording(targets, punchIn);
        engine.getTransport().play();
    }
    void renderBeats(double beats) {
        for (int i = 0; i < (int)std::ceil(beats * kSamplesPerBeat / kBlock); ++i) {
            juce::AudioBuffer<float> buffer(2, kBlock);
            buffer.clear();
            juce::MidiBuffer midi;
            engine.processHostBlock(buffer, midi);
        }
    }
    bool commit() { return recorder.stopAndCommit(doc, undo); }
    std::vector<Played> played(TrackId id) const {
        std::vector<Played> notes;
        for (const auto& clip : doc.getTrack(id)->clips)
            for (const auto& note : clip.notes)
                notes.emplace_back(clip.startBeat + note.startBeat, note.pitch, note.velocity);
        std::sort(notes.begin(), notes.end());
        return notes;
    }

    AudioEngine engine{AudioEngine::HostMode::Hosted};
    MidiRecorder recorder;
    synth::TimelineDoc doc;
    AppUndoManager undo;
    juce::String sequencer;
};

const std::vector<Played> kFirstBar{{0.0, 60, 100}, {1.0, 61, 100}, {2.0, 62, 100}, {3.0, 63, 100}};

} // namespace

// Exact beats, in a hosted engine, one pass or sliced, without or with track workers.
TEST(CanvasMidiRecordingTest, EveryStepIsRecordedOnItsExactBeatHoweverTheBlockIsRendered) {
    for (const bool sliced : {false, true})
        for (const int workers : {0, 2}) {
            SCOPED_TRACE(juce::String(sliced ? "sliced, " : "one pass, ") + juce::String(workers) + " workers");
            Rig rig(sliced, workers);
            const auto track = rig.trackOn(rig.sequencer);
            rig.engine.publishTimeline(rig.doc);
            rig.record({{track, rig.source(rig.sequencer), 0}});
            rig.renderBeats(3.9);
            ASSERT_TRUE(rig.commit());
            EXPECT_EQ(rig.played(track), kFirstBar);
            EXPECT_FALSE(rig.recorder.hadOverrun());
        }
}

TEST(CanvasMidiRecordingTest, TwoTracksOnOneSequencerRecordTheSameNotesAndAllInputsHearsNone) {
    Rig rig;
    const auto first = rig.trackOn(rig.sequencer);
    const auto second = rig.trackOn(rig.sequencer);
    const auto otherChannel = rig.trackOn(rig.sequencer, 9);
    const auto every = rig.doc.addTrack(synth::TrackKind::Midi, "All MIDI inputs");
    rig.engine.publishTimeline(rig.doc);
    const int source = rig.source(rig.sequencer);
    ASSERT_GE(source, CanvasMidiSources::kFirstSource);
    rig.record(
        {{first, source, 0}, {second, source, 0}, {otherChannel, source, 9}, {every, MidiRecorder::kAnySource, 0}});
    rig.renderBeats(3.9);
    ASSERT_TRUE(rig.commit());
    EXPECT_EQ(rig.played(first), kFirstBar);
    EXPECT_EQ(rig.played(second), kFirstBar);
    EXPECT_TRUE(rig.played(otherChannel).empty()) << "the track's channel filters a sequencer like a keyboard";
    EXPECT_TRUE(rig.played(every).empty()) << "All MIDI inputs stays the devices";
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_TRUE(rig.played(first).empty());
    EXPECT_TRUE(rig.played(second).empty()) << "the take is one undo step";
}

// The step on the downbeat the count-in ends at is the first note of the take, and none of the count-in's are in it.
TEST(CanvasMidiRecordingTest, TheStepOnThePunchInIsKeptAndTheCountInIsNot) {
    for (const double punchIn : {1.0, 2.0, 3.0}) {
        SCOPED_TRACE(punchIn);
        Rig rig;
        const auto track = rig.trackOn(rig.sequencer);
        rig.engine.publishTimeline(rig.doc);
        rig.record({{track, rig.source(rig.sequencer), 0}}, punchIn);
        rig.renderBeats(3.9);
        ASSERT_TRUE(rig.commit());
        EXPECT_EQ(rig.played(track), std::vector<Played>(kFirstBar.begin() + (int)punchIn, kFirstBar.end()));
    }
}

// A punch recorded by playing takes a sequencer's steps too, and ends where the playhead is moved: the step after the
// jump is not in the take, though the sequencer plays it.
TEST(CanvasMidiRecordingTest, APunchRecordedByPlayingKeepsTheStepsUpToAJump) {
    for (const bool jump : {false, true}) {
        SCOPED_TRACE(jump ? "moved" : "played through");
        Rig rig;
        const auto track = rig.trackOn(rig.sequencer);
        rig.engine.publishTimeline(rig.doc);
        synth::PunchWindow punch{1.0, 4.0, 0.5, true};
        punch.onlyPass = 0;
        rig.recorder.startRecording({{track, rig.source(rig.sequencer), 0}}, 1.0, punch);
        rig.engine.getTransport().play();
        rig.renderBeats(2.5);
        if (jump)
            rig.engine.getTransport().locateBeat(2.9);
        rig.renderBeats(jump ? 1.0 : 1.4);
        ASSERT_TRUE(rig.commit());
        EXPECT_EQ(rig.played(track), std::vector<Played>(kFirstBar.begin() + 1, kFirstBar.end() - (jump ? 1 : 0)));
    }
}

// Every pass of a loop starts with the step at the loop's start, never lost to the wrap nor put at the loop's end.
TEST(CanvasMidiRecordingTest, ALoopRecordsTheStepAtItsStartOnEveryPass) {
    Rig rig;
    const auto track = rig.trackOn(rig.sequencer);
    ASSERT_TRUE(rig.engine.getTransport().setLoop(0.0, 2.0, true));
    rig.engine.publishTimeline(rig.doc);
    rig.record({{track, rig.source(rig.sequencer), 0}});
    rig.renderBeats(5.9); // three passes
    ASSERT_TRUE(rig.commit());
    int atStart = 0, atOne = 0;
    for (const auto& [beat, pitch, velocity] : rig.played(track)) {
        EXPECT_TRUE(beat == 0.0 || beat == 1.0) << beat;
        ++(beat == 0.0 ? atStart : atOne);
    }
    EXPECT_GE(atStart, 1);
    EXPECT_EQ(atStart, atOne) << "a pass lost its first step";
}

// A device that happens to carry the name of a deleted sequencer is not its stand-in.
TEST(CanvasMidiRecordingTest, ADeletedSourceRecordsNothingAndKeepsItsNumberForWhenItIsBack) {
    Rig rig;
    const auto track = rig.trackOn(rig.sequencer);
    rig.engine.publishTimeline(rig.doc);
    const int source = rig.source(rig.sequencer);
    const auto node = juce::AudioProcessorGraph::Node::Ptr(rig.nodeOf(rig.sequencer));
    rig.engine.getGraph().removeNode(node->nodeID);
    rig.record({{track, source, 0}});
    rig.renderBeats(2.0);
    EXPECT_FALSE(rig.commit());
    EXPECT_EQ(rig.source(rig.sequencer), source);
}

namespace {
struct Lanes {
    juce::AudioProcessorGraph graph;
    CanvasMidiSources sources;
    std::vector<MidiKeyboardModule*> modules;
    int drains = 0;
    explicit Lanes(int count) {
        for (int i = 0; i < count; ++i) {
            auto node = graph.addNode(std::make_unique<MidiKeyboardModule>());
            node->properties.set("uuid", uuid(i));
            modules.push_back(static_cast<MidiKeyboardModule*>(node->getProcessor()));
        }
    }
    static juce::String uuid(int i) { return "module-" + juce::String(i); }
    void want(int from, int to) {
        std::vector<juce::String> uuids;
        for (int i = from; i < to; ++i)
            uuids.push_back(uuid(i));
        sources.setWanted(uuids, graph, [this] { ++drains; });
    }
};
} // namespace

TEST(CanvasMidiSourcesTest, ALaneStaysWithItsModuleUntilEveryLaneIsTaken) {
    constexpr int kAll = CanvasMidiSources::kMaxSources;
    Lanes lanes(kAll + 2);
    lanes.want(0, 1);
    const int first = lanes.sources.sourceFor(Lanes::uuid(0));
    lanes.want(1, 2);
    EXPECT_EQ(lanes.sources.sourceFor(Lanes::uuid(0)), first) << "a track letting go keeps the number for an undo";
    lanes.want(1, kAll);
    EXPECT_EQ(lanes.drains, 0);

    lanes.want(1, kAll + 1); // one more module than lanes: the one nobody wants gives its lane up
    EXPECT_EQ(lanes.drains, 1) << "the running pass is waited for before the lane is written by another module";
    EXPECT_EQ(lanes.sources.sourceFor(Lanes::uuid(0)), CanvasMidiSources::kNoSource);
    EXPECT_GT(lanes.sources.sourceFor(Lanes::uuid(kAll)), first) << "a number is never given out twice";

    lanes.want(1, kAll + 2); // 33 wanted
    EXPECT_EQ(lanes.sources.sourceFor(Lanes::uuid(kAll + 1)), CanvasMidiSources::kNoSource)
        << "the 33rd records nothing rather than another module's notes";
}

TEST(CanvasMidiSourcesTest, AFullLaneKeepsWhatFitsAndSaysSo) {
    CanvasMidiLane lane;
    juce::MidiBuffer midi;
    for (int i = 0; i < CanvasMidiLane::kMaxEventsPerPass + 1; ++i)
        midi.addEvent(juce::MidiMessage::noteOn(3, 60, (juce::uint8)90), i);
    midi.addEvent(juce::MidiMessage::controllerEvent(3, 1, 64), 0);
    lane.write(midi);
    EXPECT_EQ(lane.end() - lane.begin(), CanvasMidiLane::kMaxEventsPerPass);
    EXPECT_TRUE(lane.overran());
    EXPECT_EQ(lane.getNoteCount(3), (std::uint32_t)CanvasMidiLane::kMaxEventsPerPass + 1);
    EXPECT_EQ(lane.getNoteCount(1), 0u);
    lane.clear();
    EXPECT_EQ(lane.end(), lane.begin());
    EXPECT_FALSE(lane.overran());
}

TEST(CanvasMidiSourcesTest, OnlySequencersAndTheKeyboardAreSources) {
    for (const char* type : {"Sequencer", "Poly Sequencer", "Drum Sequencer", "MIDI Keyboard"}) {
        const auto module = synth::AIStateMapper::createModule(type);
        ASSERT_NE(module, nullptr) << type;
        EXPECT_TRUE(CanvasMidiSources::canRecordFrom(module.get())) << type;
    }
    for (const char* type : {"Arpeggiator", "Oscillator", "LFO"})
        if (const auto module = synth::AIStateMapper::createModule(type))
            EXPECT_FALSE(CanvasMidiSources::canRecordFrom(module.get())) << type;
    EXPECT_FALSE(CanvasMidiSources::canRecordFrom(nullptr));
}

// The thread contract, for -fsanitize=thread: the message thread re-points and recycles lanes and reads the counts
// while an audio thread renders into them and reads them.
TEST(CanvasMidiSourcesTest, LanesMoveBetweenModulesWhileTheAudioThreadRenders) {
    Lanes lanes(CanvasMidiSources::kMaxSources + 4);
    for (auto* module : lanes.modules)
        module->prepareToPlay(kRate, kBlock);
    std::atomic<bool> stop{false};
    std::atomic<std::uint32_t> passes{0};
    std::uint32_t seen = 0;
    std::thread audio([&] {
        juce::AudioBuffer<float> buffer(2, kBlock);
        for (bool on = true; !stop.load(); on = !on) {
            lanes.sources.beginPass();
            for (auto* module : lanes.modules) {
                juce::MidiBuffer midi;
                midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)90), 0);
                module->processBlock(buffer, midi);
            }
            lanes.sources.forEachWithNotes(
                [&](int, const CanvasMidiLane& lane) { seen += (std::uint32_t)(lane.end() - lane.begin()); });
            passes.fetch_add(1);
        }
    });
    // As the engine's own drain: two whole passes later, none that began before the call is left.
    const auto drain = [&] {
        for (const auto from = passes.load(); passes.load() < from + 2;)
            std::this_thread::yield();
    };
    for (int round = 0; round < 60; ++round) {
        std::vector<juce::String> uuids;
        for (int i = round % 4; i < CanvasMidiSources::kMaxSources + round % 4; ++i)
            uuids.push_back(Lanes::uuid(i));
        lanes.sources.setWanted(uuids, lanes.graph, drain);
        for (const auto& uuid : uuids)
            lanes.sources.getNoteCount(lanes.sources.sourceFor(uuid), 1);
    }
    drain();
    stop = true;
    audio.join();
    EXPECT_GE(passes.load(), 2u);
    juce::ignoreUnused(seen);
}
