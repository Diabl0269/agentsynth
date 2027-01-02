// Which MIDI ports the engine may open, and how a Hardware module keeps its port: never a synth's editor port, never
// in a host or an automation launch, and back again after a replug or a project load.

#include "AudioEngine/MidiClockOut.h"
#include "AudioEngine/MidiPortNames.h"
#include "HardwareRig.h"

namespace {

using namespace synth::test;
using Notes = HardwareRig::Notes;
using Status = HardwareModule::PortStatus;

/** An engine whose system lists these MIDI inputs. */
class InputListEngine : public AudioEngine {
public:
    explicit InputListEngine(juce::Array<juce::MidiDeviceInfo> inputs)
        : AudioEngine(HostMode::Standalone)
        , inputs_(std::move(inputs)) {}
    juce::Array<juce::MidiDeviceInfo> availableMidiInputs() const override { return inputs_; }
    using AudioEngine::openMidiInput;

private:
    const juce::Array<juce::MidiDeviceInfo> inputs_;
};

} // namespace

TEST(HardwarePortsTest, TheClockAndTheNotesShareOneOpenPort) {
    HardwareRig rig({{"Hardware", "hw"}}, {});
    rig.engine.getMidiClock().setPorts({{"a", "Synth A", 100}});
    rig.setPort("hw", kSynthA);
    EXPECT_EQ(rig.outs.opens["a"], 1);
    rig.setPort("hw", kSynthB);
    rig.engine.getTransport().play();
    rig.blocks(4);
    rig.outs.nowMs += 200.0; // past the clock's own offset
    rig.engine.getHardwareMidi().ports().serviceForTest();
    EXPECT_FALSE(rig.outs.sent["a"].empty());
    EXPECT_TRUE(rig.outs.sent["b"].empty()) << "a port chosen only for notes gets no clock";
    EXPECT_EQ(rig.outs.opens["a"], 1);
}

TEST(HardwarePortsTest, APortThatComesBackIsConnectedAgainAndAnotherDeviceDoesNotDisturbANote) {
    HardwareRig rig({{"Midi Input", "keys"}, {"Hardware", "hw"}}, {{1, 2}});
    rig.setPort("hw", {"z", "Synth Z"});
    EXPECT_EQ(rig.hardware().getPortStatus(), Status::NotConnected);
    rig.outs.plugged.push_back({"z", "Synth Z"}); // an output only: no MIDI input changes with it
    rig.engine.getHardwareMidi().devicesChanged();
    EXPECT_EQ(rig.hardware().getPortStatus(), Status::Connected);

    rig.playKey("Keyboard", juce::MidiMessage::noteOn(1, 60, (juce::uint8)100));
    rig.blocks(3);
    ASSERT_EQ(rig.sounding("z"), Notes{60});
    std::erase(rig.outs.plugged, kSynthB);
    rig.engine.getHardwareMidi().devicesChanged();
    EXPECT_EQ(rig.sounding("z"), Notes{60});
    EXPECT_EQ(rig.outs.opens["z"], 1);

    rig.outs.plugged.pop_back();
    rig.engine.getHardwareMidi().devicesChanged();
    EXPECT_EQ(rig.hardware().getPortStatus(), Status::NotConnected);
    EXPECT_EQ(rig.hardware().getPort().name, "Synth Z") << "the choice is kept";
    EXPECT_EQ(rig.sounding("z"), Notes{});
}

TEST(HardwarePortsTest, AnEditorOnlyPortIsNeverOfferedNorOpened) {
    HardwareRig rig({{"Hardware", "hw"}}, {});
    rig.outs.plugged.push_back({"v", "Synth VST"});
    rig.engine.getHardwareMidi().devicesChanged();
    EXPECT_EQ(rig.engine.getHardwareMidi().offerablePorts(), (std::vector<synth::MidiPortRef>{kSynthA, kSynthB}));
    rig.setPort("hw", {"v", "Synth VST"}); // as an old project could ask
    rig.engine.getMidiClock().setPorts({{"v", "Synth VST", 0}});
    EXPECT_EQ(rig.outs.opens["v"], 0);
    EXPECT_EQ(rig.hardware().getPortStatus(), Status::NotConnected);
}

TEST(HardwarePortsTest, AnEditorOnlyInputStaysClosedWhoeverAsks) {
    const juce::MidiDeviceInfo editor{"Synth VST", "in-vst"}, own{"Synth MIDI", "in-midi"};
    InputListEngine engine({editor, own});
    EXPECT_FALSE(engine.openMidiInput(editor));
    engine.openMidiDevicesForRemote({"Synth VST"});
    engine.setMidiInputOn(editor, true);
    EXPECT_FALSE(engine.isMidiInputOn(editor));
    EXPECT_TRUE(engine.isMidiInputOn(own));
    EXPECT_TRUE(engine.getOpenMidiInputIdentifiers().empty());
    engine.shutdown();
}

// The device manager opens what its saved state names, before the engine has a say.
TEST(HardwarePortsTest, ASavedDeviceStateLosesItsEditorOnlyPorts) {
    auto state = juce::parseXML(R"(<DEVICESETUP deviceType="CoreAudio" defaultMidiOutput="Synth VST"
        defaultMidiOutputDevice="out-vst"><MIDIINPUT name="Synth VST" identifier="in-vst"/>
        <MIDIINPUT name="Synth MIDI" identifier="in-midi"/></DEVICESETUP>)");
    ASSERT_NE(state, nullptr);
    synth::stripEditorOnlyMidiPorts(*state);
    ASSERT_EQ(state->getNumChildElements(), 1);
    EXPECT_EQ(state->getFirstChildElement()->getStringAttribute("identifier"), "in-midi");
    EXPECT_FALSE(state->hasAttribute("defaultMidiOutput"));
    EXPECT_FALSE(state->hasAttribute("defaultMidiOutputDevice"));
}

TEST(HardwarePortsTest, APluginATestAndAnAutomationLaunchOpenNoRealPort) {
    for (const auto mode : {AudioEngine::HostMode::Hosted, AudioEngine::HostMode::Standalone}) {
        SCOPED_TRACE(mode == AudioEngine::HostMode::Hosted ? "hosted" : "silent device");
        FakeMidiOuts outs;
        AudioEngine engine(mode);
        engine.getHardwareMidi().setBackendForTest(outs.backend(), false);
        if (mode == AudioEngine::HostMode::Standalone)
            engine.setSilentAudioDevice(true);
        engine.initialise();
        auto module = std::make_unique<HardwareModule>();
        auto* hardware = module.get();
        hardware->setPort(kSynthA);
        engine.getGraph().addNode(std::move(module));
        engine.getHardwareMidi().refresh();
        engine.getMidiClock().setPorts({{"b", "Synth B", 0}});
        EXPECT_TRUE(outs.opens.empty());
        EXPECT_TRUE(engine.getHardwareMidi().offerablePorts().empty());
        EXPECT_EQ(hardware->getPortStatus(), Status::NotConnected);

        engine.getHardwareMidi().setPortsAllowed(true); // only this was in the way
        EXPECT_EQ(hardware->getPortStatus(), Status::Connected);
        EXPECT_EQ(outs.opens["b"], 1);
        engine.shutdown();
    }
}

TEST(HardwarePortsTest, ThePortIsSavedWithTheProjectAndSoIsNone) {
    HardwareRig rig({{"Hardware", "hw"}, {"Hardware", "none"}}, {});
    rig.setPort("hw", kSynthB);
    const auto saved = synth::AIStateMapper::graphToJSON(rig.engine.getGraph());
    rig.setPort("hw", kSynthA);
    rig.setPort("none", kSynthA);
    rig.load(juce::JSON::parse(juce::JSON::toString(saved)));
    EXPECT_EQ(rig.hardware().getPort(), kSynthB);
    EXPECT_EQ(rig.hardware().getPortStatus(), Status::Connected);
    EXPECT_TRUE(rig.hardware("none").getPort().isEmpty());
}
