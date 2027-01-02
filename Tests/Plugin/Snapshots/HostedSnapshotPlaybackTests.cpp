// Who writes a hosted plugin's parameter while snapshots move it, and what counts as the user turning a knob.
#include "../../Modules/Filter/AllocationCounter.h"
#include "HostedSnapshotRig.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <set>
#include <thread>

using namespace hosted_snapshot_test;

namespace {

/** One block straight through the module, `cv` held on `channel`. */
void renderModule(HostedPluginModule& module, int channel = -1, float cv = 0.0f, int blocks = 1) {
    juce::AudioBuffer<float> buffer(juce::jmax(module.getTotalNumInputChannels(), module.getTotalNumOutputChannels()),
                                    kBlock);
    juce::MidiBuffer midi;
    for (int i = 0; i < blocks; ++i) {
        buffer.clear();
        if (channel >= 0)
            juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), cv, kBlock);
        module.processBlock(buffer, midi);
    }
}

int writesTo(Rig& rig, int index) {
    return dynamic_cast<synth::test::StubHostedParameter&>(rig.param(index)).setValueCalls;
}

} // namespace

TEST(HostedSnapshotPlaybackTest, TheRingMovesWhatDiffersAndNothingElse) {
    Rig rig(patch(false));
    EXPECT_EQ(rig.hosted().differing(), (std::vector<juce::String>{"cutoff", "legacy:3", "mode"}));
    const int resoWrites = writesTo(rig, kReso);

    rig.ring(0.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.125f, kFloor);
    EXPECT_NEAR(rig.live(kDrive), 0.25f, kFloor) << "a parameter without an id is addressed by its index";
    EXPECT_EQ(rig.live(kMode), 0.0f);

    rig.ring(1.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.875f, kFloor);
    EXPECT_NEAR(rig.live(kDrive), 0.75f, kFloor);
    EXPECT_EQ(rig.live(kMode), 1.0f);

    std::set<float> modes, cutoffs;
    for (int k = 0; k <= 20; ++k) {
        rig.ring((float)k / 20.0f);
        rig.render(2);
        modes.insert(rig.live(kMode));
        cutoffs.insert(rig.live(kCutoff));
    }
    EXPECT_EQ(modes, (std::set<float>{0.0f, 1.0f})) << "a switch takes the nearest snapshot's value";
    EXPECT_GT(cutoffs.size(), 10u);
    EXPECT_EQ(writesTo(rig, kReso), resoWrites) << "a parameter that is the same in both is the plugin's own";
}

TEST(HostedSnapshotPlaybackTest, ARestingRingWritesNothing) {
    Rig rig(patch(false));
    rig.render(8);
    const int before = writesTo(rig, kCutoff);
    rig.render(50);
    EXPECT_EQ(writesTo(rig, kCutoff), before);
}

TEST(HostedSnapshotPlaybackTest, TheJacksAndALfoReachTheRing) {
    Rig rig(patch(true));
    std::set<float> seen;
    for (int k = 0; k < 60; ++k) {
        rig.render();
        seen.insert(rig.live(kCutoff));
    }
    EXPECT_GT(seen.size(), 40u);
    EXPECT_GT(*seen.rbegin() - *seen.begin(), 0.2f);

    Rig still(patch(false));
    renderModule(still.module(), 64, 0.5f, 4);
    EXPECT_NEAR(still.live(kCutoff), 0.875f, 1e-4f) << "Snap X is channel 64";
}

// A cable swings around whatever the snapshots say, and nothing it does is taken for the parameter's own value.
TEST(HostedSnapshotPlaybackTest, ACableAddsOnTopOfTheBlend) {
    Rig rig(patch(false));
    const int channel = rig.module().bindModSlot("cutoff");
    ASSERT_GE(channel, 0);
    renderModule(rig.module(), channel, 0.1f, 4);
    EXPECT_NEAR(rig.live(kCutoff), 0.6f, 1e-4f);
    EXPECT_NEAR(*rig.module().modSlotBase("cutoff"), 0.5f, 1e-4f);

    rig.ring(0.0f);
    for (const float cv : {0.2f, 0.05f, -0.1f, 0.3f}) {
        renderModule(rig.module(), channel, cv, 4);
        EXPECT_NEAR(rig.live(kCutoff), 0.125f + cv, 1e-4f);
        EXPECT_NEAR(*rig.module().modSlotBase("cutoff"), 0.125f, 1e-4f);
    }
    rig.hosted().collectEdits();
    EXPECT_FLOAT_EQ(rig.stored(0, "cutoff"), 0.125f);

    rig.module().releaseModSlot(channel);
    renderModule(rig.module(), -1, 0.0f, 80);
    EXPECT_NEAR(rig.live(kCutoff), 0.125f, 1e-4f) << "without the cable the blend goes on";
}

TEST(HostedSnapshotPlaybackTest, ALaneWinsWhileItPlays) {
    Rig rig(patch(true));
    synth::TimelineDoc doc;
    const auto track = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    synth::AutomationLane::RangeSnapshot range;
    range.minValue = 0.0f;
    range.maxValue = 1.0f;
    const auto lane = doc.addLane(track, kPluginUuid, "cutoff", range);
    ASSERT_TRUE(lane.isValid());
    doc.addBreakpoint(lane, 0.0, 0.42, 0.0f, (int)synth::BreakpointCurve::Hold);
    rig.engine.publishTimeline(doc);
    ASSERT_TRUE(rig.driver->getTransport().play());
    rig.render(2);
    std::set<float> drive;
    for (int k = 0; k < 40; ++k) {
        rig.render();
        ASSERT_NEAR(rig.live(kCutoff), 0.42f, 1e-5f) << "block " << k;
        drive.insert(rig.live(kDrive));
    }
    EXPECT_GT(drive.size(), 10u) << "the others still follow the ring";

    rig.driver->getTransport().stop();
    rig.render(120);
    std::set<float> seen;
    for (int k = 0; k < 20; ++k) {
        rig.render();
        seen.insert(rig.live(kCutoff));
    }
    EXPECT_GT(seen.size(), 10u) << "a stopped lane gives the parameter back";
}

TEST(HostedSnapshotPlaybackTest, AHandWinsAndGoesToTheSelectedSnapshot) {
    Rig rig(patch(true));
    HostedSnapshots::setEchoWindowMs(500); // as shipped: a gesture counts under a moving ring too
    rig.snapshots().setSelected(1);
    rig.render(4);
    auto& cutoff = rig.param(kCutoff);
    cutoff.beginChangeGesture();
    for (const float v : {0.3f, 0.35f}) {
        cutoff.setValueNotifyingHost(v);
        for (int k = 0; k < 20; ++k) {
            rig.render();
            ASSERT_FLOAT_EQ(cutoff.getValue(), v) << "the ring overwrote the hand";
        }
    }
    EXPECT_FLOAT_EQ(*rig.hosted().shownValue("cutoff"), 0.35f);
    EXPECT_FLOAT_EQ(rig.stored(1, "cutoff"), 0.35f);
    EXPECT_FLOAT_EQ(rig.stored(0, "cutoff"), 0.125f);
    cutoff.endChangeGesture();
    float last = cutoff.getValue(), largest = 0.0f;
    for (int k = 0; k < 60; ++k) {
        rig.render();
        largest = juce::jmax(largest, std::abs(cutoff.getValue() - last));
        last = cutoff.getValue();
    }
    EXPECT_LT(largest, 0.1f) << "letting go glides";
}

// The parameter was one value everywhere; the turn is what makes it differ, and the others keep what it was.
TEST(HostedSnapshotPlaybackTest, ATurnInThePluginsWindowMakesAParameterDiffer) {
    Rig rig(patch(false));
    rig.ring(0.0f);
    rig.render(2);
    ASSERT_FALSE(rig.hosted().drives("reso"));
    rig.turn(kReso, 0.9f);
    ASSERT_TRUE(rig.hosted().drives("reso"));
    EXPECT_FLOAT_EQ(rig.stored(0, "reso"), 0.9f) << "none selected: the snapshot nearest the ring";
    EXPECT_FLOAT_EQ(rig.stored(1, "reso"), 0.5f);

    rig.turn(kBypass, 1.0f);
    rig.turn(kLocked, 0.8f);
    EXPECT_FALSE(rig.hosted().drives("bypass")) << "a plugin's own bypass is no sound to blend";
    EXPECT_FALSE(rig.hosted().drives("locked")) << "not for a host to write";
}

// Some plugins tell their window's edits without a gesture, or from another thread.
TEST(HostedSnapshotPlaybackTest, AnEditWithoutAGestureOrFromAnotherThreadCounts) {
    Rig rig(patch(false));
    rig.snapshots().setSelected(0);
    rig.render(4);
    rig.param(kReso).setValueNotifyingHost(0.8f);
    rig.hosted().collectEdits();
    EXPECT_FLOAT_EQ(rig.stored(0, "reso"), 0.8f);

    std::thread([&] { rig.turn(kCutoff, 0.33f); }).join();
    rig.hosted().collectEdits();
    EXPECT_FLOAT_EQ(rig.stored(0, "cutoff"), 0.33f);
}

TEST(HostedSnapshotPlaybackTest, AnEchoOfTheBlendIsNoEdit) {
    Rig rig(patch(true));
    HostedSnapshots::setEchoWindowMs(60000);
    const auto before = rig.snapshotText();
    for (int k = 0; k < 40; ++k) {
        const float late = rig.live(kCutoff);
        rig.render(3);
        const float rounded = std::round(late * 127.0f) / 127.0f;
        if (k % 2 == 0)
            rig.param(kCutoff).setValueNotifyingHost(rounded);
        else
            std::thread([&] { rig.param(kCutoff).setValueNotifyingHost(rounded); }).join();
        rig.hosted().collectEdits();
        ASSERT_EQ(rig.snapshotText(), before) << k;
    }
    // One write makes a macro inside the plugin move another parameter: that is no edit of it either.
    rig.render();
    rig.param(kReso).setValueNotifyingHost(0.77f);
    rig.hosted().collectEdits();
    EXPECT_EQ(rig.snapshotText(), before);
}

// The message thread may be busy for seconds (a project loading) with a report waiting. When it came is what counts.
TEST(HostedSnapshotPlaybackTest, AnEchoTakenInLateIsNoEdit) {
    Rig rig(patch(false));
    rig.render(4);
    const auto before = rig.snapshotText();
    HostedSnapshots::setEchoWindowMs(60000);
    rig.ring(0.8f);
    rig.render(4);
    std::thread([&] { rig.param(kCutoff).setValueNotifyingHost(0.44f); }).join();
    HostedSnapshots::setEchoWindowMs(0); // the blend has been still for long
    rig.hosted().collectEdits();
    EXPECT_EQ(rig.snapshotText(), before);
}

TEST(HostedSnapshotPlaybackTest, AProgramChangeLeavesTheSnapshotsAlone) {
    Rig rig(patch(false));
    rig.ring(0.0f);
    rig.render(4);
    const auto before = rig.snapshotText();
    for (const int index : {kCutoff, kReso, kDrive})
        rig.param(index).setValueNotifyingHost(0.66f);
    rig.plugin().updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withProgramChanged(true));
    rig.hosted().collectEdits();
    rig.render(4);
    EXPECT_EQ(rig.snapshotText(), before);
    EXPECT_NEAR(rig.live(kCutoff), 0.125f, kFloor) << "what the snapshots move comes back, at a resting ring too";
    EXPECT_FLOAT_EQ(rig.live(kReso), 0.66f) << "the rest is the program's";
}

TEST(HostedSnapshotPlaybackTest, AKeptOutParameterStaysWhereItRests) {
    Rig rig(patch(false));
    rig.render(4);
    rig.snapshots().setKeptOut({"cutoff"});
    EXPECT_FALSE(rig.hosted().drives("cutoff"));
    rig.ring(1.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.5f, 1e-4f);
    EXPECT_NEAR(rig.live(kDrive), 0.75f, 1e-4f);
}

TEST(HostedSnapshotPlaybackTest, TheBlendNeverAllocatesOnTheAudioThread) {
    std::vector<StubParamSpec> many;
    for (int i = 0; i < 100; ++i)
        many.push_back({"p" + juce::String(i), "P" + juce::String(i), 0.5f});
    Rig rig(patch(false, {}), many);
    const int channel = rig.module().bindModSlot("p7");
    auto low = rig.snapshots().capture("Low"), high = low;
    low.position = {0.0f, 0.5f, 0.5f};
    high.position = {1.0f, 0.5f, 0.5f};
    for (int i = 0; i < 100; ++i) {
        low.plugin.set("p" + juce::String(i), 0.1f);
        high.plugin.set("p" + juce::String(i), 0.9f);
    }
    rig.snapshots().setList({low, high});
    juce::AudioBuffer<float> buffer(juce::jmax(rig.module().getTotalNumInputChannels(), 64), kBlock);
    juce::MidiBuffer midi;
    buffer.clear();
    rig.module().processBlock(buffer, midi);
    for (int k = 0; k < 8; ++k) {
        rig.ring((float)k / 8.0f);
        if (k == 6)
            rig.snapshots().setList({}); // a table to adopt and a hundred parameters to let go of
        buffer.clear();
        buffer.setSample(channel, 0, 0.1f);
        const synth::test::AllocationScope scope;
        rig.module().processBlock(buffer, midi);
        EXPECT_EQ(scope.count(), 0) << k;
    }
}

// An export renders through the same path; two runs from the start write the same values, whatever the block thread.
TEST(HostedSnapshotPlaybackTest, ABounceWritesWhatPlayingWrote) {
    std::vector<float> runs[2];
    for (auto& run : runs) {
        Rig rig(patch(true));
        for (int k = 0; k < 80; ++k) {
            rig.render();
            for (const int index : {kCutoff, kMode, kDrive})
                run.push_back(rig.live(index));
        }
    }
    EXPECT_EQ(runs[0], runs[1]);
}
