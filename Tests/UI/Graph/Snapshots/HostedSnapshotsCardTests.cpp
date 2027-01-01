// Snapshots on a hosted plugin's card: the button's states, the plugin's knobs following the ring, and the panel
// through undo, copies, deletion and the plugin going to sleep.
#include "HostedSnapshotsCardRig.h"
#include "KeepOutMenuRig.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"
#include <algorithm>

using namespace keep_out_test;
using namespace hosted_snapshot_test;
using synth::ui::FadeVisibility;
using synth::ui::SnapshotsPanel;

namespace {

/** `count` parameters p0, p1, ... at 0. */
std::vector<StubParamSpec> manySpecs(int count) {
    std::vector<StubParamSpec> out;
    for (int i = 0; i < count; ++i)
        out.push_back({"p" + juce::String(i), "P " + juce::String(i), 0.0f});
    return out;
}

/** Saves the plugin as it is, moves every parameter and saves again. */
void saveTwo(HostedCardRig& rig) {
    rig.click(rig.panel().addButton());
    for (auto* p : rig.plugin().getParameters())
        p->setValueNotifyingHost(0.75f);
    rig.playFor(80);
    rig.click(rig.panel().addButton());
}

bool isInTree(ModuleComponent& card, juce::Component& control) {
    auto traverser = card.createFocusTraverser();
    const auto all = traverser->getAllComponents(&card);
    return std::find(all.begin(), all.end(), &control) != all.end();
}

bool isTabStop(ModuleComponent& card, juce::Component& control) {
    const auto stops = card.getKeyboardControls();
    return std::find(stops.begin(), stops.end(), &control) != stops.end();
}

std::vector<ModulationDisplayInfo> ringsOn(HostedCardRig& rig, const juce::String& paramId) {
    std::vector<ModulationDisplayInfo> out;
    const int own = rig.module().modChannelForParam(paramId);
    for (const auto& info : rig.feature().ringInfos())
        if (info.destChannelIndex == own || rig.feature().ringKnob(info.destChannelIndex) == &rig.knob(paramId))
            out.push_back(info);
    return out;
}

} // namespace

// ---- the button ----

TEST(HostedSnapshotsButton, IsOffAndSaysWhyUntilThePluginIsLoaded) {
    HostedCardRig rig(patch(false), specs(), /*wait=*/false);
    if (rig.module().hasInstance())
        GTEST_SKIP() << "the stub loaded before the card was looked at";
    auto& button = rig.feature().button();
    EXPECT_TRUE(button.isVisible());
    EXPECT_FALSE(button.isEnabled());
    EXPECT_TRUE(button.getTooltip().contains(synth::ui::actiontext::kSnapshotsNoPluginTip)) << button.getTooltip();
    EXPECT_FALSE(isTabStop(rig.card(), button));
    EXPECT_TRUE(isInTree(rig.card(), button)) << "a screen reader finds it, disabled";
    EXPECT_TRUE(button.isGlyphFilled()) << "the project holds snapshots, loaded or not";
    rig.waitForPlugin();
    rig.tick();
    EXPECT_TRUE(button.isEnabled());
    EXPECT_TRUE(button.getTooltip().contains(synth::ui::actiontext::kSnapshotsTip));
    EXPECT_TRUE(isTabStop(rig.card(), button));
    rig.openPanel();
    EXPECT_TRUE(rig.feature().isOpen());
}

// ---- the knobs ----

TEST(HostedSnapshotsKnobs, GlideToWhereTheRingPutsThemAndEveryKindFollows) {
    HostedCardRig rig(patch(false, snapshotsJson(), 0.0f));
    rig.openPanel();
    rig.playFor(30);
    auto& cutoff = rig.knob("cutoff");
    auto& drive = rig.knob("legacy:3");
    auto& mode = rig.widget<juce::ComboBox>("hostedChoice:mode");
    EXPECT_NEAR(cutoff.getValue(), 0.125, 1.0e-3);
    EXPECT_NEAR(drive.getValue(), 0.25, 1.0e-3);
    EXPECT_EQ(mode.getSelectedItemIndex(), 0);
    auto& map = rig.panel().map();
    map.onGestureStart(synth::ui::MorphMap::Gesture::Cursor);
    map.onCursorMoved(1.0f, 0.5f);
    EXPECT_LT(cutoff.getValue(), 0.6) << "the knob jumped";
    map.onGestureEnd(synth::ui::MorphMap::Gesture::Cursor);
    rig.playFor(400);
    EXPECT_NEAR(cutoff.getValue(), 0.875, 2.0e-3);
    EXPECT_NEAR(drive.getValue(), 0.75, 2.0e-3);
    EXPECT_EQ(mode.getSelectedItemIndex(), 2);
    EXPECT_NEAR(rig.live(kCutoff), 0.875, 2.0e-3) << "and so does the plugin";
}

TEST(HostedSnapshotsKnobs, ATurnEditsTheNearestSnapshotInOneUndoStep) {
    HostedCardRig rig(patch(false, snapshotsJson(), 0.1f));
    rig.openPanel();
    rig.playFor(30);
    const float dark = rig.stored(0, "cutoff"), bright = rig.stored(1, "cutoff");
    rig.turnKnob(rig.knob("cutoff"), -60, [&] { rig.tick(); });
    const float turned = rig.stored(0, "cutoff");
    EXPECT_GT(turned, dark + 0.05f);
    EXPECT_EQ(rig.stored(1, "cutoff"), bright);
    ASSERT_TRUE(rig.undo.undo());
    rig.playFor(30);
    EXPECT_NEAR(rig.stored(0, "cutoff"), dark, 1.0e-6f);
    EXPECT_FALSE(rig.undo.canUndo()) << "the turn made more than one step";
    EXPECT_TRUE(rig.feature().isOpen());
    ASSERT_TRUE(rig.undo.redo());
    rig.playFor(30);
    EXPECT_NEAR(rig.stored(0, "cutoff"), turned, 1.0e-6f);
}

TEST(HostedSnapshotsKnobs, AReleasedOneWaitsAndThenEasesBackToTheBlend) {
    HostedCardRig rig(patch(false, snapshotsJson(), 0.5f));
    synth::SnapshotBlend::setHandWaitSeconds(0.25);
    rig.playFor(60);
    rig.snapshots().setSelected(0);
    auto& knob = rig.knob("cutoff");
    double held = 0.0;
    rig.turnKnob(knob, -60, [&] {
        rig.playFor(40);
        held = knob.getValue();
    });
    const double target = *rig.hosted().restingValue("cutoff");
    ASSERT_GT(std::abs(held - target), 0.05);
    rig.playFor(80);
    EXPECT_NEAR(knob.getValue(), held, 1.0e-3) << "inside the wait";
    rig.playFor(1500);
    EXPECT_NEAR(knob.getValue(), target, 2.0e-3);
}

// The live value passes through every choice while the ring moves: one that happens to be the user's pick is no reason
// to drop the pick.
TEST(HostedSnapshotsKnobs, AChoiceTheSoundIsAtAlreadyIsStillAnEdit) {
    HostedCardRig rig(patch(false, snapshotsJson(), 0.0f));
    rig.playFor(30);
    auto& mode = rig.widget<juce::ComboBox>("hostedChoice:mode");
    ASSERT_EQ(mode.getSelectedItemIndex(), 0);
    rig.param(kMode).setValue(0.5f);
    mode.setSelectedItemIndex(1, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(rig.stored(0, "mode"), 0.5f);
}

TEST(HostedSnapshotsKnobs, ATurnInThePluginsWindowShowsOnTheCardAndEasesBack) {
    HostedCardRig rig(patch(false, snapshotsJson(), 0.5f));
    synth::SnapshotBlend::setHandWaitSeconds(0.25);
    rig.playFor(60);
    rig.snapshots().setSelected(0);
    rig.turn(kCutoff, 1.0f);
    EXPECT_NEAR(rig.knob("cutoff").getValue(), 1.0, 1.0e-3);
    rig.playFor(1500);
    EXPECT_NEAR(rig.knob("cutoff").getValue(), *rig.hosted().restingValue("cutoff"), 2.0e-3);
}

TEST(HostedSnapshotsKnobs, AnLfoOnSnapXMovesTheirRingsWhileTheyRest) {
    HostedCardRig rig(patch(true));
    rig.playFor(60);
    auto& knob = rig.knob("cutoff");
    const double resting = knob.getValue();
    float low = 1.0f, high = -1.0f;
    for (int i = 0; i < 60; ++i) {
        rig.playFor(12);
        EXPECT_NEAR(knob.getValue(), resting, 1.0e-3);
        const auto rings = ringsOn(rig, "cutoff");
        ASSERT_EQ(rings.size(), 1u);
        EXPECT_NEAR(rig.feature().ringBase(nullptr, knob).value_or(-1.0f), resting, 1.0e-3);
        low = juce::jmin(low, rings[0].modSignalValue);
        high = juce::jmax(high, rings[0].modSignalValue);
    }
    EXPECT_GT(high - low, 0.2f) << "the knob's ring did not follow";
    EXPECT_TRUE(ringsOn(rig, "reso").empty()) << "it is the same in both snapshots";
}

// The knob's own cable and the moving ring add up in one ring, which starts where the knob rests.
TEST(HostedSnapshotsKnobs, AKnobWithACableOfItsOwnHasOneRing) {
    HostedCardRig rig(patch(true));
    const int channel = rig.module().bindModSlot("cutoff");
    ASSERT_GE(channel, 0);
    auto& graph = rig.engine.getGraph();
    synth::AIStateMapper::applyJSONToGraph(
        juce::JSON::parse(R"({"mode": "merge", "nodes": [], "connections": [], "modulations": [{"source": )" +
                          juce::String((int)rig.node(kLfoUuid)->nodeID.uid) + R"(, "sourcePort": 0, "dest": )" +
                          juce::String((int)rig.node()->nodeID.uid) + R"(, "destPort": )" + juce::String(channel) +
                          R"(, "amount": 0.1}]})"),
        graph, false, true);
    rig.editor->updateComponents();
    rig.playFor(200);
    const auto rings = ringsOn(rig, "cutoff");
    ASSERT_EQ(rings.size(), 1u);
    EXPECT_EQ(rings[0].destChannelIndex, channel);
    EXPECT_NEAR(rig.feature().ringBase(nullptr, rig.knob("cutoff")).value_or(-1.0f), 0.5f, 1.0e-3f);
}

// ---- the panel ----

TEST(HostedSnapshotsPanel, SaysThatThePluginPlaysAllNotesTogether) {
    HostedCardRig rig(patch(false));
    rig.openPanel();
    auto& notes = rig.panel().notes();
    EXPECT_TRUE(notes.isVisible());
    EXPECT_TRUE(notes.isBlocked());
}

TEST(HostedSnapshotsPanel, AddRemoveAllAndTheirUndoesKeepItOpenAndExact) {
    HostedCardRig rig(patch(false, snapshotsJson(), 0.0f));
    rig.openPanel();
    rig.playFor(40);
    const auto start = rig.snapshotText();
    const std::pair<const char*, std::function<void()>> edits[] = {
        {"add", [&] { rig.click(rig.panel().addButton()); }},
        {"remove all", [&] { synth::ui::SnapshotPanels::of(*rig.editor)->removeSnapshots(rig.node()->nodeID); }},
    };
    for (const auto& [name, edit] : edits) {
        SCOPED_TRACE(name);
        edit();
        rig.playFor(40);
        const auto after = rig.snapshotText();
        EXPECT_NE(after, start);
        ASSERT_TRUE(rig.undo.undo());
        rig.playFor(40);
        EXPECT_EQ(rig.snapshotText(), start);
        EXPECT_FALSE(rig.undo.canUndo());
        ASSERT_TRUE(rig.undo.redo());
        rig.playFor(40);
        EXPECT_EQ(rig.snapshotText(), after);
        EXPECT_TRUE(rig.feature().isOpen());
        ASSERT_TRUE(rig.undo.undo());
        rig.playFor(40);
    }
    EXPECT_NEAR(rig.knob("cutoff").getValue(), 0.125, 2.0e-3);
}

TEST(HostedSnapshotsPanel, ACopiedPluginCarriesItsOwnSnapshots) {
    for (const bool duplicate : {false, true}) {
        SCOPED_TRACE(duplicate ? "duplicate" : "copy and paste");
        HostedCardRig rig(patch(false));
        rig.openPanel();
        rig.editor->selectModule(rig.node()->nodeID, false);
        if (duplicate)
            rig.editor->duplicateSelection();
        else {
            rig.editor->copySelection();
            rig.editor->pasteClipboard();
        }
        HostedPluginModule* copy = nullptr;
        for (auto* n : rig.engine.getGraph().getNodes())
            if (auto* hosted = dynamic_cast<HostedPluginModule*>(n->getProcessor());
                hosted != nullptr && n != rig.node())
                copy = hosted;
        ASSERT_NE(copy, nullptr);
        ASSERT_TRUE(synth::test::waitUntil([&] { return copy->hasInstance(); }));
        EXPECT_EQ(juce::JSON::toString(copy->getSnapshots()->toVar()), rig.snapshotText());
        rig.turn(kCutoff, 0.6f);
        EXPECT_NE(juce::JSON::toString(copy->getSnapshots()->toVar()), rig.snapshotText());
    }
}

TEST(HostedSnapshotsPanel, GoesWithItsDeletedCardAndUndoBringsTheSnapshotsBack) {
    HostedCardRig rig(patch(false));
    rig.openPanel();
    const auto before = rig.snapshotText();
    rig.editor->deleteModule(&rig.card());
    rig.editor->updateComponents();
    EXPECT_EQ(synth::ui::SnapshotPanels::of(*rig.editor)->openCard(), nullptr);
    ASSERT_TRUE(rig.undo.undo());
    rig.editor->updateComponents();
    ASSERT_NE(rig.cardOrNull(), nullptr);
    rig.waitForPlugin();
    rig.playFor(40);
    EXPECT_EQ(rig.snapshotText(), before);
    EXPECT_NEAR(rig.knob("cutoff").getValue(), 0.5, 2.0e-3);
}

// With an LFO on the ring, so a knob or ring of the old card would be written after it is gone.
TEST(HostedSnapshotsPanel, StaysOpenWhileThePluginSleepsAndWakes) {
    HostedCardRig rig(patch(true));
    rig.openPanel();
    rig.playFor(100);
    const auto text = rig.snapshotText();
    ASSERT_TRUE(rig.module().suspendForSleep());
    rig.playFor(100);
    EXPECT_TRUE(rig.feature().isOpen());
    EXPECT_TRUE(rig.feature().button().isEnabled()) << "an open panel's button closes it";
    EXPECT_FALSE(rig.panel().addButton().isEnabled());
    EXPECT_TRUE(rig.panel().addButton().getTooltip().contains(synth::ui::actiontext::kSnapshotsNoPluginTip));
    rig.panel().map().onAddAt(0.5f, 0.1f);
    EXPECT_EQ(rig.snapshotText(), text) << "nothing to save while it sleeps";
    rig.module().resumeAfterSleep(rig.backend);
    rig.waitForPlugin();
    EXPECT_NEAR(rig.knob("cutoff").getValue(), 0.5, 2.0e-3) << "the new knobs show the blend at once";
    rig.playFor(100);
    EXPECT_NEAR(rig.knob("cutoff").getValue(), 0.5, 2.0e-3);
    EXPECT_TRUE(rig.panel().addButton().isEnabled());
    EXPECT_EQ(rig.snapshotText(), text);
    EXPECT_EQ(ringsOn(rig, "cutoff").size(), 1u);
}

TEST(HostedSnapshotsPanel, ClosedWithoutAPluginItGivesTheKeysToTheCard) {
    HostedCardRig rig(patch(false));
    rig.card().setRecordFocusForTest(true);
    rig.openPanel();
    rig.module().unloadPlugin();
    rig.tick();
    ASSERT_TRUE(rig.feature().isOpen());
    rig.panel().keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    EXPECT_FALSE(rig.feature().isOpen());
    EXPECT_FALSE(rig.feature().button().isEnabled());
    EXPECT_EQ(rig.card().getRecordedFocusForTest(), &rig.card());
}

// ---- what the ring leaves alone ----

TEST(HostedSnapshotsPanel, SaysHowManySettingsTheRingLeavesAlone) {
    HostedCardRig rig(patch(false, {}), manySpecs(HostedSnapshots::kMaxDriven + 7));
    rig.openPanel();
    saveTwo(rig);
    auto& panel = rig.panel();
    EXPECT_EQ(panel.leftOutText(), "7 settings do not move with the ring");
    auto& line = panel.leftOutLabel();
    EXPECT_TRUE(line.getTooltip().contains("512"));
    EXPECT_GE(line.getY(), panel.knob(0).getBottom());
    EXPECT_LE(line.getBottom(), panel.notes().getY());
    const auto body = panel.getLocalBounds().reduced(SnapshotsPanel::kMargin);
    EXPECT_EQ(body.getHeight(), panel.bodyHeight());
    EXPECT_TRUE(body.contains(line.getBounds()));
    EXPECT_LE(panel.notes().getBottom(), body.getBottom());
    panel.map().onDeleteDot(1);
    rig.tick();
    EXPECT_EQ(panel.leftOutText(), "") << "one snapshot moves nothing";
}

TEST(HostedSnapshotsPanel, HasNoSuchLineWhenEverySettingMoves) {
    HostedCardRig rig(patch(false));
    rig.openPanel();
    EXPECT_EQ(rig.panel().leftOutText(), "");
}

TEST(HostedSnapshotsPanel, TheLineFitsWithFourDigits) {
    HostedCardRig rig(patch(false, {}), manySpecs(HostedSnapshots::kMaxDriven + 2222));
    rig.openPanel();
    saveTwo(rig);
    auto& line = rig.panel().leftOutLabel();
    ASSERT_EQ(line.getText(), "2222 settings do not move with the ring");
    EXPECT_LE(juce::GlyphArrangement::getStringWidth(line.getFont(), line.getText()),
              (float)line.getBorderSize().subtractedFrom(line.getLocalBounds()).getWidth());
}

TEST(HostedSnapshotsPanel, TheLineGrowsInAndShrinksOut) {
    HostedCardRig rig(patch(false, {}), manySpecs(HostedSnapshots::kMaxDriven + 1));
    rig.openPanel();
    rig.click(rig.panel().addButton());
    for (auto* p : rig.plugin().getParameters())
        p->setValueNotifyingHost(0.75f);
    rig.playFor(80);
    FadeVisibility::setAnimateOffScreenForTest(true);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
    auto& panel = rig.panel();
    auto& line = panel.leftOutLabel();
    rig.click(panel.addButton());
    EXPECT_EQ(panel.leftOutText(), "1 setting does not move with the ring");
    int last = line.getHeight();
    EXPECT_LE(last, 2) << "it popped in";
    for (const float t : {0.3f, 0.6f, 1.0f}) {
        FadeVisibility::stepAllForTest(t);
        EXPECT_GT(line.getHeight(), last);
        EXPECT_LE(line.getBottom(), panel.notes().getY());
        last = line.getHeight();
    }
    EXPECT_EQ(last, SnapshotsPanel::kLeftOutHeight);
    panel.map().onDeleteDot(1); // one snapshot moves nothing
    rig.tick();
    EXPECT_EQ(line.getHeight(), last) << "it popped out";
    EXPECT_TRUE(line.getText().startsWith("1 setting")) << "it keeps its words on the way out";
    FadeVisibility::stepAllForTest(0.5f);
    EXPECT_LT(line.getHeight(), last);
    EXPECT_GT(line.getHeight(), 0);
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(line.getHeight(), 0);
    FadeVisibility::setAnimateOffScreenForTest(false);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
}

// ---- "Keep out of snapshots" in the knobs' menus ----

TEST(KeepOutMenu, APluginsKnobHasIt) {
    hosted_snapshot_test::HostedCardRig rig(
        hosted_snapshot_test::patch(false, hosted_snapshot_test::snapshotsJson(), 0.0f));
    rig.playFor(60);
    auto* cutoff = rig.plugin().getParameters()[0];
    const float still = cutoff->getValue();
    EXPECT_FALSE(pick(menuOf(rig.card(), rig.knob("cutoff"))));
    EXPECT_EQ(rig.snapshots().keptOut(), juce::StringArray{"cutoff"});
    findParameterByID(&rig.module(), "snapX")->setValueNotifyingHost(1.0f);
    rig.playFor(80);
    EXPECT_NEAR(cutoff->getValue(), still, 1e-3f);
    EXPECT_TRUE(pick(menuOf(rig.card(), rig.knob("cutoff"))));
    rig.playFor(80);
    EXPECT_GT(cutoff->getValue(), still + 0.1f);
}
