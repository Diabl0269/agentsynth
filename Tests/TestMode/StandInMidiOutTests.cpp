// The automation launch's made-up MIDI outputs: only its synth opens, what it is sent lands in the log file, and an
// engine with no audio device still reaches it while no real port can be.

#include "TestMode/StandInMidiOut.h"

#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/HardwareMidiOut.h"
#include "Modules/HardwareModule.h"
#include <gtest/gtest.h>

namespace {

using synth::MidiPortRef;
using Status = HardwareModule::PortStatus;

struct TempLog {
    juce::File directory = juce::File::getSpecialLocation(juce::File::tempDirectory)
                               .getChildFile("stand-in-midi-" + juce::Uuid().toString());
    juce::File file = directory.getChildFile(synth::testmode::kStandInMidiLogName);
    TempLog() { directory.createDirectory(); }
    ~TempLog() { directory.deleteRecursively(); }
};

} // namespace

TEST(StandInMidiOutTest, TheTestSynthWritesEachMessageWithItsTimeAndTheEditorPortNeverOpens) {
    TempLog log;
    log.file.replaceWithText("from an earlier launch\n");
    {
        auto backend = synth::testmode::standInMidiBackend(log.file);
        const auto ports = synth::testmode::standInMidiPorts();
        ASSERT_EQ(ports.size(), 2u);
        EXPECT_EQ(backend.available(), ports);
        EXPECT_FALSE(static_cast<bool>(backend.open(ports[1])));
        EXPECT_FALSE(static_cast<bool>(backend.open({"real", "Real synth"})));
        auto sink = backend.open(ports[0]);
        ASSERT_TRUE(static_cast<bool>(sink));
        const std::uint8_t on[] = {0x92, 60, 100};
        const std::uint8_t off[] = {0x82, 60, 0};
        sink(on, 3);
        sink(off, 3);
    } // the last holder gone, the log is complete
    const auto lines = juce::StringArray::fromLines(log.file.loadFileAsString().trim());
    ASSERT_EQ(lines.size(), 2);
    EXPECT_TRUE(lines[0].endsWith(" 92 3C 64")) << lines[0];
    EXPECT_TRUE(lines[1].endsWith(" 82 3C 00")) << lines[1];
    EXPECT_LE(lines[0].getDoubleValue(), lines[1].getDoubleValue());
}

TEST(StandInMidiOutTest, AnAutomationLaunchOffersAndOpensOnlyTheTestSynth) {
    TempLog log;
    AudioEngine engine(AudioEngine::HostMode::Standalone);
    auto& midi = engine.getHardwareMidi();
    midi.useStandInBackend(synth::testmode::standInMidiBackend(log.file));
    engine.setSilentAudioDevice(true);
    engine.initialise(); // says no port may be opened, which is about real ones

    const auto offered = midi.offerablePorts();
    ASSERT_EQ(offered.size(), 1u);
    EXPECT_EQ(offered[0].name, "Test synth");

    auto module = std::make_unique<HardwareModule>();
    auto* hardware = module.get();
    hardware->setPort(offered[0]);
    engine.getGraph().addNode(std::move(module));
    midi.refresh();
    EXPECT_EQ(hardware->getPortStatus(), Status::Connected);

    hardware->setPort(synth::testmode::standInMidiPorts()[1]);
    midi.refresh();
    EXPECT_EQ(hardware->getPortStatus(), Status::NotConnected);
    engine.shutdown();
}
