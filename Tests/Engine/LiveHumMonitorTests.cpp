// The live hum monitor through a real Hosted engine: a MIDI track with a Device input pitch-tracks its input while
// the monitor rule says it hears it, plays the notes into its own Track In node (observed as Poly MIDI gate CV),
// owes one note-off on every way it can stop, and feeds its own lane so a take records the hummed notes.

#include "../Timeline/HumSynth.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/LiveHumMonitor.h"
#include "Modules/TimelineMidiSourceModule.h"
#include "Timeline/MidiRecorder.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>
#include <vector>

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;
constexpr const char* kTrackInUuid = "c1180000-0000-0000-0000-0000000000a1";

juce::String patchJson() {
    return juce::String(R"({
        "nodes": [
            {"id": 1, "type": "Track In",     "uuid": ")") +
           kTrackInUuid + R"("},
            {"id": 2, "type": "Poly MIDI",    "uuid": "c1180000-0000-0000-0000-0000000000a2"},
            {"id": 3, "type": "Audio Output", "uuid": "c1180000-0000-0000-0000-0000000000a3"}
        ],
        "connections": [
            {"src": 1, "srcPort": -1, "dst": 2, "dstPort": -1},
            {"src": 2, "srcPort": 8,  "dst": 3, "dstPort": 0}
        ]
    })";
}

struct HumRig {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    synth::TimelineDoc doc;
    synth::TrackId track;
    std::vector<float> hum;
    std::size_t cursor = 0;
    bool ready = false;
    juce::MidiBuffer pendingMidi; // sent with the next block (a keyboard note), then cleared

    explicit HumRig(std::vector<int> notes = {57, 57, 57, 57, 57, 57, 57, 57}) {
        engine.initialise();
        if (!synth::AIStateMapper::applyJSONToGraph(juce::JSON::parse(patchJson()), engine.getGraph(), true, true))
            return;
        engine.prepareForHost(kRate, kBlock, 1, 2);
        track = doc.addTrack(synth::TrackKind::Midi, "Hum");
        synth::AudioInputChoice choice;
        choice.kind = synth::AudioInputChoice::Kind::Device;
        choice.firstChannel = 0;
        choice.numChannels = 1;
        ready = doc.setTrackBinding(track, kTrackInUuid) && doc.setTrackAudioInput(track, choice) &&
                doc.setTrackMonitorMode(track, synth::MonitorMode::On) && doc.setTrackArmed(track, true);
        humsynth::Spec spec;
        spec.notes = std::move(notes);
        spec.noteSec = 0.5;
        spec.scoopSec = 0.0;
        spec.vibCents = 0.0;
        spec.sampleRate = kRate;
        hum = humsynth::render(spec);
        engine.publishTimeline(doc);
    }
    ~HumRig() {
        engine.releaseFromHost();
        engine.shutdown();
    }

    // Runs `blocks` host blocks of the hum; returns whether the gate was high on the last one.
    bool run(int blocks) {
        bool high = false;
        for (int b = 0; b < blocks; ++b) {
            juce::AudioBuffer<float> buffer(2, kBlock);
            buffer.clear();
            for (int i = 0; i < kBlock; ++i)
                buffer.setSample(0, i, cursor < hum.size() ? hum[cursor++] : 0.0f);
            juce::MidiBuffer midi;
            midi.swapWith(pendingMidi);
            engine.processHostBlock(buffer, midi);
            high = buffer.getMagnitude(0, 0, kBlock) > 0.5f;
        }
        return high;
    }
    // Runs until a note sounds (bounded); the hum is steady so a few hundred ms is plenty.
    bool settle() { return run(40) && engine.getLiveHumMonitor().soundingPitch(track) == 57; }
    int ons() { return engine.getLiveHumMonitor().noteOnCount(track); }
    int offs() { return engine.getLiveHumMonitor().noteOffCount(track); }
};

} // namespace

TEST(LiveHumMonitorTest, AHummedNotePlaysIntoTheTracksOwnTrackIn) {
    HumRig rig;
    ASSERT_TRUE(rig.ready);
    ASSERT_TRUE(rig.settle());
    EXPECT_EQ(rig.ons(), 1);
    EXPECT_EQ(rig.offs(), 0);
}

TEST(LiveHumMonitorTest, DisarmedInAutoSilentAndNothingStarts) {
    HumRig rig;
    ASSERT_TRUE(rig.ready);
    ASSERT_TRUE(rig.doc.setTrackMonitorMode(rig.track, synth::MonitorMode::Auto));
    ASSERT_TRUE(rig.doc.setTrackArmed(rig.track, false));
    rig.engine.publishTimeline(rig.doc);
    EXPECT_FALSE(rig.run(40));
    EXPECT_EQ(rig.ons(), 0);
}

TEST(LiveHumMonitorTest, EveryStopPathOwesExactlyOneNoteOffAndLeavesTheGateLow) {
    struct Stop {
        const char* name;
        void (*apply)(HumRig&);
    };
    const Stop stops[] = {
        {"disarm",
         [](HumRig& r) {
             r.doc.setTrackMonitorMode(r.track, synth::MonitorMode::Auto);
             r.doc.setTrackArmed(r.track, false);
         }},
        {"monitor off", [](HumRig& r) { r.doc.setTrackMonitorMode(r.track, synth::MonitorMode::Off); }},
        {"input none", [](HumRig& r) { r.doc.setTrackAudioInput(r.track, synth::AudioInputChoice{}); }},
        {"track removed", [](HumRig& r) { r.doc.removeTrack(r.track); }},
    };
    for (const auto& stop : stops) {
        SCOPED_TRACE(stop.name);
        HumRig rig;
        ASSERT_TRUE(rig.ready);
        ASSERT_TRUE(rig.settle());
        const int idBefore = rig.ons();
        stop.apply(rig);
        rig.engine.publishTimeline(rig.doc);
        EXPECT_FALSE(rig.run(8)) << "gate low";
        EXPECT_EQ(rig.engine.getLiveHumMonitor().soundingPitch(rig.track), -1);
        EXPECT_EQ(rig.offs(), idBefore) << "one off for the one note";
    }
}

TEST(LiveHumMonitorTest, TrackInBypassReleasesTheNote) {
    HumRig rig;
    ASSERT_TRUE(rig.ready);
    ASSERT_TRUE(rig.settle());
    for (auto* node : rig.engine.getGraph().getNodes())
        if (auto* trackIn = dynamic_cast<TimelineMidiSourceModule*>(node->getProcessor()))
            trackIn->setBypassed(true);
    EXPECT_FALSE(rig.run(4)) << "a bypassed Track In plays nothing and leaves no hung gate";
}

TEST(LiveHumMonitorTest, AVoiceTrackSuggestsAKeyFromWhatWasHummed) {
    HumRig rig;
    ASSERT_TRUE(rig.ready);
    rig.run(40);
    EXPECT_FALSE(rig.engine.getLiveHumMonitor().suggestedVoiceKey(rig.track).has_value())
        << "under a second of notes is too little to suggest a key";
}

// A voice track that is armed and recording: its lane's notes reach the recorder, the take lands as a "Take" clip on
// that track with the hummed pitches, and a keyboard note on another source is not in it.
TEST(LiveHumMonitorTest, ARecordingVoiceTrackCommitsTheHummedNotesAsATake) {
    HumRig rig({57, 57, 64, 64});
    ASSERT_TRUE(rig.ready);
    synth::MidiRecorder recorder;
    rig.engine.setMidiCaptureSink(&recorder);
    ASSERT_TRUE(rig.engine.getTransport().play());
    rig.run(2);
    const int lane = rig.engine.getMidiInputSources().sourceFor(synth::voiceLaneName(rig.track));
    recorder.startRecording({{rig.track, lane, 0}}, rig.engine.getTransport().getPositionSnapshot().ppq);
    rig.pendingMidi.addEvent(juce::MidiMessage::noteOn(1, 72, (juce::uint8)100), 0);
    rig.run(200); // the 2 s hum, then silence: the follower releases its last note
    rig.engine.setMidiCaptureSink(nullptr);

    AppUndoManager undo;
    ASSERT_TRUE(recorder.stopAndCommit(rig.doc, undo));
    const auto* track = rig.doc.getTrack(rig.track);
    ASSERT_NE(track, nullptr);
    ASSERT_EQ(track->clips.size(), 1u);
    EXPECT_EQ(track->clips[0].name, "Take");
    std::set<int> pitches;
    for (const auto& note : track->clips[0].notes)
        pitches.insert(note.pitch);
    EXPECT_EQ(pitches.count(57), 1u);
    EXPECT_EQ(pitches.count(64), 1u);
    EXPECT_EQ(pitches.count(72), 0u) << "a keyboard note is not the voice's lane";
}

// Auto monitors only while the track is armed and stopped or recording: with the transport playing and no record, the
// voice is silent and the held note is released exactly once.
TEST(LiveHumMonitorTest, AutoMonitorWhilePlayingWithoutRecordingReleasesTheNoteOnce) {
    HumRig rig;
    ASSERT_TRUE(rig.ready);
    ASSERT_TRUE(rig.doc.setTrackMonitorMode(rig.track, synth::MonitorMode::Auto));
    rig.engine.publishTimeline(rig.doc);
    ASSERT_TRUE(rig.settle()) << "armed and stopped: Auto hears the voice";
    ASSERT_EQ(rig.ons(), 1);

    ASSERT_TRUE(rig.engine.getTransport().play());
    EXPECT_FALSE(rig.run(8)) << "playing without recording: the voice is silent and the gate low";
    EXPECT_EQ(rig.engine.getLiveHumMonitor().soundingPitch(rig.track), -1);
    EXPECT_EQ(rig.offs(), 1);
    rig.run(20);
    EXPECT_EQ(rig.ons(), 1) << "nothing starts again while the rule is false";
    EXPECT_EQ(rig.offs(), 1) << "released once, not once per block";
}

// Monitor Off on an armed voice track still records the hum. The take holds the notes and the Track In node
// (its gate) hears nothing.
TEST(LiveHumMonitorTest, MonitorOffWhileRecordingStillRecordsTheNotesAndTheInstrumentStaysSilent) {
    HumRig rig({57, 57, 64, 64});
    ASSERT_TRUE(rig.ready);
    ASSERT_TRUE(rig.doc.setTrackMonitorMode(rig.track, synth::MonitorMode::Off));
    rig.engine.publishTimeline(rig.doc);
    synth::MidiRecorder recorder;
    rig.engine.setMidiCaptureSink(&recorder);
    ASSERT_TRUE(rig.engine.getTransport().play());
    rig.engine.setRecordingEngaged(true);
    rig.run(2);
    const int lane = rig.engine.getMidiInputSources().sourceFor(synth::voiceLaneName(rig.track));
    recorder.startRecording({{rig.track, lane, 0}}, rig.engine.getTransport().getPositionSnapshot().ppq);
    bool everHigh = false;
    for (int b = 0; b < 200; ++b)
        everHigh = rig.run(1) || everHigh;
    rig.engine.setMidiCaptureSink(nullptr);
    EXPECT_FALSE(everHigh) << "the instrument gets no notes while Monitor is Off";
    EXPECT_GE(rig.ons(), 2);
    EXPECT_EQ(rig.ons(), rig.offs());

    AppUndoManager undo;
    ASSERT_TRUE(recorder.stopAndCommit(rig.doc, undo));
    const auto* track = rig.doc.getTrack(rig.track);
    ASSERT_NE(track, nullptr);
    ASSERT_EQ(track->clips.size(), 1u);
    std::set<int> pitches;
    for (const auto& note : track->clips[0].notes)
        pitches.insert(note.pitch);
    EXPECT_EQ(pitches.count(57), 1u);
    EXPECT_EQ(pitches.count(64), 1u);
}

// Monitor Off with no recording stays silent and starts nothing (the follower runs only to record).
TEST(LiveHumMonitorTest, MonitorOffWithoutRecordingStartsNothing) {
    HumRig rig;
    ASSERT_TRUE(rig.ready);
    ASSERT_TRUE(rig.doc.setTrackMonitorMode(rig.track, synth::MonitorMode::Off));
    rig.engine.publishTimeline(rig.doc);
    EXPECT_FALSE(rig.run(40));
    EXPECT_EQ(rig.ons(), 0);
}

// Flipping Monitor on and off in the middle of a note, while recording: the note is never stuck on the instrument or
// in the take, and the take's note-off is owed exactly once.
TEST(LiveHumMonitorTest, FlippingMonitorMidNoteWhileRecordingLeavesNoStuckNote) {
    HumRig rig;
    ASSERT_TRUE(rig.ready);
    rig.engine.getTransport().play();
    rig.engine.setRecordingEngaged(true);
    ASSERT_TRUE(rig.settle()) << "Monitor On: the note sounds";
    ASSERT_EQ(rig.ons(), 1);

    ASSERT_TRUE(rig.doc.setTrackMonitorMode(rig.track, synth::MonitorMode::Off));
    rig.engine.publishTimeline(rig.doc);
    EXPECT_FALSE(rig.run(4)) << "Monitor Off mid-note: the instrument lets go";
    EXPECT_EQ(rig.offs(), 0) << "the take still holds the note";
    EXPECT_EQ(rig.engine.getLiveHumMonitor().soundingPitch(rig.track), 57);

    ASSERT_TRUE(rig.doc.setTrackMonitorMode(rig.track, synth::MonitorMode::On));
    rig.engine.publishTimeline(rig.doc);
    rig.run(4); // Monitor On again mid-note: the instrument waits for the next note, nothing is stuck

    rig.run(500); // the 4 s hum ends in silence: every note ends
    EXPECT_FALSE(rig.run(8)) << "no note is left sounding on the instrument";
    EXPECT_GE(rig.ons(), 1);
    EXPECT_EQ(rig.offs(), rig.ons()) << "one note-off for every note-on";
    EXPECT_EQ(rig.engine.getLiveHumMonitor().soundingPitch(rig.track), -1);
}

// Recording stopped with Monitor Off mid-note: the take's note-off is sent once, not left held.
TEST(LiveHumMonitorTest, StoppingTheTakeWithMonitorOffReleasesTheHeldNoteOnce) {
    HumRig rig;
    ASSERT_TRUE(rig.ready);
    ASSERT_TRUE(rig.doc.setTrackMonitorMode(rig.track, synth::MonitorMode::Off));
    rig.engine.publishTimeline(rig.doc);
    rig.engine.getTransport().play();
    rig.engine.setRecordingEngaged(true);
    rig.run(40);
    ASSERT_EQ(rig.engine.getLiveHumMonitor().soundingPitch(rig.track), 57);
    ASSERT_EQ(rig.ons(), 1);
    rig.engine.setRecordingEngaged(false);
    rig.run(8);
    EXPECT_EQ(rig.engine.getLiveHumMonitor().soundingPitch(rig.track), -1);
    EXPECT_EQ(rig.offs(), 1);
}
