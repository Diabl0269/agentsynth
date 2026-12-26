// MixerOutputSwitchTests.cpp: the engine's on/off for an output pair, which the mixer Output menu's switches flip, on
// the silent test device: the last output stays on, and a pair turned off stays off.
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/SilentAudioDevice.h"
#include "Mixer/OutputPair.h"
#include <gtest/gtest.h>

namespace {
using synth::OutputPair;

struct Engine {
    AudioEngine engine;
    Engine() {
        engine.setSilentAudioDevice(true);
        engine.setSilentDeviceState(juce::parseXML("<DEVICESETUP deviceType=\"Silent\" "
                                                   "audioOutputDeviceName=\"Silent test output\" silentOutputs=\"4\" "
                                                   "audioDeviceOutChans=\"11\"/>"));
        engine.initialise();
    }
    ~Engine() { engine.shutdown(); }
    int open() {
        return engine.getDeviceManager().getCurrentAudioDevice()->getActiveOutputChannels().countNumberOfSetBits();
    }
};

const OutputPair kMain{};
const OutputPair k34{2, 2};
} // namespace

TEST(MixerOutputSwitch, TheLastOutputThatIsOnCannotBeTurnedOff) {
    Engine e;
    ASSERT_EQ(e.open(), 2);
    EXPECT_TRUE(e.engine.isDeviceOutputPairOn(kMain));
    EXPECT_FALSE(e.engine.canTurnOffDeviceOutputPair(kMain));
    EXPECT_FALSE(e.engine.setDeviceOutputPairOn(kMain, false));
    EXPECT_EQ(e.open(), 2);
}

TEST(MixerOutputSwitch, APairTurnsOnAndOffAndMainCanGoOnceAnotherIsOn) {
    Engine e;
    EXPECT_FALSE(e.engine.isDeviceOutputPairOn(k34));
    ASSERT_TRUE(e.engine.setDeviceOutputPairOn(k34, true));
    EXPECT_TRUE(e.engine.isDeviceOutputPairOn(k34));
    EXPECT_EQ(e.open(), 4);
    ASSERT_TRUE(e.engine.setDeviceOutputPairOn(kMain, false));
    EXPECT_FALSE(e.engine.isDeviceOutputPairOn(kMain));
    EXPECT_FALSE(e.engine.canTurnOffDeviceOutputPair(k34));
    EXPECT_TRUE(e.engine.canTurnOffDeviceOutputPair(kMain)) << "turning an off pair off leaves 3/4 on";
}

TEST(MixerOutputSwitch, APairTheDeviceLacksChangesNothing) {
    Engine e;
    EXPECT_FALSE(e.engine.setDeviceOutputPairOn(OutputPair{6, 2}, true));
    EXPECT_EQ(e.open(), 2);
}
