// HostedPluginMidiTests.cpp
//
// The notes a hosted instrument is left holding after its module was muted or bypassed: a note that ends while the
// plugin is not being called must not drone on afterwards. Against Tests/StubPluginInstance.h, like
// HostedPluginTests.cpp.

#include "../StubPluginInstance.h"
#include "../TestWait.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include <gtest/gtest.h>
#include <set>
#include <utility>

using synth::HostedPluginModule;
using synth::test::StubBackend;
using synth::test::StubPluginInstance;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kBlockSize = 512;
constexpr int kNote = 69;
// Comfortably longer than the mute/bypass fade, so the plugin is no longer called by the end.
constexpr int kSettleBlocks = 8;

/** An instrument that remembers which notes it was told are on. */
class HeldNotesInstance : public StubPluginInstance {
public:
    HeldNotesInstance()
        : StubPluginInstance(0, 2, "Stub Synth") {}

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        for (const auto metadata : midi) {
            const auto message = metadata.getMessage();
            if (message.isNoteOn())
                held.insert({message.getChannel(), message.getNoteNumber()});
            else if (message.isNoteOff())
                held.erase({message.getChannel(), message.getNoteNumber()});
            else if (message.isAllNotesOff() || message.isAllSoundOff())
                for (auto it = held.begin(); it != held.end();)
                    it = it->first == message.getChannel() ? held.erase(it) : std::next(it);
        }
        StubPluginInstance::processBlock(buffer, midi);
    }

    std::set<std::pair<int, int>> held; // {channel, note}
};

struct InstrumentRig {
    HeldNotesInstance* instance = nullptr;
    StubBackend backend{[this]() -> std::unique_ptr<StubPluginInstance> {
        auto created = std::make_unique<HeldNotesInstance>();
        instance = created.get();
        return created;
    }};
    HostedPluginModule module;

    bool load() {
        module.prepareToPlay(kSampleRate, kBlockSize);
        juce::PluginDescription description;
        description.name = "Stub Synth";
        description.pluginFormatName = "VST3";
        description.uniqueId = 0x5754424;
        module.loadPlugin(description, backend);
        return synth::test::waitUntil([this] { return module.hasInstance(); });
    }

    void render(int blocks, const juce::MidiMessage* message = nullptr) {
        for (int block = 0; block < blocks; ++block) {
            juce::AudioBuffer<float> buffer(HostedPluginModule::kMaxPluginInputChannels, kBlockSize);
            buffer.clear();
            juce::MidiBuffer midi;
            if (block == 0 && message != nullptr)
                midi.addEvent(*message, 0);
            module.processBlock(buffer, midi);
        }
    }

    void noteOn() {
        const auto message = juce::MidiMessage::noteOn(1, kNote, 0.8f);
        render(1, &message);
    }

    void noteOff() {
        const auto message = juce::MidiMessage::noteOff(1, kNote);
        render(1, &message);
    }
};

} // namespace

// Regression test for FRO3290: a note released while the plugin was muted hung when it was unmuted.
TEST(HostedPluginMidiTest, ANoteOffWhileMutedIsNotLeftHeld) {
    InstrumentRig rig;
    ASSERT_TRUE(rig.load());
    ASSERT_NE(rig.instance, nullptr);
    rig.noteOn();
    ASSERT_EQ(rig.instance->held.size(), 1u);

    rig.module.setMuted(true);
    rig.render(kSettleBlocks);
    rig.noteOff();
    rig.module.setMuted(false);
    rig.render(kSettleBlocks);

    EXPECT_TRUE(rig.instance->held.empty()) << "the note ended while muted: the plugin must be told";
}

// Regression test for FRO3290: a note released while the plugin was bypassed hung when bypass ended.
TEST(HostedPluginMidiTest, ANoteOffWhileBypassedIsNotLeftHeld) {
    InstrumentRig rig;
    ASSERT_TRUE(rig.load());
    ASSERT_NE(rig.instance, nullptr);
    rig.noteOn();
    ASSERT_EQ(rig.instance->held.size(), 1u);

    rig.module.setBypassed(true);
    rig.render(kSettleBlocks);
    rig.noteOff();
    rig.module.setBypassed(false);
    rig.render(kSettleBlocks);

    EXPECT_TRUE(rig.instance->held.empty()) << "the note ended while bypassed: the plugin must be told";
}

// The control for the two above: muting is not a note-off for a note its source still holds.
TEST(HostedPluginMidiTest, ANoteStillHeldThroughAShortMuteIsNotCut) {
    InstrumentRig rig;
    ASSERT_TRUE(rig.load());
    ASSERT_NE(rig.instance, nullptr);
    rig.noteOn();

    rig.module.setMuted(true);
    rig.render(kSettleBlocks);
    rig.module.setMuted(false);
    rig.render(kSettleBlocks);

    EXPECT_EQ(rig.instance->held.size(), 1u) << "the source never released the note";
}
