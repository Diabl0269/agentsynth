#pragma once

// A whole engine with fake MIDI outputs, rendered one device callback at a time by the test: Track In and live keys
// through real cables into Hardware modules. Each block is followed by the sender's own work, on the test's clock.

#include "../../FakeAudioIODevice.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/HardwareMidiOut.h"
#include "FakeMidiOuts.h"
#include "Modules/HardwareModule.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/TransportService.h"
#include <gtest/gtest.h>
#include <utility>

namespace synth::test {

inline constexpr double kBeatsPerDeviceBlock =
    kFakeDeviceBlockSize / (kFakeDeviceSampleRate * 0.5); // the transport starts at 120 BPM

struct HardwareRig {
    using Notes = std::vector<int>;

    FakeMidiOuts outs;
    FakeAudioIODevice device{0, 2, 0, 0};
    AudioEngine engine;
    TimelineDoc doc;

    /** `nodes` are (type, uuid) with ids from 1 in order; `cables` are MIDI cables between those ids. */
    HardwareRig(const std::vector<std::pair<juce::String, juce::String>>& nodes,
                const std::vector<std::pair<int, int>>& cables) {
        engine.getHardwareMidi().setBackendForTest(outs.backend());
        load(patch(nodes, cables));
        engine.audioDeviceAboutToStart(&device);
    }
    ~HardwareRig() {
        engine.audioDeviceStopped();
        engine.shutdown();
    }

    static juce::var patch(const std::vector<std::pair<juce::String, juce::String>>& nodes,
                           const std::vector<std::pair<int, int>>& cables) {
        juce::StringArray nodeText, cableText;
        for (const auto& [type, uuid] : nodes)
            nodeText.add("{\"id\": " + juce::String(nodeText.size() + 1) + ", \"type\": \"" + type +
                         "\", \"uuid\": \"" + uuid + "\"}");
        for (const auto& [from, to] : cables)
            cableText.add("{\"src\": " + juce::String(from) + ", \"srcPort\": -1, \"dst\": " + juce::String(to) +
                          ", \"dstPort\": -1}");
        return juce::JSON::parse("{\"nodes\": [" + nodeText.joinIntoString(",") + "], \"connections\": [" +
                                 cableText.joinIntoString(",") + "]}");
    }
    void load(const juce::var& json) {
        EXPECT_TRUE(AIStateMapper::applyJSONToGraph(json, engine.getGraph(), true, true));
        refresh();
    }
    void refresh() { engine.getHardwareMidi().refresh(); }

    juce::AudioProcessorGraph::Node* node(const juce::String& uuid) {
        for (auto* n : engine.getGraph().getNodes())
            if (n->properties["uuid"].toString() == uuid)
                return n;
        return nullptr;
    }
    HardwareModule& hardware(const juce::String& uuid = "hw") {
        auto* found = node(uuid);
        return dynamic_cast<HardwareModule&>(*found->getProcessor());
    }
    void setPort(const juce::String& uuid, const MidiPortRef& port) {
        hardware(uuid).setPort(port);
        refresh();
    }

    /** A track bound to `uuid` with one clip over the first 16 beats. */
    ClipId track(const juce::String& uuid) {
        const auto id = doc.addTrack(TrackKind::Midi, uuid);
        EXPECT_TRUE(doc.setTrackBinding(id, uuid));
        return doc.addClip(id, 0.0, 16.0, "Clip");
    }
    void note(ClipId clip, double beat, int pitch, double beats) {
        MidiNote note;
        note.startBeat = beat;
        note.lengthBeats = beats;
        note.pitch = pitch;
        EXPECT_TRUE(doc.addNote(clip, note).isValid());
    }
    void publish() { engine.getTimelineSnapshots().publish(TimelineSnapshot::buildFrom(doc)); }

    void deviceBlock() {
        float left[kFakeDeviceBlockSize], right[kFakeDeviceBlockSize];
        float* outputs[] = {left, right};
        engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, kFakeDeviceBlockSize, {});
    }
    /** Lets the sender send everything up to the end of the block just rendered. */
    void service() {
        outs.nowMs = juce::Time::getMillisecondCounterHiRes() + 40.0;
        engine.getHardwareMidi().ports().serviceForTest();
    }
    void blocks(int count) {
        for (int i = 0; i < count; ++i) {
            deviceBlock();
            service();
        }
    }
    /** A message a MIDI input delivers, as its driver thread hands it over. */
    void playKey(const juce::String& input, juce::MidiMessage message) {
        message.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
        engine.handleIncomingMidiMessageFromSource(input, message, nullptr);
    }

    Notes sounding(const juce::String& port = "a") { return FakeMidiOuts::sounding(outs.sent[port]); }
    int count(std::uint8_t status, const juce::String& port = "a") {
        int n = 0;
        for (const auto& message : outs.sent[port])
            n += (message[0] & 0xF0) == status;
        return n;
    }
};

inline const MidiPortRef kSynthA{"a", "Synth A"};
inline const MidiPortRef kSynthB{"b", "Synth B"};

} // namespace synth::test
