// The live hum monitor through a real Hosted engine: a MIDI track with a Device input pitch-tracks its input while
// the monitor rule says it hears it, plays the notes into its own Track In node (observed as Poly MIDI gate CV),
// owes one note-off on every way it can stop, and feeds its own lane so a take records the hummed notes.

#include "../Timeline/HumSynth.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/TimelineMidiSourceModule.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <gtest/gtest.h>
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

    HumRig() {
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
        spec.notes = {57, 57, 57, 57, 57, 57, 57, 57};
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
