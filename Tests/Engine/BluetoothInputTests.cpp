// BluetoothInputTests.cpp: a Bluetooth microphone is never opened by itself. The engine's own paths against the silent
// device's fake microphones, the remembered pick, and the guard that nothing else picks a default input.
#include "../FakeAudioIODevice.h"
#include "../TestWait.h"
#include "../UI/SourceScan.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/DeviceInputEnable.h"
#include "AudioEngine/SilentAudioDeviceInputs.h"
#include <gtest/gtest.h>

namespace {

constexpr const char* kSetup = R"(<DEVICESETUP deviceType="Silent" audioOutputDeviceName="Silent test output" )"
                               R"(silentInputs="Test AirPods|bluetooth;Test built-in|builtin"/>)";

// An interface, the headphones' microphone (the system default input) and the built-in one.
class UnpluggableType : public juce::AudioIODeviceType {
public:
    // The manager reports an open device's own type name, so this one must match FakeAudioIODevice's.
    UnpluggableType()
        : AudioIODeviceType("Test") {}

    void scanForDevices() override {}
    juce::StringArray getDeviceNames(bool wantInputs) const override {
        juce::StringArray names =
            wantInputs ? juce::StringArray{"Pods", "Built-in Mic"} : juce::StringArray{"Speakers"};
        if (plugged_)
            names.add("Interface");
        return names;
    }
    int getDefaultDeviceIndex(bool) const override { return 0; }
    int getIndexOfDevice(juce::AudioIODevice*, bool) const override { return 0; }
    bool hasSeparateInputsAndOutputs() const override { return true; }
    juce::AudioIODevice* createDevice(const juce::String&, const juce::String& inputName) override {
        const int inputs = inputName == "Interface" ? 8 : inputName.isEmpty() ? 0 : 1;
        return new synth::test::FakeAudioIODevice(inputs, 2);
    }
    void unplug() {
        plugged_ = false;
        callDeviceChangeListeners();
    }

private:
    bool plugged_ = true;
};

struct SilentRig {
    SilentRig() {
        engine.setSilentAudioDevice(true);
        engine.setSilentDeviceState(juce::parseXML(kSetup));
        engine.initialise();
    }
    AudioEngine engine;
};

} // namespace

// Turning inputs on with a Bluetooth system default opens the built-in microphone.
TEST(BluetoothInputTest, TurningInputsOnPicksTheBuiltInMicrophone) {
    SilentRig rig;
    EXPECT_EQ(rig.engine.getAudioInputInfo().deviceName, "Test built-in");
    EXPECT_FALSE(rig.engine.getAudioInputInfo().onlyBluetoothInputs);
    rig.engine.enableDeviceInputs();
    EXPECT_EQ(rig.engine.getDeviceManager().getAudioDeviceSetup().inputDeviceName, "Test built-in");
    EXPECT_NE(rig.engine.getAudioInputInfo().activeMask, 0u);
}

// The Settings tab's "Use" tick goes through the same choice.
TEST(BluetoothInputTest, UsingAJackPicksTheBuiltInMicrophone) {
    SilentRig rig;
    rig.engine.setDeviceInputsUsed(0, 1, true);
    EXPECT_EQ(rig.engine.getDeviceManager().getAudioDeviceSetup().inputDeviceName, "Test built-in");
}

// With the user's own pick and inputs on, the Bluetooth microphone is kept.
TEST(BluetoothInputTest, ThePickedBluetoothMicrophoneIsKept) {
    SilentRig rig;
    auto& manager = rig.engine.getDeviceManager();
    rig.engine.getInputLayoutStore().setPickedInput("Test AirPods");
    auto setup = manager.getAudioDeviceSetup();
    setup.inputDeviceName = "Test AirPods";
    ASSERT_TRUE(manager.setAudioDeviceSetup(setup, true).isEmpty());
    rig.engine.enableDeviceInputs();
    EXPECT_EQ(manager.getAudioDeviceSetup().inputDeviceName, "Test AirPods");
    EXPECT_EQ(rig.engine.getAudioInputInfo().deviceName, "Test AirPods");
}

TEST(BluetoothInputTest, ASavedStateIsRewrittenAgainstTheManagersOwnInputs) {
    juce::AudioDeviceManager manager;
    synth::audio::Transports transports;
    const auto setup = juce::parseXML(kSetup);
    manager.addAudioDeviceType(synth::makeSilentDeviceType(setup.get(), transports));
    auto saved = juce::parseXML(R"(<DEVICESETUP deviceType="Silent" audioInputDeviceName="Test AirPods" )"
                                R"(audioDeviceInChans="11"/>)");
    synth::preferWiredInput(manager, *saved, {}, transports);
    EXPECT_EQ(saved->getStringAttribute("audioInputDeviceName"), "Test built-in");
    EXPECT_EQ(saved->getStringAttribute("audioDeviceInChans"), "11");
    EXPECT_EQ(manager.getCurrentAudioDevice(), nullptr) << "nothing is opened to decide";
}

TEST(BluetoothInputTest, ThePickIsSavedWithTheInputLayoutAndForgottenWithItsDevice) {
    synth::AudioInputLayoutStore store;
    store.setPickedInput("Test AirPods");
    synth::AudioInputLayoutStore reloaded;
    reloaded.loadJson(store.toJson());
    EXPECT_EQ(reloaded.pickedInput(), "Test AirPods");
    reloaded.touch("CoreAudio", "Test AirPods");
    reloaded.forget("CoreAudio", "Test AirPods");
    EXPECT_TRUE(reloaded.pickedInput().isEmpty());
    reloaded.loadJson(R"({"version": 1, "interfaces": []})");
    EXPECT_TRUE(reloaded.pickedInput().isEmpty());
}

// Bug kind auto-pick-degrades-device: only the Bluetooth-aware chooser may take a default input. Any other code that
// asks for one, or opens inputs through JUCE's own defaults, can switch a user's headphones into call mode.
TEST(BluetoothInputTest, OnlyTheChooserPicksADefaultInput) {
    const std::regex defaultInput(R"((?:\.|->)getDefaultDeviceIndex\s*\((?!\s*false\b))"
                                  R"(|initialiseWithDefaultDevices\s*\((?!\s*0\b))"
                                  R"(|[Dd]eviceManager\w*(?:\(\))?\s*\.\s*initialise\s*\((?!\s*0\b))"
                                  R"(|getDefaultInputDevice|kAudioHardwarePropertyDefaultInputDevice)");
    const auto found = synth::test::source_scan::countCallSites(
        defaultInput, "",
        {"getDefaultDeviceIndex", "initialise", "getDefaultInputDevice", "kAudioHardwarePropertyDefaultInputDevice"});
    for (const auto& [file, count] : found)
        if (file != "Source/AudioEngine/DeviceInputEnable.cpp")
            ADD_FAILURE() << file << " picks a default input device: use synth::chooseInputDeviceOf "
                          << "(AudioEngine/DeviceInputEnable.h)";
    EXPECT_EQ(found.count("Source/AudioEngine/DeviceInputEnable.cpp"), 1u) << "the pattern no longer matches anything";
}

// Unplugging the interface in use must not let the fallback open the headphones' microphone.
// Regression test for FRO3279: unplugging the interface opened the headphones' microphone.
TEST(BluetoothInputTest, UnpluggingTheInterfaceDoesNotOpenTheBluetoothMicrophone) {
    AudioEngine engine;
    engine.initialise();
    engine.getDeviceTransports().isBluetooth = [](const juce::String& name) { return name == "Pods"; };
    engine.getDeviceTransports().isBuiltIn = [](const juce::String& name) { return name == "Built-in Mic"; };

    auto& manager = engine.getDeviceManager();
    auto owned = std::make_unique<UnpluggableType>();
    auto* type = owned.get();
    manager.addAudioDeviceType(std::move(owned));
    manager.setCurrentAudioDeviceType("Test", true);
    auto setup = manager.getAudioDeviceSetup();
    setup.outputDeviceName = "Interface";
    setup.inputDeviceName = "Interface";
    setup.sampleRate = synth::test::kFakeDeviceSampleRate;
    setup.bufferSize = synth::test::kFakeDeviceBlockSize;
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    setup.inputChannels.setRange(0, 8, true);
    ASSERT_TRUE(manager.setAudioDeviceSetup(setup, true).isEmpty());
    ASSERT_EQ(manager.getAudioDeviceSetup().inputDeviceName, "Interface");

    type->unplug();
    EXPECT_TRUE(synth::test::flushMessageQueue()); // the manager's change message reaches the engine

    ASSERT_NE(manager.getCurrentAudioDevice(), nullptr) << "playback falls back to another device";
    EXPECT_NE(manager.getAudioDeviceSetup().inputDeviceName, "Pods");
    engine.shutdown();
}
