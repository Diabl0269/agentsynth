// MidiOutPortsTests.cpp: the shared hardware MIDI outputs -- one open port for clock and notes, and no note left
// sounding whatever happens to its source or its port.
#include "FakeMidiOuts.h"
#include <gtest/gtest.h>

using synth::MidiOutPorts;
using synth::MidiPortRef;
using synth::test::Bytes;
using synth::test::FakeMidiOuts;
using List = std::vector<Bytes>;

namespace {
const MidiPortRef kA{"a", "Synth A"}, kB{"b", "Synth B"};

struct Rig {
    FakeMidiOuts outs;
    std::unique_ptr<MidiOutPorts> ports = std::make_unique<MidiOutPorts>(outs.backend());

    void push(int source, Bytes bytes, double inMs = 0.0) {
        ports->pushNote(source, ports->generation(source), bytes.data(), (int)bytes.size(), outs.nowMs + inMs);
    }
    void run(double ms = 0.0) {
        outs.nowMs += ms;
        ports->serviceForTest();
    }
    List got(const char* id = "a") { return outs.take(id); }
};
} // namespace

TEST(MidiOutPortsTest, ClockAndNotesShareOnePortAndTheClockOffsetNeverDelaysANote) {
    Rig rig;
    rig.ports->setClockPorts({{kA, 100}});
    rig.ports->setNotePort(0, kA);
    EXPECT_EQ(rig.outs.opens["a"], 1);
    const std::uint8_t clock = 0xF8;
    rig.ports->pushClock(&clock, 1, rig.outs.nowMs + 10.0, 50.0);
    rig.push(0, {0x90, 60, 100}, 10.0);
    rig.run(10.0);
    EXPECT_EQ(rig.got(), (List{{0x90, 60, 100}}));
    rig.run(100.0);
    EXPECT_EQ(rig.got(), (List{{0xF8}}));
}

TEST(MidiOutPortsTest, ANotesOnlyPortGetsNoClockAndNoStop) {
    Rig rig;
    rig.ports->setClockPorts({{kB, 0}});
    rig.ports->setNotePort(0, kA);
    const std::uint8_t clock = 0xF8;
    rig.ports->pushClock(&clock, 1, rig.outs.nowMs, 0.0);
    rig.run();
    EXPECT_EQ(rig.ports->numClockPorts(), 1);
    EXPECT_EQ(rig.got("b"), (List{{0xF8}}));
    rig.ports->setNotePort(0, {});
    rig.run();
    EXPECT_TRUE(rig.got("a").empty());
}

TEST(MidiOutPortsTest, LosingTheClockStopsItAndKeepsThePortOpenForItsNotesAndTheOtherWayRound) {
    Rig rig;
    rig.ports->setClockPorts({{kA, 0}});
    rig.ports->setNotePort(0, kA);
    rig.push(0, {0x90, 60, 100});
    rig.run();
    rig.got();
    rig.ports->setClockPorts({});
    EXPECT_EQ(rig.got(), (List{{0xFC}})); // the held note is not cut
    rig.push(0, {0x80, 60, 0});
    rig.run();
    EXPECT_EQ(rig.got(), (List{{0x80, 60, 0}}));

    rig.ports->takeClockResync();
    rig.ports->setClockPorts({{kA, 0}});
    EXPECT_TRUE(rig.ports->takeClockResync()); // a port that gains clock learns the song position
    rig.push(0, {0x90, 62, 100});
    rig.run();
    rig.got();
    rig.ports->setNotePort(0, {});
    EXPECT_EQ(rig.got(), (List{{0x80, 62, 64}})); // no Stop: the clock goes on
    EXPECT_EQ(rig.ports->numClockPorts(), 1);
    EXPECT_EQ(rig.outs.opens["a"], 1);
}

TEST(MidiOutPortsTest, TwoSourcesOnOneKeySendTheOffWhenTheLastOneLetsGo) {
    Rig rig;
    rig.ports->setNotePort(0, kA);
    rig.ports->setNotePort(1, kA);
    EXPECT_EQ(rig.outs.opens["a"], 1);
    rig.push(0, {0x90, 60, 100});
    rig.push(1, {0x90, 60, 90});
    rig.push(0, {0x80, 60, 0});
    rig.run();
    EXPECT_EQ(rig.got(), (List{{0x90, 60, 100}, {0x90, 60, 90}}));
    rig.push(1, {0x80, 60, 0});
    rig.run();
    EXPECT_EQ(rig.got(), (List{{0x80, 60, 0}, {0x80, 60, 0}})); // one for each note-on
    rig.push(1, {0x80, 60, 0});
    rig.run();
    EXPECT_TRUE(rig.got().empty()); // nothing is owed
}

TEST(MidiOutPortsTest, ThePedalLiftsWhenTheLastSourceLiftsIt) {
    Rig rig;
    rig.ports->setNotePort(0, kA);
    rig.ports->setNotePort(1, kA);
    rig.push(0, {0xB0, 64, 127});
    rig.push(1, {0xB0, 64, 127});
    rig.push(0, {0xB0, 64, 0});
    rig.run();
    EXPECT_EQ(rig.got(), (List{{0xB0, 64, 127}, {0xB0, 64, 127}}));
    rig.ports->releaseSource(1);
    EXPECT_EQ(rig.got(), (List{{0xB0, 64, 0}}));
}

TEST(MidiOutPortsTest, AReleaseSendsWhatIsOwedAtOnceAndDropsWhatWasQueued) {
    Rig rig;
    rig.ports->setNotePort(0, kA);
    rig.push(0, {0x90, 60, 100});
    rig.run();
    rig.push(0, {0x90, 62, 100}, 20.0); // in its queue
    rig.run();
    const auto before = rig.ports->generation(0);
    rig.push(0, {0x90, 64, 100}, 20.0); // still in the ring
    rig.got();
    rig.ports->releaseSource(0); // no service() and no audio block after it
    EXPECT_EQ(rig.got(), (List{{0x80, 60, 64}}));
    const Bytes late{0x90, 65, 100};
    rig.ports->pushNote(0, before, late.data(), 3, rig.outs.nowMs); // the rest of the block that was rendering
    rig.run(50.0);
    EXPECT_TRUE(rig.got().empty());
}

TEST(MidiOutPortsTest, QuittingReleasesEverything) {
    Rig rig;
    rig.ports->setNotePort(0, kA);
    rig.ports->setNotePort(7, kB);
    rig.push(0, {0x93, 60, 100});
    rig.push(7, {0x90, 61, 100});
    rig.run();
    rig.ports.reset();
    EXPECT_EQ(rig.got("a"), (List{{0x93, 60, 100}, {0x83, 60, 64}}));
    EXPECT_EQ(rig.got("b"), (List{{0x90, 61, 100}, {0x80, 61, 64}}));
}

TEST(MidiOutPortsTest, ChangingThePortReleasesOnTheOldOneAndARetiredSourceIsNeverHeardAgain) {
    Rig rig;
    rig.ports->setNotePort(0, kA);
    rig.push(0, {0x90, 60, 100});
    rig.run();
    rig.got();
    rig.ports->setNotePort(0, kB);
    EXPECT_EQ(rig.got("a"), (List{{0x80, 60, 64}}));
    rig.push(0, {0x90, 60, 100});
    rig.run();
    EXPECT_EQ(rig.got("b").size(), 1u);
    rig.ports->retireSource(0);
    EXPECT_EQ(rig.got("b"), (List{{0x80, 60, 64}}));
    rig.push(0, {0x90, 60, 100}); // the current generation, but nobody owns the source
    rig.run();
    EXPECT_TRUE(rig.got("b").empty());
}

TEST(MidiOutPortsTest, AFullRingReleasesTheSourceInsteadOfLosingItsNoteOff) {
    Rig rig;
    rig.ports->setNotePort(0, kA);
    rig.push(0, {0x90, 60, 100});
    rig.run();
    for (int i = 0; i < 9000; ++i)
        rig.push(0, {0xB0, 1, (std::uint8_t)(i % 128)}, 5.0);
    rig.push(0, {0x80, 60, 0}, 5.0); // does not fit
    rig.run(10.0);
    EXPECT_TRUE(FakeMidiOuts::sounding(rig.got()).empty());
    rig.push(0, {0x90, 61, 100}); // and it plays on
    rig.run();
    EXPECT_EQ(rig.got(), (List{{0x90, 61, 100}}));
}

TEST(MidiOutPortsTest, ABlockThatStartsEarlyNeverPutsANoteOffBeforeItsNoteOn) {
    Rig rig;
    rig.ports->setNotePort(0, kA);
    rig.push(0, {0x90, 60, 100}, 10.0);
    rig.push(0, {0x80, 60, 0}, 9.0); // the next block's clock read stepped back
    rig.run(20.0);
    EXPECT_EQ(rig.got(), (List{{0x90, 60, 100}, {0x80, 60, 0}}));
}

TEST(MidiOutPortsTest, NotesOfDifferentSourcesLeaveInTimeOrder) {
    Rig rig;
    rig.ports->setNotePort(0, kA);
    rig.ports->setNotePort(1, kA);
    rig.push(0, {0x90, 60, 100}, 8.0);
    rig.push(1, {0x91, 61, 100}, 2.0);
    rig.run(4.0);
    EXPECT_EQ(rig.got(), (List{{0x91, 61, 100}}));
    rig.run(4.0);
    EXPECT_EQ(rig.got(), (List{{0x90, 60, 100}}));
}

TEST(MidiOutPortsTest, ANoteOnThatIsTooOldIsDroppedAndANoteOffNeverIs) {
    Rig rig;
    rig.ports->setNotePort(0, kA);
    rig.push(0, {0x90, 60, 100});
    rig.run();
    rig.push(0, {0x80, 60, 0});
    rig.push(0, {0x90, 62, 100});
    rig.run(5000.0);
    EXPECT_EQ(rig.got(), (List{{0x90, 60, 100}, {0x80, 60, 0}}));
}

TEST(MidiOutPortsTest, AnotherDevicePluggedInOrOutNeitherCutsNorHangsAHeldNote) {
    Rig rig;
    rig.ports->setNotePort(0, kA);
    rig.ports->setNotePort(1, kB);
    rig.push(0, {0x90, 60, 100});
    rig.run();
    rig.got();
    rig.outs.plugged = {kA};
    rig.ports->devicesChanged();
    rig.outs.plugged = {kA, {"c", "Synth C"}, {"b2", "Synth B"}}; // B is back under a new identifier
    rig.ports->devicesChanged();
    EXPECT_TRUE(rig.got().empty());
    EXPECT_EQ(rig.outs.opens["a"], 1);
    EXPECT_TRUE(rig.ports->isNotePortOpen(1));
    rig.push(0, {0x80, 60, 0});
    rig.run();
    EXPECT_EQ(rig.got(), (List{{0x80, 60, 0}}));
}

TEST(MidiOutPortsTest, AMissingPortIsKeptAndConnectsWhenItAppearsAndReleasesWhenItGoes) {
    Rig rig;
    rig.outs.plugged = {kB};
    rig.ports->setNotePort(0, kA);
    EXPECT_FALSE(rig.ports->isNotePortOpen(0));
    rig.push(0, {0x90, 60, 100});
    rig.run();
    rig.outs.plugged = {kA, kB};
    rig.ports->devicesChanged();
    EXPECT_TRUE(rig.ports->isNotePortOpen(0));
    rig.run();
    EXPECT_TRUE(rig.got().empty()); // what it missed is not played late
    rig.push(0, {0x90, 62, 100});
    rig.run();
    rig.outs.plugged = {kB};
    rig.ports->devicesChanged();
    EXPECT_FALSE(rig.ports->isNotePortOpen(0));
    EXPECT_EQ(rig.got(), (List{{0x90, 62, 100}, {0x80, 62, 64}}));
}

TEST(MidiOutPortsTest, AClockReopenReleasesTheNotesOnThatPortFirst) {
    Rig rig;
    rig.ports->setClockPorts({{kA, 0}});
    rig.ports->setNotePort(0, kA);
    rig.push(0, {0x90, 60, 100});
    rig.run();
    rig.ports->reopenClockPorts();
    EXPECT_EQ(rig.got(), (List{{0x90, 60, 100}, {0x80, 60, 64}}));
    EXPECT_EQ(rig.outs.opens["a"], 2);
    EXPECT_TRUE(rig.ports->isNotePortOpen(0));
}

TEST(MidiOutPortsTest, TwoSavedChoicesOfOneDeviceOpenItOnce) {
    Rig rig;
    rig.ports->setClockPorts({{{"old id", "Synth A"}, 0}});
    rig.ports->setNotePort(0, kA);
    EXPECT_EQ(rig.outs.opens["a"], 1);
    EXPECT_EQ(rig.ports->numClockPorts(), 1);
}

TEST(MidiOutPortsTest, AnEditorOnlyPortIsNeverOpenedForClockOrNotes) {
    Rig rig;
    const MidiPortRef editor{"v", "Synth VST"};
    rig.outs.plugged = {kA, editor};
    rig.ports->setClockPorts({{editor, 0}, {kA, 0}});
    rig.ports->setNotePort(0, editor);
    EXPECT_EQ(rig.outs.opens["v"], 0);
    EXPECT_EQ(rig.ports->numClockPorts(), 1);
    EXPECT_FALSE(rig.ports->isNotePortOpen(0));
}

TEST(MidiPortNamesTest, TheLastWordDecidesWhetherAPortIsTheEditors) {
    EXPECT_TRUE(synth::isEditorOnlyMidiPort("Synth VST"));
    EXPECT_TRUE(synth::isEditorOnlyMidiPort("Synth vst "));
    EXPECT_TRUE(synth::isEditorOnlyMidiPort("MIDIIN2 (Synth VST)"));
    EXPECT_FALSE(synth::isEditorOnlyMidiPort("Synth MIDI"));
    EXPECT_FALSE(synth::isEditorOnlyMidiPort("VST Controller"));
    EXPECT_FALSE(synth::isEditorOnlyMidiPort(""));
}

TEST(MidiPortNamesTest, AnOutputPairsWithTheInputOfItsOwnDevice) {
    const std::vector<MidiPortRef> inputs{{"i1", "Synth MIDI"}, {"i2", "Keys"}, {"i3", "MIDIIN2 (Synth)"}};
    const std::vector<MidiPortRef> outputs{{"o1", "Keys"}, {"o2", "Synth MIDI"}, {"o3", "MIDIOUT2 (Synth)"}};
    EXPECT_EQ(synth::inputsPairedWithOutput(outputs[0], outputs, inputs), (std::vector<int>{1}));
    EXPECT_EQ(synth::inputsPairedWithOutput(outputs[1], outputs, inputs), (std::vector<int>{0}));
    EXPECT_EQ(synth::inputsPairedWithOutput(outputs[2], outputs, inputs), (std::vector<int>{2}));
    EXPECT_TRUE(synth::inputsPairedWithOutput({"x", "Other"}, outputs, inputs).empty());
}

TEST(MidiPortNamesTest, TwinsPairByOrderAndAnUnevenSetCountsEveryOne) {
    const std::vector<MidiPortRef> inputs{{"i1", "Synth"}, {"i2", "Synth"}};
    const std::vector<MidiPortRef> outputs{{"o1", "Synth"}, {"o2", "Synth"}};
    EXPECT_EQ(synth::inputsPairedWithOutput(outputs[1], outputs, inputs), (std::vector<int>{1}));
    EXPECT_EQ(synth::inputsPairedWithOutput(outputs[0], {outputs[0]}, inputs), (std::vector<int>{0, 1}));
}
