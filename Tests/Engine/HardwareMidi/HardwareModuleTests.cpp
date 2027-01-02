// The Hardware module on its own: what it writes into its note slot for a given block of MIDI and a given transport.
// Its promise is that nothing it sent is left sounding, so no test hands it the note-off it is expected to make up.

#include "AudioEngine/MidiInputSources.h"
#include "AudioEngine/RecentMidi.h"
#include "FakeMidiOuts.h"
#include "Modules/HardwareModule.h"
#include "Transport/TransportService.h"
#include <gtest/gtest.h>

namespace {

using synth::test::Bytes;
using synth::test::FakeMidiOuts;
using Message = juce::MidiMessage;

constexpr double kRate = 48000.0;
constexpr int kBlock = 480;             // 10 ms; 120 BPM is 24000 samples a beat, so a beat is 50 blocks
constexpr double kBeatsPerBlock = 0.02; // of kBlock

Message on(int pitch, int channel = 1) { return Message::noteOn(channel, pitch, (juce::uint8)100); }
Message off(int pitch, int channel = 1) { return Message::noteOff(channel, pitch); }

struct Rig {
    synth::TransportService transport;
    synth::MidiInputSources inputs;
    std::shared_ptr<synth::HardwareNoteSlot> slot = std::make_shared<synth::HardwareNoteSlot>();
    HardwareModule module;
    std::vector<Bytes> sent;
    juce::AudioBuffer<float> audio{HardwareModule::kNumOutputs, kBlock};

    Rig() {
        transport.prepare(kRate, kBlock);
        module.setPlayHead(&transport);
        module.prepareToPlay(kRate, kBlock);
        slot->inputs = &inputs;
        slot->sending = true;
        slot->generation = 1;
        inputs.sourceFor("own");   // lane 0
        inputs.sourceFor("other"); // lane 1
        slot->ownInputs.store(1u << 0);
        module.connect(slot, 0, {});
    }

    /** One block; the events it wrote, with their samples. */
    std::vector<synth::HardwareNoteSlot::Event> block(std::initializer_list<std::pair<Message, int>> messages = {}) {
        transport.tick(kBlock);
        juce::MidiBuffer midi;
        for (const auto& [message, sample] : messages)
            midi.addEvent(message, sample);
        slot->count = 0;
        slot->nowMs = juce::Time::getMillisecondCounterHiRes();
        slot->windowMs = 60000.0; // the window has its own test; here nothing may fall out of it on a slow machine
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            juce::FloatVectorOperations::fill(audio.getWritePointer(ch), 1.0f, kBlock);
        module.processBlock(audio, midi);
        std::vector<synth::HardwareNoteSlot::Event> events(slot->events.begin(), slot->events.begin() + slot->count);
        for (const auto& event : events)
            sent.push_back(Bytes(event.data, event.data + event.size));
        return events;
    }
    void blocks(int count) {
        for (int i = 0; i < count; ++i)
            block();
    }
    /** A key played on a device, as the driver thread reports it; the same message then comes in on the cable. */
    Message played(const char* device, const Message& message) {
        inputs.noteArrived(device, message);
        return message;
    }
    void set(const char* id, float value) {
        for (auto* param : module.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param); ranged && ranged->paramID == id)
                ranged->setValueNotifyingHost(ranged->convertTo0to1(value));
    }
    std::vector<int> sounding() const { return FakeMidiOuts::sounding(sent); }
    bool heard(const Bytes& bytes) const { return std::find(sent.begin(), sent.end(), bytes) != sent.end(); }
};

using Notes = std::vector<int>;

} // namespace

TEST(HardwareModuleTest, EveryChannelMessageGoesOutOnTheChosenChannelAndNothingElseDoes) {
    Rig rig;
    rig.set("channel", 9.0f); // the tenth choice
    const std::uint8_t sysex[] = {0x7D, 1, 2};
    rig.block({{on(60, 3), 0},
               {Message::controllerEvent(3, 1, 50), 1},
               {Message::pitchWheel(3, 0x2000), 2},
               {Message::programChange(3, 5), 3},
               {Message::channelPressureChange(3, 7), 4},
               {Message::aftertouchChange(3, 60, 9), 5},
               {off(60, 3), 6},
               {Message::createSysExMessage(sysex, 3), 7},
               {Message::midiClock(), 8},
               {Message::midiStart(), 9}});
    const std::vector<Bytes> expected = {{0x99, 60, 100}, {0xB9, 1, 50}, {0xE9, 0, 0x40}, {0xC9, 5},
                                         {0xD9, 7},       {0xA9, 60, 9}, {0x89, 60, 0}};
    EXPECT_EQ(rig.sent, expected);
}

TEST(HardwareModuleTest, ItsAudioIsSilentWhateverItDoes) {
    Rig rig;
    const auto peak = [&] { return rig.audio.getMagnitude(0, kBlock); };
    rig.block({{on(60), 0}});
    EXPECT_EQ(peak(), 0.0f);
    rig.slot->sending = false;
    rig.block();
    EXPECT_EQ(peak(), 0.0f);
    rig.slot->sending = true;
    rig.module.setMuted(true);
    for (int i = 0; i < 5; ++i) {
        rig.block();
        EXPECT_EQ(peak(), 0.0f);
    }
    rig.module.setMuted(false);
    rig.module.setBypassed(true);
    for (int i = 0; i < 5; ++i) {
        rig.block();
        EXPECT_EQ(peak(), 0.0f);
    }
}

TEST(HardwareModuleTest, StopAndLocateLetGoOfEverythingButWhatIsHeldOnAKeyboard) {
    for (const bool stop : {true, false}) {
        SCOPED_TRACE(stop ? "stop" : "locate");
        Rig rig;
        rig.transport.play();
        rig.block({{on(60), 0}, {Message::controllerEvent(1, 64, 127), 0}});
        rig.block({{rig.played("other", on(72)), 0}});
        rig.blocks(3);
        ASSERT_EQ(rig.sounding(), (Notes{60, 72}));
        if (stop)
            rig.transport.stop();
        else
            rig.transport.locateBeat(8.0);
        const auto events = rig.block({{on(64), 0}});
        EXPECT_EQ(rig.sounding(), (Notes{64, 72}));
        EXPECT_TRUE(rig.heard({0xB0, 64, 0})) << "the pedal a clip pressed is lifted too";
        ASSERT_FALSE(events.empty());
        EXPECT_EQ(events.back().data[0], 0x90) << "the release comes before the block's own notes";
        rig.block({{off(72), 0}, {off(64), 0}});
        EXPECT_EQ(rig.sounding(), Notes{});
    }
}

TEST(HardwareModuleTest, ALoopWrapCutsNothingByItself) {
    Rig rig;
    rig.transport.setLoop(0.0, kBeatsPerBlock * 4.5, true);
    rig.transport.play();
    rig.block({{rig.played("other", on(72)), 0}});
    rig.blocks(20);
    EXPECT_EQ(rig.sent.size(), 1u) << "a key held through the wrap keeps sounding, and nothing is sent twice";
}

TEST(HardwareModuleTest, MuteAndBypassEndEveryNoteThenSendNothingAndDoNotStartItAgain) {
    for (const bool mute : {true, false}) {
        SCOPED_TRACE(mute ? "mute" : "bypass");
        Rig rig;
        const auto set = [&](bool value) { mute ? rig.module.setMuted(value) : rig.module.setBypassed(value); };
        rig.block({{on(60), 0}, {rig.played("other", on(72)), 0}});
        set(true);
        rig.blocks(5);
        EXPECT_EQ(rig.sounding(), Notes{});
        const auto before = rig.sent.size();
        rig.block({{on(65), 0}, {Message::controllerEvent(1, 1, 3), 0}});
        EXPECT_EQ(rig.sent.size(), before);
        set(false);
        rig.blocks(5);
        EXPECT_EQ(rig.sent.size(), before);
        rig.block({{off(60), 0}, {off(65), 0}, {off(72), 0}});
        EXPECT_EQ(rig.sent.size(), before) << "no note-off for a note that is not sounding";
    }
}

TEST(HardwareModuleTest, AChannelChangeEndsTheNotesOnTheOldChannel) {
    Rig rig;
    rig.block({{on(60), 0}});
    rig.set("channel", 4.0f);
    rig.block({{on(62), 0}});
    const std::vector<Bytes> expected = {{0x90, 60, 100}, {0x80, 60, 64}, {0x94, 62, 100}};
    EXPECT_EQ(rig.sent, expected);
}

TEST(HardwareModuleTest, AllNotesOffEndsOnlyItsOwnChannelsNotesAndIsNotPassedOn) {
    Rig rig;
    rig.block({{on(60, 1), 0}, {on(64, 2), 0}, {Message::allNotesOff(1), 5}});
    EXPECT_EQ(rig.sounding(), Notes{64});
    EXPECT_FALSE(rig.heard({0xB0, 123, 0}));
}

TEST(HardwareModuleTest, OneKeyHeldOnTwoInputChannelsEndsWithTheLastOfThem) {
    Rig rig;
    rig.block({{on(60, 1), 0}, {on(60, 2), 1}, {off(60, 1), 2}});
    ASSERT_EQ(rig.sent.size(), 2u);
    rig.block({{off(60, 2), 0}});
    EXPECT_EQ(rig.sent.back(), (Bytes{0x80, 60, 0}));
    EXPECT_EQ(rig.sent.size(), 3u);
}

TEST(HardwareModuleTest, AReleaseByTheSenderIsNotAnsweredWithASecondNoteOff) {
    Rig rig;
    rig.block({{on(60), 0}});
    ++rig.slot->generation;
    rig.block({{off(60), 0}});
    EXPECT_EQ(rig.sent.size(), 1u);
}

// -- Silent spans --------------------------------------------------------------------------------------------------

TEST(HardwareModuleTest, ASilentSpanStopsTheClipsNotesAtItsExactSampleAndLiveKeysPassThrough) {
    Rig rig;
    // From block 2, sample 120, to block 4, sample 240.
    rig.module.setSilentSpans({{kBeatsPerBlock * 2.25, kBeatsPerBlock * 4.5}});
    rig.transport.play();
    rig.block({{on(60), 0}, {Message::controllerEvent(1, 64, 127), 0}});                              // 0
    rig.block();                                                                                      // 1
    const auto entry = rig.block({{on(61), 119}, {on(62), 120}, {rig.played("other", on(72)), 130}}); // 2
    ASSERT_EQ(entry.size(), 5u) << "61 on; 60 and 61 off and the pedal up at the edge; the live key";
    EXPECT_EQ(entry[0].sample, 119);
    for (int i = 1; i < 4; ++i)
        EXPECT_EQ(entry[(size_t)i].sample, 120);
    EXPECT_EQ(rig.sounding(), Notes{72});
    EXPECT_TRUE(rig.block({{off(62), 0}, {on(63), 10}, {Message::controllerEvent(1, 1, 9), 20}}).empty()); // 3
    const auto exit = rig.block({{on(64), 239}, {on(65), 240}, {off(72), 300}});                           // 4
    ASSERT_EQ(exit.size(), 2u);
    EXPECT_EQ(exit[0].data[1], 65);
    EXPECT_EQ(rig.sounding(), Notes{65});
}

TEST(HardwareModuleTest, ASilentSpanIsFollowedThroughALoopWrap) {
    Rig rig;
    rig.module.setSilentSpans({{0.0, kBeatsPerBlock}});
    rig.transport.locateBeat(kBeatsPerBlock * 3.0);
    rig.transport.setLoop(0.0, kBeatsPerBlock * 3.5, true);
    rig.transport.play();
    const auto events = rig.block({{on(60), 0}, {on(61), 239}, {on(62), 240}}); // the wrap is at sample 240
    ASSERT_EQ(events.size(), 4u);
    EXPECT_EQ(events[2].sample, 240);
    EXPECT_EQ(rig.sounding(), Notes{}) << "what played before the wrap ends where the span begins";
}

TEST(HardwareModuleTest, SpansDoNothingWhileStopped) {
    Rig rig;
    rig.module.setSilentSpans({{0.0, 100.0}});
    rig.block({{on(60), 0}});
    EXPECT_EQ(rig.sounding(), Notes{60});
}

// -- The loop guard ------------------------------------------------------------------------------------------------

TEST(HardwareModuleTest, WhatTheSynthPlaysIsNotSentBackToItUnlessAskedFor) {
    for (const bool sendBack : {false, true}) {
        SCOPED_TRACE(sendBack ? "switched on" : "off, the default");
        Rig rig;
        if (sendBack)
            rig.set("sendOwnKeys", 1.0f);
        const std::initializer_list<Message> messages = {on(60),
                                                         Message::controllerEvent(1, 1, 50),
                                                         Message::pitchWheel(1, 0x1234),
                                                         Message::channelPressureChange(1, 9),
                                                         Message::controllerEvent(1, 64, 127),
                                                         Message::controllerEvent(1, 64, 0),
                                                         off(60)};
        for (const auto& message : messages)
            rig.block({{rig.played("own", message), 0}});
        EXPECT_EQ(rig.sent.size(), sendBack ? messages.size() : 0u);
        rig.sent.clear();
        for (const auto& message : {on(62), Message::controllerEvent(1, 2, 51), off(62)})
            rig.block({{rig.played("other", message), 0}});
        EXPECT_EQ(rig.sent.size(), 3u) << "another keyboard always plays the synth";
    }
}

TEST(HardwareModuleTest, AClipsNoteThatHappensToEqualAPlayedOneIsNeverLeftSounding) {
    { // The clip's note went out first; the same key is then played on the synth and let go.
        Rig rig;
        rig.block({{on(60), 0}});
        rig.block({{rig.played("own", on(60)), 0}});
        rig.block({{rig.played("own", off(60)), 0}});
        rig.block({{off(60), 0}});
        EXPECT_EQ(rig.sounding(), Notes{});
    }
    { // The key was let go just before the clip's own note-off, which then looks like an echo.
        Rig rig;
        rig.block({{on(60), 0}});
        rig.played("own", off(60));
        rig.block({{off(60), 0}});
        EXPECT_EQ(rig.sounding(), Notes{});
    }
    { // The clip's note-on is taken for the played one: then neither its note-on nor its note-off goes out.
        Rig rig;
        rig.played("own", on(60));
        rig.block({{on(60), 0}});
        rig.block({{off(60), 0}});
        EXPECT_TRUE(rig.sent.empty());
        rig.block({{on(61), 0}});
        rig.block({{off(61), 0}});
        EXPECT_EQ(rig.sent.size(), 2u) << "the next note is as before";
    }
}

TEST(RecentMidiTest, AMessageIsHeardOnlyWithinTheWindowAndAnyFormOfNoteOffMatches) {
    synth::RecentMidi recent;
    const auto heard = [&](const Message& m, double now) {
        return recent.heard(m.getRawData(), m.getRawDataSize(), now, 50.0);
    };
    EXPECT_FALSE(heard(on(60), 1000.0));
    const auto note = on(60);
    recent.note(note.getRawData(), note.getRawDataSize(), 1000.0);
    EXPECT_TRUE(heard(on(60), 1010.0));
    EXPECT_TRUE(heard(on(60), 999.0)) << "the block's own time can lie a moment before the key";
    EXPECT_FALSE(heard(on(60), 1100.0));
    EXPECT_FALSE(heard(on(60, 2), 1010.0));
    const std::uint8_t zeroVelocity[] = {0x90, 60, 0};
    recent.note(zeroVelocity, 3, 1000.0);
    EXPECT_TRUE(heard(off(60), 1010.0));
    for (int i = 0; i < 300; ++i) { // past the end of the ring
        const auto cc = Message::controllerEvent(1, 1, i % 128);
        recent.note(cc.getRawData(), cc.getRawDataSize(), 1001.0);
    }
    EXPECT_FALSE(heard(on(60), 1002.0));
    EXPECT_TRUE(heard(Message::controllerEvent(1, 1, 299 % 128), 1002.0));
}
