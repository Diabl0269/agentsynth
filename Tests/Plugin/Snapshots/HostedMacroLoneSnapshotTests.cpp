// A macro with one snapshot stores only what differs from its plugin's own values, so those have to be the right ones:
// a plugin may report the state it was given late, and may be somewhere else when an undo step brings a snapshot back.
#include "HostedMacroSnapshotRig.h"

using namespace hosted_snapshot_test;

namespace {

struct Saved {
    juce::var project, macros;
    juce::String map;
};

constexpr float kSavedDrive = 0.65f; // left out of the file, and not what a new plugin starts with

/** The macro's one snapshot at 0.125 / 0.5 / kSavedDrive, saved with the plugin's knobs at 0.7 / 0.9; `own` gives the
   plugin's card one of its own from the same moment. */
Saved savedWithOneSnapshot(bool own = false) {
    MacroPluginRig rig;
    rig.turn(kDrive, kSavedDrive);
    rig.turn(kCutoff, 0.125f);
    if (own)
        rig.snapshots().setList({rig.snapshots().capture("Mine")});
    rig.save("Dark", 0.0f);
    rig.turn(kCutoff, 0.7f);
    rig.turn(kReso, 0.9f);
    return {rig.json(), rig.macros.toVar(), rig.mapText()};
}

auto restoringLate() {
    ParamStatePlugin::restoresLate() = true;
    return juce::ScopeGuard{[] { ParamStatePlugin::restoresLate() = false; }};
}

auto settlingFor(int ms) {
    HostedSnapshots::setSettleWindowMs(ms);
    return juce::ScopeGuard{[] { HostedSnapshots::setSettleWindowMs(5000); }};
}

/** A preset picked in the plugin's window: several parameters at once, no gesture. */
void preset(Rig& rig, float cutoff, float reso, float drive) {
    rig.param(kCutoff).setValueNotifyingHost(cutoff);
    rig.param(kReso).setValueNotifyingHost(reso);
    rig.param(kDrive).setValueNotifyingHost(drive);
}

void expectStored(MacroPluginRig& rig, int s, float cutoff, float reso, float drive) {
    EXPECT_FLOAT_EQ(rig.mapStored(s, "cutoff"), cutoff);
    EXPECT_FLOAT_EQ(rig.mapStored(s, "reso"), reso);
    EXPECT_FLOAT_EQ(rig.mapStored(s, "legacy:3"), drive);
}

} // namespace

TEST(HostedMacroLoneSnapshotTest, ReopenedWithAPluginThatRestoresLateItKeepsItsValues) {
    const auto saved = savedWithOneSnapshot();
    const auto late = restoringLate();
    for (const bool all : {true, false}) {
        SCOPED_TRACE(all ? "several at once" : "one alone");
        MacroPluginRig rig({}, /*wait*/ false);
        rig.open(saved.project, saved.macros);
        ASSERT_FLOAT_EQ(rig.live(kReso), 0.5f) << "not restored yet";
        if (!all) // the others already hold what was saved
            for (int i = 0; i < rig.plugin().getParameters().size(); ++i)
                if (i != kDrive) {
                    rig.param(i).setValueNotifyingHost(rig.plugin().arriving[(size_t)i].second);
                    rig.share().collectEdits();
                }
        rig.plugin().finishRestoring();
        EXPECT_EQ(rig.mapText(), saved.map);
        rig.engine.publishTimeline(rig.doc); // any edit of the project does
        EXPECT_EQ(rig.mapText(), saved.map);
        rig.turn(kDrive, 0.3f);
        rig.save("Bright", 1.0f);
        expectStored(rig, 0, 0.125f, 0.5f, kSavedDrive);
        expectStored(rig, 1, 0.7f, 0.9f, 0.3f);
        ASSERT_TRUE(rig.step(false));
        ASSERT_EQ(rig.map().list().size(), 1u);
        expectStored(rig, 0, 0.125f, 0.5f, kSavedDrive);
    }
}

// Nothing reads the plugin between its late report and the preset but the timer.
TEST(HostedMacroLoneSnapshotTest, APresetAfterThePluginHasSettledIsAChange) {
    const auto saved = savedWithOneSnapshot();
    const auto late = restoringLate();
    const auto window = settlingFor(400);
    MacroPluginRig rig({}, /*wait*/ false);
    rig.open(saved.project, saved.macros);
    rig.plugin().finishRestoring();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(700);
    preset(rig, 0.05f, 0.15f, 0.25f);
    rig.save("Preset", 1.0f);
    expectStored(rig, 0, 0.125f, 0.5f, kSavedDrive);
    expectStored(rig, 1, 0.05f, 0.15f, 0.25f);
}

TEST(HostedMacroLoneSnapshotTest, UndoAndRedoBringItBackWhereverThePluginIsByThen) {
    MacroPluginRig rig;
    rig.turn(kCutoff, 0.125f);
    rig.save("Dark", 0.0f);
    rig.turn(kCutoff, 0.875f); // in the window, so no step
    rig.save("Bright", 1.0f);
    rig.render(4);
    ASSERT_TRUE(rig.step(false));
    rig.render(4);
    ASSERT_EQ(rig.map().list().size(), 1u);
    expectStored(rig, 0, 0.125f, 0.5f, 0.4f);
    for (int round = 0; round < 2; ++round) {
        SCOPED_TRACE(round);
        ASSERT_TRUE(rig.step(false)); // the map goes with its snapshot
        ASSERT_EQ(rig.mapNode(), nullptr);
        preset(rig, 0.6f, round == 0 ? 0.8f : 0.1f, 0.2f);
        rig.render();
        ASSERT_TRUE(rig.step(true));
        rig.render(3);
        ASSERT_NE(rig.mapNode(), nullptr);
        expectStored(rig, 0, 0.125f, 0.5f, 0.4f);
        EXPECT_FLOAT_EQ(rig.live(kReso), round == 0 ? 0.8f : 0.1f) << "the preset stays";
    }
}

// The key in the file is unknown to a new session until the values are there; from then on undo finds them too.
TEST(HostedMacroLoneSnapshotTest, AfterAReloadItStillComesBackWhole) {
    const auto saved = savedWithOneSnapshot();
    for (const bool lateReport : {false, true}) {
        SCOPED_TRACE(lateReport ? "late" : "at once");
        ParamStatePlugin::restoresLate() = lateReport;
        const juce::ScopeGuard after{[] { ParamStatePlugin::restoresLate() = false; }};
        MacroPluginRig rig({}, /*wait*/ false);
        rig.open(saved.project, saved.macros);
        rig.plugin().finishRestoring();
        ASSERT_TRUE(rig.edit([&] { synth::removeMacroSnapshots(rig.graph(), rig.doc, rig.macros, "macro"); }));
        preset(rig, 0.3f, 0.3f, 0.3f);
        ASSERT_TRUE(rig.step(false));
        ASSERT_NE(rig.mapNode(), nullptr);
        expectStored(rig, 0, 0.125f, 0.5f, kSavedDrive);
        rig.plugin().finishRestoring();
        rig.share().collectEdits();
        rig.hosted().collectEdits();
        expectStored(rig, 0, 0.125f, 0.5f, kSavedDrive);
    }
}

TEST(HostedMacroLoneSnapshotTest, TheCardsOwnLoneSnapshotIsAsSafeInsideAMacro) {
    const auto saved = savedWithOneSnapshot(/*own*/ true);
    const auto late = restoringLate();
    for (const bool macroFirst : {true, false}) {
        SCOPED_TRACE(macroFirst);
        MacroPluginRig rig({}, /*wait*/ false);
        rig.open(saved.project, saved.macros);
        rig.plugin().finishRestoring();
        rig.engine.publishTimeline(rig.doc);
        if (macroFirst)
            rig.share().collectEdits();
        else
            rig.hosted().collectEdits();
        rig.turn(kCutoff, 0.05f);
        rig.turn(kReso, 0.15f);
        rig.turn(kDrive, 0.25f);
        rig.save("Turned", 1.0f);
        rig.mapRing(0.3f);
        rig.render(4);
        const auto own = rig.snapshots().list();
        ASSERT_EQ(own.size(), 1u);
        EXPECT_FLOAT_EQ(rig.stored(0, "cutoff"), 0.125f);
        EXPECT_FLOAT_EQ(rig.stored(0, "reso"), 0.5f);
        EXPECT_FLOAT_EQ(rig.stored(0, "legacy:3"), kSavedDrive);
        expectStored(rig, 0, 0.125f, 0.5f, kSavedDrive);
    }
}

// Two snapshots move the plugin again after an undo, and it reports the state of that step only then.
TEST(HostedMacroLoneSnapshotTest, AnUndoneMapIsRightAlsoWhenThePluginReportsLate) {
    MacroPluginRig rig;
    rig.saveTwo();
    const auto two = rig.mapText();
    ASSERT_TRUE(rig.edit([&] {
        synth::removeMacroSnapshots(rig.graph(), rig.doc, rig.macros, "macro");
        preset(rig, 0.05f, 0.15f, 0.25f);
    }));
    const auto late = restoringLate();
    ASSERT_TRUE(rig.step(false));
    EXPECT_EQ(rig.mapText(), two);
    rig.plugin().finishRestoring();
    rig.share().collectEdits();
    rig.hosted().collectEdits();
    EXPECT_EQ(rig.mapText(), two);
    rig.render(200);
    EXPECT_NEAR(rig.live(kCutoff), 0.5f, kFloor) << "the ring is halfway";
    EXPECT_EQ(rig.mapText(), two);
}

TEST(HostedMacroLoneSnapshotTest, UndoingTheSecondLeavesThePluginWhereItWasAlsoWhenLate) {
    for (const bool lateReport : {false, true}) {
        SCOPED_TRACE(lateReport ? "late" : "at once");
        MacroPluginRig rig;
        rig.turn(kCutoff, 0.125f);
        rig.save("Dark", 0.0f);
        rig.turn(kCutoff, 0.875f);
        rig.save("Bright", 1.0f);
        rig.render(4);
        ASSERT_TRUE(rig.edit([&] {
            auto list = rig.map().list();
            list.pop_back();
            rig.map().setList(list);
        }));
        const float left = rig.live(kCutoff);
        expectStored(rig, 0, 0.125f, 0.5f, 0.4f);
        ParamStatePlugin::restoresLate() = lateReport;
        const juce::ScopeGuard after{[] { ParamStatePlugin::restoresLate() = false; }};
        ASSERT_TRUE(rig.step(false));
        rig.plugin().finishRestoring();
        rig.render(4);
        EXPECT_EQ(rig.map().list().size(), 2u);
        ASSERT_TRUE(rig.step(true));
        rig.plugin().finishRestoring();
        rig.render(4);
        ASSERT_EQ(rig.map().list().size(), 1u);
        expectStored(rig, 0, 0.125f, 0.5f, 0.4f);
        EXPECT_NEAR(rig.live(kCutoff), left, kFloor);
    }
}
