// Hardware MIDI out through a whole engine: real Track In notes, live keys and device changes, with fake outputs.
// "No hanging note" is the subject of most of it; the module's own half is in HardwareModuleTests.cpp.

#include "../../Modules/DrumSequencer/DrumSequencerTestSupport.h"
#include "../../TestWait.h"
#include "AudioEngine/SilentAudioDevice.h"
#include "HardwareRig.h"
#include "Modules/ExternalMidiModule.h"
#include "Transport/OfflineTransportDriver.h"
#include <algorithm>

namespace {

using namespace synth::test;
using Notes = HardwareRig::Notes;
using Message = juce::MidiMessage;

Message on(int pitch) { return Message::noteOn(1, pitch, (juce::uint8)100); }
Message off(int pitch) { return Message::noteOff(1, pitch); }

// Track In -> Hardware on Synth A, one long note from beat 0.
struct TrackRig : HardwareRig {
    TrackRig()
        : HardwareRig({{"Track In", "track"}, {"Hardware", "hw"}}, {{1, 2}}) {
        setPort("hw", kSynthA);
        note(track("track"), 0.0, 60, 8.0);
        publish();
    }
    void playIntoTheNote() {
        engine.getTransport().play();
        blocks(5);
        ASSERT_EQ(sounding(), Notes{60});
    }
};

} // namespace

TEST(HardwareMidiEngineTest, ATracksNotesReachThePortAtTheirOwnTimes) {
    HardwareRig rig({{"Track In", "track"}, {"Hardware", "hw"}}, {{1, 2}});
    rig.setPort("hw", kSynthA);
    EXPECT_EQ(rig.hardware().getPortStatus(), HardwareModule::PortStatus::Connected);
    const auto clip = rig.track("track");
    rig.note(clip, 0.0, 60, kBeatsPerDeviceBlock * 2.0);
    rig.note(clip, kBeatsPerDeviceBlock * 3.0, 62, kBeatsPerDeviceBlock);
    rig.publish();
    rig.engine.getTransport().play();
    rig.blocks(8);
    const std::vector<Bytes> sent = rig.outs.sent["a"];
    ASSERT_EQ(sent.size(), 4u);
    EXPECT_EQ(sent[0][1], 60);
    EXPECT_EQ(sent[1][0] & 0xF0, 0x80);
    EXPECT_EQ(sent[2][1], 62);
    EXPECT_EQ(rig.sounding(), Notes{});
}

// A note is due where its sample is heard: the sender holds it until then.
TEST(HardwareMidiEngineTest, ANoteLateInTheBlockIsHeldUntilItIsDue) {
    HardwareRig rig({{"Track In", "track"}, {"Hardware", "hw"}}, {{1, 2}});
    rig.setPort("hw", kSynthA);
    rig.note(rig.track("track"), kBeatsPerDeviceBlock * 0.9, 60, 1.0); // 9.6 ms into the first block
    rig.publish();
    rig.engine.getTransport().play();
    const double before = juce::Time::getMillisecondCounterHiRes();
    rig.deviceBlock();
    rig.outs.nowMs = before + 9.0; // the block began after `before`, so its note is due later than this
    rig.engine.getHardwareMidi().ports().serviceForTest();
    EXPECT_TRUE(rig.outs.sent["a"].empty());
    rig.service();
    EXPECT_EQ(rig.sounding(), Notes{60});
}

TEST(HardwareMidiEngineTest, StopAndLocateEndTheTracksNote) {
    for (const bool stop : {true, false}) {
        SCOPED_TRACE(stop ? "stop" : "locate");
        TrackRig rig;
        rig.playIntoTheNote();
        stop ? rig.engine.getTransport().stop() : rig.engine.getTransport().locateBeat(12.0);
        rig.blocks(2);
        EXPECT_EQ(rig.sounding(), Notes{});
    }
}

TEST(HardwareMidiEngineTest, ALoopEndsAndRestartsTheTracksNoteAndLeavesAHeldKeyAlone) {
    HardwareRig rig({{"Track In", "track"}, {"Midi Input", "keys"}, {"Hardware", "hw"}}, {{1, 3}, {2, 3}});
    rig.setPort("hw", kSynthA);
    rig.engine.addInjectedMidiSource("Keyboard");
    const auto clip = rig.track("track");
    rig.note(clip, 0.0, 60, kBeatsPerDeviceBlock * 2.0);
    rig.note(clip, kBeatsPerDeviceBlock * 2.5, 64, 4.0); // runs over the loop's end
    rig.publish();
    rig.engine.getTransport().setLoop(0.0, kBeatsPerDeviceBlock * 4.5, true);
    rig.engine.getTransport().play();
    rig.blocks(1);
    rig.playKey("Keyboard", on(72));
    rig.blocks(40);
    int keyEvents = 0, loops = 0;
    for (const auto& message : rig.outs.sent["a"]) {
        keyEvents += message[1] == 72;
        loops += message[1] == 64 && (message[0] & 0xF0) == 0x90;
    }
    EXPECT_GT(loops, 5);
    EXPECT_EQ(keyEvents, 1) << "a held key is neither cut nor repeated by the wrap";
    rig.playKey("Keyboard", off(72));
    rig.engine.getTransport().stop();
    rig.blocks(4);
    EXPECT_EQ(rig.sounding(), Notes{});
    EXPECT_EQ(rig.count(0x90), rig.count(0x80));
}

TEST(HardwareMidiEngineTest, MuteBypassAndAChannelChangeEndTheTracksNote) {
    for (const int what : {0, 1, 2}) {
        SCOPED_TRACE(what);
        TrackRig rig;
        rig.playIntoTheNote();
        auto& module = rig.hardware();
        if (what == 0)
            module.setMuted(true);
        else if (what == 1)
            module.setBypassed(true);
        else
            for (auto* param : module.getParameters())
                if (auto* channel = dynamic_cast<juce::AudioParameterChoice*>(param);
                    channel && channel->paramID == "channel")
                    *channel = 7;
        rig.blocks(5);
        EXPECT_EQ(rig.sounding(), Notes{});
    }
}

TEST(HardwareMidiEngineTest, ChoosingAnotherPortEndsTheNoteOnTheOldOneWithoutAnotherBlock) {
    TrackRig rig;
    rig.playIntoTheNote();
    rig.setPort("hw", kSynthB);
    EXPECT_EQ(rig.sounding("a"), Notes{});
    rig.blocks(3);
    EXPECT_EQ(rig.sounding("b"), Notes{}) << "the note had begun already; only new ones go to the new port";
    rig.setPort("hw", {});
    EXPECT_EQ(rig.hardware().getPortStatus(), HardwareModule::PortStatus::None);
}

TEST(HardwareMidiEngineTest, RemovingTheNodeOrReplacingTheProjectEndsItsNotesWithoutAnotherBlock) {
    for (const bool replace : {false, true}) {
        SCOPED_TRACE(replace ? "replace" : "remove");
        TrackRig rig;
        rig.playIntoTheNote();
        if (replace)
            rig.load(HardwareRig::patch({{"Track In", "track"}, {"Hardware", "hw"}}, {{1, 2}}));
        else
            rig.engine.getGraph().removeNode(rig.node("hw")->nodeID);
        rig.refresh();
        EXPECT_EQ(rig.sounding(), Notes{});
        rig.blocks(3);
        EXPECT_EQ(rig.sounding(), Notes{}) << "the new module has no port, and the old one is gone";
    }
}

// The engine hears about a removed node and a chosen port by itself, without the refresh() the other tests call.
TEST(HardwareMidiEngineTest, TheEngineNoticesPortsAndNodesByItself) {
    HardwareRig rig({{"Hardware", "hw"}}, {});
    rig.hardware().setPort(kSynthA);
    EXPECT_TRUE(waitUntil([&] { return rig.hardware().getPortStatus() == HardwareModule::PortStatus::Connected; }));
    auto added = std::make_unique<HardwareModule>();
    auto* second = added.get();
    added->setPort(kSynthB);
    rig.engine.getGraph().addNode(std::move(added));
    EXPECT_TRUE(waitUntil([&] { return second->getPortStatus() == HardwareModule::PortStatus::Connected; }));
}

TEST(HardwareMidiEngineTest, DeviceStopAndQuitEndTheNotes) {
    {
        TrackRig rig;
        rig.playIntoTheNote();
        rig.engine.audioDeviceStopped();
        EXPECT_EQ(rig.sounding(), Notes{});
        rig.engine.audioDeviceAboutToStart(&rig.device);
        rig.blocks(3);
        EXPECT_LE(rig.sounding().size(), 1u);
    }
    FakeMidiOuts outs;
    {
        AudioEngine engine;
        engine.getHardwareMidi().setBackendForTest(outs.backend());
        auto& ports = engine.getHardwareMidi().ports();
        ports.setNotePort(0, kSynthA);
        const std::uint8_t noteOn[] = {0x90, 60, 100};
        ports.pushNote(0, ports.generation(0), noteOn, 3, outs.nowMs);
        ports.serviceForTest();
        ASSERT_EQ(FakeMidiOuts::sounding(outs.sent["a"]), Notes{60});
    }
    EXPECT_EQ(FakeMidiOuts::sounding(outs.sent["a"]), Notes{}) << "the engine is gone, and so is its note";
}

// A bounce, a stem export and a clash scan all detach the device first and then render the same graph offline.
TEST(HardwareMidiEngineTest, ABounceEndsTheNotesAndItsOwnRenderSendsNothing) {
    FakeMidiOuts outs;
    AudioEngine engine;
    engine.setSilentAudioDevice(true); // a real audio thread
    engine.getHardwareMidi().setBackendForTest(outs.backend());
    engine.initialise();
    engine.getHardwareMidi().setPortsAllowed(true); // initialise() shuts it for a silent device
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(
        HardwareRig::patch({{"Midi Input", "keys"}, {"Hardware", "hw"}}, {{1, 2}}), engine.getGraph(), true, true));
    for (auto* node : engine.getGraph().getNodes())
        if (auto* module = dynamic_cast<HardwareModule*>(node->getProcessor()))
            module->setPort(kSynthA);
    engine.getHardwareMidi().refresh();
    const auto service = [&] {
        outs.nowMs = juce::Time::getMillisecondCounterHiRes() + 40.0;
        engine.getHardwareMidi().ports().serviceForTest();
    };
    auto key = on(60);
    key.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
    engine.handleIncomingMidiMessageFromSource("Keyboard", key, nullptr);
    waitUntil([&] {
        service();
        return !outs.sent["a"].empty();
    });
    ASSERT_EQ(FakeMidiOuts::sounding(outs.sent["a"]), Notes{60});

    ASSERT_TRUE(engine.suspendDeviceCallback());
    EXPECT_EQ(FakeMidiOuts::sounding(outs.sent["a"]), Notes{});
    outs.sent.clear();
    {
        synth::OfflineTransportDriver driver(engine, 48000.0, 512, 2);
        auto late = on(64);
        late.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
        engine.handleIncomingMidiMessageFromSource("Keyboard", late, nullptr);
        driver.renderBlocks(8);
        service();
    }
    EXPECT_TRUE(outs.sent["a"].empty());
    engine.shutdown();
}

TEST(HardwareMidiEngineTest, AFrozenTrackCannotLeaveItsNoteSounding) {
    TrackRig rig;
    rig.playIntoTheNote();
    rig.hardware().setChainFrozen(true); // it no longer renders, so it cannot end the note itself
    rig.blocks(5);
    EXPECT_EQ(rig.sounding(), Notes{});
}

TEST(HardwareMidiEngineTest, ABlockWithMoreThanASlotHoldsEndsTheNotesInsteadOfLosingTheirEnd) {
    HardwareRig rig({{"Midi Input", "keys"}, {"Hardware", "hw"}}, {{1, 2}});
    rig.setPort("hw", kSynthA);
    rig.playKey("Keyboard", on(60));
    rig.blocks(3);
    ASSERT_EQ(rig.sounding(), Notes{60});
    for (int i = 0; i < synth::HardwareNoteSlot::kCapacity + 100; ++i)
        rig.playKey("Keyboard", Message::controllerEvent(1, 1, i % 128));
    rig.playKey("Keyboard", off(60));
    rig.blocks(4);
    EXPECT_EQ(rig.sounding(), Notes{});
}

TEST(HardwareMidiEngineTest, TwoTracksOnOnePortAndChannelDoNotCutEachOther) {
    HardwareRig rig({{"Track In", "one"}, {"Track In", "two"}, {"Hardware", "hw"}, {"Hardware", "hw2"}},
                    {{1, 3}, {2, 4}});
    rig.setPort("hw", kSynthA);
    rig.setPort("hw2", kSynthA);
    EXPECT_EQ(rig.outs.opens["a"], 1);
    rig.note(rig.track("one"), 0.0, 60, kBeatsPerDeviceBlock * 2.0);
    rig.note(rig.track("two"), 0.0, 60, kBeatsPerDeviceBlock * 6.0);
    rig.publish();
    rig.engine.getTransport().play();
    rig.blocks(4);
    EXPECT_EQ(rig.count(0x80), 0) << "the second track still holds the key";
    rig.blocks(5);
    EXPECT_EQ(rig.count(0x80), 2);
    EXPECT_EQ(rig.sounding(), Notes{});
}

TEST(HardwareMidiEngineTest, TheTrackWorkersSendTheSameAsTheSingleThread) {
    const auto render = [](int workers) {
        std::vector<std::pair<juce::String, juce::String>> nodes;
        std::vector<std::pair<int, int>> cables;
        for (int t = 0; t < 4; ++t) {
            nodes.push_back({"Track In", "track" + juce::String(t)});
            nodes.push_back({"Hardware", "hw" + juce::String(t)});
            cables.push_back({2 * t + 1, 2 * t + 2});
        }
        nodes.push_back({"Audio Output", "out"}); // the workers need one to follow the graph by
        HardwareRig rig(nodes, cables);
        for (int t = 0; t < 4; ++t) {
            rig.setPort("hw" + juce::String(t), t % 2 == 0 ? kSynthA : kSynthB);
            const auto clip = rig.track("track" + juce::String(t));
            for (int n = 0; n < 30; ++n)
                rig.note(clip, n * 0.11 + t * 0.013, 40 + t * 12 + n % 7, 0.09);
        }
        rig.publish();
        rig.engine.setTrackWorkerCount(workers);
        rig.engine.audioDeviceAboutToStart(&rig.device);
        if (workers > 0)
            EXPECT_TRUE(waitUntil([&] { return rig.engine.isTrackWorkerRenderActive(); }));
        rig.engine.getTransport().play();
        rig.blocks(200);
        if (workers > 0)
            EXPECT_GT(rig.engine.getTrackWorkerBlocksRendered(), 0u) << "the workers really rendered";
        EXPECT_EQ(rig.sounding("a"), Notes{});
        EXPECT_EQ(rig.sounding("b"), Notes{});
        // Per track (each has its own pitches): the sender keeps one track's order, while how two tracks on one port
        // interleave follows the wall clock, which this rig outruns.
        std::map<int, std::vector<Bytes>> byTrack;
        for (const auto* port : {"a", "b"})
            for (const auto& message : rig.outs.sent[port])
                byTrack[(message[1] - 40) / 12].push_back(message);
        return byTrack;
    };
    const auto single = render(0);
    ASSERT_EQ(single.size(), 4u);
    for (const auto& [track, sent] : single)
        EXPECT_EQ(sent.size(), 60u) << "track " << track;
    EXPECT_EQ(single, render(3));
}

// -- Live keys and the loop guard ----------------------------------------------------------------------------------

TEST(HardwareMidiEngineTest, TheSynthsOwnKeysAreNotSentBackOnEitherLivePath) {
    for (const bool external : {false, true})
        for (const bool sendBack : {false, true}) {
            SCOPED_TRACE(juce::String(external ? "External MIDI" : "MIDI Input") + (sendBack ? ", send back" : ""));
            HardwareRig rig({{external ? "External MIDI" : "Midi Input", "keys"}, {"Hardware", "hw"}}, {{1, 2}});
            rig.engine.addInjectedMidiSource("Synth A"); // the input of the same device as the output
            rig.engine.addInjectedMidiSource("Keyboard");
            rig.setPort("hw", kSynthA);
            for (auto* param : rig.hardware().getParameters())
                if (auto* own = dynamic_cast<juce::AudioParameterBool*>(param); own && own->paramID == "sendOwnKeys")
                    *own = sendBack;
            const auto play = [&](const char* input, const Message& message) {
                rig.playKey(input, message);
                if (external) { // what the engine does for a real device; only a juce::MidiInput takes that branch
                    auto stamped = message;
                    stamped.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
                    dynamic_cast<ExternalMidiModule&>(*rig.node("keys")->getProcessor()).pushMidiMessage(stamped);
                }
                rig.blocks(4);
            };
            for (const auto& message :
                 {on(60), Message::controllerEvent(1, 1, 64), Message::pitchWheel(1, 12000), off(60)})
                play("Synth A", message);
            EXPECT_EQ(rig.outs.sent["a"].size(), sendBack ? 4u : 0u);
            rig.outs.sent.clear();
            for (const auto& message :
                 {on(61), Message::controllerEvent(1, 1, 65), Message::pitchWheel(1, 11000), off(61)})
                play("Keyboard", message);
            EXPECT_EQ(rig.outs.sent["a"].size(), 4u);
        }
}

// An armed track is the usual way to play a synth's own keys into a song while its clip plays back to it.
TEST(HardwareMidiEngineTest, AKeyOnAnotherChannelIsNotSentBackWhileAnArmedTracksClipPlays) {
    HardwareRig rig({{"Track In", "track"}, {"Midi Input", "keys"}, {"Hardware", "hw"}}, {{1, 3}, {2, 3}});
    rig.engine.addInjectedMidiSource("Synth A");
    rig.engine.addInjectedMidiSource("Keyboard");
    rig.setPort("hw", kSynthA);
    const auto clip = rig.track("track");
    for (int i = 0; i < 4; ++i)
        rig.note(clip, kBeatsPerDeviceBlock * (4.0 * i + 1.0), 60 + i, kBeatsPerDeviceBlock * 2.0);
    ASSERT_TRUE(rig.doc.setTrackArmed(rig.doc.getTracks().front().id, true));
    rig.publish();
    rig.engine.getTransport().play();
    for (int i = 0; i < 4; ++i) {
        rig.playKey("Synth A", Message::noteOn(7, 80 + i, (juce::uint8)90));
        rig.blocks(2);
        rig.playKey("Synth A", i % 2 == 0 ? Message(0x96, 80 + i, 0) : Message::noteOff(7, 80 + i));
        rig.blocks(2);
        if (i == 1) { // another keyboard does get through while the clip plays
            rig.playKey("Keyboard", Message::noteOn(7, 70, (juce::uint8)90));
            rig.blocks(1);
            rig.playKey("Keyboard", Message::noteOff(7, 70));
        }
    }
    rig.blocks(4);
    EXPECT_EQ(rig.sounding(), Notes{});
    std::vector<int> started;
    for (const auto& message : rig.outs.sent["a"]) {
        EXPECT_LT(message[1], 80) << "a key of the synth's own went back to it";
        if ((message[0] & 0xF0) == 0x90)
            started.push_back(message[1]);
    }
    std::sort(started.begin(), started.end());
    EXPECT_EQ(started, (std::vector<int>{60, 61, 62, 63, 70}));
}

TEST(HardwareMidiEngineTest, AKeyHeldOnAKeyboardOutlivesAStop) {
    HardwareRig rig({{"Midi Input", "keys"}, {"Hardware", "hw"}}, {{1, 2}});
    rig.engine.addInjectedMidiSource("Keyboard");
    rig.setPort("hw", kSynthA);
    rig.engine.getTransport().play();
    rig.blocks(2);
    rig.playKey("Keyboard", on(72));
    rig.blocks(3);
    rig.engine.getTransport().stop();
    rig.blocks(3);
    EXPECT_EQ(rig.sounding(), Notes{72});
    rig.playKey("Keyboard", off(72));
    rig.blocks(3);
    EXPECT_EQ(rig.sounding(), Notes{});
}

// -- Sequencers ----------------------------------------------------------------------------------------------------

TEST(HardwareMidiEngineTest, TheSequencersEndTheirNotesOverALoopAndAtAStop) {
    for (const char* type : {"Sequencer", "Poly Sequencer", "Drum Sequencer"}) {
        SCOPED_TRACE(type);
        HardwareRig rig({{type, "seq"}, {"Hardware", "hw"}}, {{1, 2}});
        rig.setPort("hw", kSynthA);
        if (auto* drums = dynamic_cast<synth::DrumSequencerModule*>(rig.node("seq")->getProcessor())) {
            drumseqtest::PatternDoc pattern;
            for (int beat = 0; beat < 4; ++beat)
                pattern.add(beat, drumseqtest::kKick, 100, 0.9); // long enough for the loop and the stop to cut
            ASSERT_TRUE(drums->setPatternClip(0, pattern.get()));
        }
        for (auto* param : rig.node("seq")->getProcessor()->getParameters())
            if (const auto name = param->getName(64); name == "Run" || name == "Follow Transport")
                param->setValueNotifyingHost(1.0f);
        rig.engine.getTransport().setLoop(0.0, 1.37, true);
        rig.engine.getTransport().play();
        rig.blocks(400);
        EXPECT_GT(rig.count(0x90), 0);
        rig.engine.getTransport().stop();
        rig.blocks(3);
        EXPECT_EQ(rig.sounding(), Notes{});
        EXPECT_EQ(rig.count(0x90), rig.count(0x80));
    }
}
