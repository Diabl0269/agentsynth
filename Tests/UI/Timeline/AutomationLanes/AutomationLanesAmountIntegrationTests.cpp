// AutomationLanesAmountIntegrationTests.cpp -- what an amount lane does around the band: it is not a lane row
// while its routing exists (and is one again, orphaned, when the cable goes), Remove modulator and Move to track
// take it along in one undo step, a saved project reopens with it, and a project saved with the retired LFO
// sections is migrated to amount lanes once, on load. It also holds the bracket-key sweep (below): the Draw tool's
// [ and ] are taken from every focus owner of the timeline view.

#include "../../../TestWait.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../Layout/RealKeyDelivery.h"
#include "AutomationLanesAmountFixture.h"
#include "CountLane.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorSections.h"
#include <set>

using namespace amount_test;

namespace {
juce::String foldTitle(AmountScene& s) {
    s.panel().setTrackAutomationExpanded(s.track, false);
    const auto title = s.panel().getTrackHeaderAt(0)->getFoldArrow().getTitle();
    s.panel().setTrackAutomationExpanded(s.track, true);
    return title;
}

struct Pt {
    double beat;
    double value;
    int curve;
    bool operator==(const Pt& o) const {
        return beat == o.beat && std::abs(value - o.value) < 1.0e-6 && curve == o.curve;
    }
};
std::vector<Pt> pointsOf(const synth::AutomationLane* lane) {
    std::vector<Pt> out;
    if (lane != nullptr)
        for (const auto& p : lane->points)
            out.push_back({p.beat, p.value, p.curve});
    return out;
}
std::ostream& operator<<(std::ostream& os, const Pt& p) { return os << "(" << p.beat << ", " << p.value << ")"; }

juce::File scratchBundle(const juce::String& name) {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("agentsynth-" + name + "-" + juce::Uuid().toString());
    dir.createDirectory();
    return dir.getChildFile("Project.agsproj");
}
} // namespace

TEST_F(TimelinePanelIntegrationTest, TheAmountLaneIsNotALaneRowWhileItsRoutingExists) {
    AmountScene s;
    const int extraBefore = s.panel().getClipLaneArea().getRowLayout().trackExtraHeight(0);
    const auto titleBefore = foldTitle(s);
    EXPECT_TRUE(titleBefore.contains("(1 lane)"));

    s.doubleClick({s.x(16.0), s.yFor(0.25)});

    const auto* amount = s.amountLane();
    ASSERT_NE(amount, nullptr);
    EXPECT_EQ(s.panel().laneHeaderForTest(amount->id), nullptr) << "no header";
    EXPECT_EQ(s.panel().laneEditorForTest(amount->id), nullptr) << "no curve editor of its own";
    EXPECT_TRUE(s.panel().laneRowBoundsForTest(amount->id).isEmpty());
    EXPECT_EQ(s.panel().getClipLaneArea().getRowLayout().trackExtraHeight(0), extraBefore) << "no extra row height";
    EXPECT_EQ(foldTitle(s), titleBefore) << "the fold arrow still counts one lane";
    EXPECT_NE(s.panel().laneHeaderForTest(s.lane), nullptr) << "the lane it modulates is untouched";
}

// What deleting the cable (or the LFO) on the canvas does: the Attenuverter goes, so the amount lane's node no
// longer resolves. Like any lane whose node is gone it is kept, orphaned, never deleted, and with no routing to
// draw it as a band it shows as an ordinary lane row; an undo of the canvas delete hides it again.
TEST_F(TimelinePanelIntegrationTest, TheAmountLaneIsAnOrphanedLaneRowWhenTheCableIsDeletedByHand) {
    AmountScene s;
    s.doubleClick({s.x(16.0), s.yFor(0.25)});
    const auto amountId = s.amountLane()->id;
    ASSERT_EQ(s.panel().laneHeaderForTest(amountId), nullptr);

    auto* atten = s.byUuid(s.attenUuid);
    ASSERT_NE(atten, nullptr);
    s.mc.getAudioEngine().removeModRouting(atten->nodeID);
    s.mc.getGraphEditor().updateComponents();
    s.panel().refreshModulators();

    EXPECT_EQ(s.row(), nullptr);
    ASSERT_NE(s.amountLane(), nullptr) << "nothing is lost";
    EXPECT_NE(s.panel().laneHeaderForTest(amountId), nullptr) << "an ordinary lane row again";
    EXPECT_TRUE(foldTitle(s).contains("(2 lanes)"));
}

TEST_F(TimelinePanelIntegrationTest, RemoveModulatorAlsoRemovesTheAmountLaneInOneUndoStep) {
    AmountScene s;
    s.doubleClick({s.x(16.0), s.yFor(0.25)});
    const auto expected = pointsOf(s.amountLane());
    ASSERT_FALSE(expected.empty());

    s.row()->applyMenuChoice(synth::ui::ModulatorRow::kRemoveMenuId);

    EXPECT_TRUE(s.nodesOf<LFOModule>().empty());
    EXPECT_EQ(s.amountLane(), nullptr);
    EXPECT_EQ(s.doc().getTracks().front().lanes.size(), 1u) << "only the cutoff lane is left";

    ASSERT_TRUE(s.undo().undo());
    ASSERT_EQ(s.nodesOf<LFOModule>().size(), 1u);
    EXPECT_EQ(pointsOf(s.amountLane()), expected) << "the LFO, its cable and its amount lane come back together";
    EXPECT_NE(s.row(), nullptr);
    ASSERT_TRUE(s.undo().redo());
    EXPECT_TRUE(s.nodesOf<LFOModule>().empty()) << "and redo removes both again";
    EXPECT_EQ(s.amountLane(), nullptr);
}

// The amount lane belongs to the routing, not to the LFO: it goes with its cable even when the LFO stays.
TEST_F(TimelinePanelIntegrationTest, RemoveModulatorTakesTheAmountLaneEvenWhenTheLfoStillDrivesAnotherJack) {
    AmountScene s;
    s.doubleClick({s.x(16.0), s.yFor(0.25)});
    auto* lfo = s.nodesOf<LFOModule>().front();
    auto other = addNodeWithUuid(s.mc, "Filter");
    auto* otherFilter = dynamic_cast<ModuleBase*>(other->getProcessor());
    const int otherRaw = s.mc.getGraphEditor().modulationChannelFor(other->nodeID, "resonance");
    ASSERT_GE(otherRaw, 0);
    s.mc.getGraphEditor().connectPorts(lfo->nodeID, 0, other->nodeID,
                                       otherFilter->mapInputChannel(otherRaw).visibleJackIndex, false, false);
    s.mc.getGraphEditor().updateComponents();

    s.row()->applyMenuChoice(synth::ui::ModulatorRow::kRemoveMenuId);

    EXPECT_EQ(s.nodesOf<LFOModule>().size(), 1u);
    EXPECT_EQ(s.amountLane(), nullptr);
    ASSERT_TRUE(s.undo().undo());
    EXPECT_NE(s.amountLane(), nullptr);
}

TEST_F(TimelinePanelIntegrationTest, MovingTheLaneToAnotherTrackMovesItsAmountLaneWithIt) {
    AmountScene s;
    s.mc.simulateAddMidiTrackClick();
    ASSERT_EQ(s.doc().getTracks().size(), 2u);
    const auto second = s.doc().getTracks().back().id;
    s.doubleClick({s.x(16.0), s.yFor(0.25)});
    ASSERT_EQ(s.doc().getTrackForLane(s.amountLane()->id)->id, s.track);
    const auto expected = pointsOf(s.amountLane());

    auto* header = s.panel().laneHeaderForTest(s.lane);
    ASSERT_NE(header, nullptr);
    header->buildMenu(); // captures the move targets, as the menu does
    header->applyMenuChoice(synth::ui::AutomationLaneHeaderComponent::kMoveToTrackMenuIdBase);

    EXPECT_EQ(s.doc().getTrackForLane(s.lane)->id, second);
    ASSERT_NE(s.amountLane(), nullptr);
    EXPECT_EQ(s.doc().getTrackForLane(s.amountLane()->id)->id, second) << "the amount lane travels with its lane";
    EXPECT_EQ(pointsOf(s.amountLane()), expected);

    s.panel().setTrackAutomationExpanded(second, true);
    EXPECT_EQ(s.panel().laneHeaderForTest(s.amountLane()->id), nullptr) << "still shown as the modulator's band";
    ASSERT_NE(s.band(), nullptr);
    EXPECT_EQ(s.band()->amountLane(), s.amountLane());

    ASSERT_TRUE(s.undo().undo());
    EXPECT_EQ(s.doc().getTrackForLane(s.lane)->id, s.track);
    EXPECT_EQ(s.doc().getTrackForLane(s.amountLane()->id)->id, s.track) << "one undo puts both back";
}

TEST_F(TimelinePanelIntegrationTest, ASavedProjectReopensWithItsAmountLane) {
    const auto bundle = scratchBundle("amount-load");
    {
        AmountScene s;
        s.doubleClick({s.x(16.0), s.yFor(-0.5)});
        const auto expected = pointsOf(s.amountLane());
        ASSERT_TRUE(s.mc.saveProjectForTest(bundle));
        ASSERT_TRUE(s.mc.openProjectForTest(bundle));

        const auto* cutoff = s.doc().getLaneForParam(s.targetUuid, "cutoff");
        ASSERT_NE(cutoff, nullptr);
        s.panel().setTrackAutomationExpanded(s.doc().getTrackForLane(cutoff->id)->id, true);
        const auto* amount = synth::ui::amountLaneFor(s.doc(), s.attenUuid);
        ASSERT_NE(amount, nullptr);
        EXPECT_EQ(pointsOf(amount), expected);
        auto* band = s.panel().modulatorBandForTest(cutoff->id, 0);
        ASSERT_NE(band, nullptr);
        EXPECT_EQ(band->amountLane(), amount);
        EXPECT_EQ(s.panel().laneHeaderForTest(amount->id), nullptr) << "and is still the band, not a lane row";
    }
    bundle.getParentDirectory().deleteRecursively();
}

// A project saved before amount lanes: the LFO (inside a macro, with its Filter) had sections, i.e. a `level`
// lane of Hold 0/1 blocks. Opening it migrates that once: the routing's amount lane holds the routing's amount
// inside the old blocks and 0 outside, the level lane is gone, the LFO's level is 1, and nothing on the canvas
// moved.
TEST_F(TimelinePanelIntegrationTest, AProjectSavedWithLfoSectionsInsideAMacroOpensWithAnAmountLaneInstead) {
    const auto bundle = scratchBundle("sections-migration");
    {
        Scene s;
        synth::Macro macro;
        macro.name = "Tone";
        macro.collapsed = false;
        macro.bounds = {300, 300, 400, 300};
        macro.members.push_back(s.targetUuid);
        s.mc.getGraphEditor().getMacros().add(macro);
        s.mc.getGraphEditor().updateComponents();
        s.addLfoFromLaneMenu();
        const auto lfoUuid = s.nodesOf<LFOModule>().front()->properties["uuid"].toString();
        ASSERT_NE(s.mc.getGraphEditor().getMacros().findByMember(lfoUuid), nullptr) << "the LFO is in the macro";
        const auto attenUuid = s.row()->getInfo().attenuverterUuid;
        auto* amountParam = findParameterByID(s.byUuid(attenUuid)->getProcessor(), "amount");
        amountParam->setValueNotifyingHost(amountParam->convertTo0to1(0.6f));

        // The sections lane exactly as the retired band wrote it: bars 9-16 and 25 onward.
        const auto level = s.doc().addLane(s.track, lfoUuid, "level", {0.0f, 1.0f, 1.0f});
        ASSERT_TRUE(s.doc().editBreakpoints(
            level, {},
            {{0.0, 0.0, 0.0f, kHold}, {32.0, 1.0, 0.0f, kHold}, {64.0, 0.0, 0.0f, kHold}, {96.0, 1.0, 0.0f, kHold}}));
        auto* lfoLevel = findParameterByID(s.byUuid(lfoUuid)->getProcessor(), "level");
        lfoLevel->setValueNotifyingHost(lfoLevel->convertTo0to1(0.8f));
        ASSERT_TRUE(s.mc.saveProjectForTest(bundle));

        std::map<juce::String, juce::Point<int>> positions;
        for (auto* node : s.graph().getNodes())
            positions[node->properties["uuid"].toString()] = {(int)node->properties["x"], (int)node->properties["y"]};
        const auto macroBounds = s.mc.getGraphEditor().getMacros().findByMember(lfoUuid)->bounds;

        ASSERT_TRUE(s.mc.openProjectForTest(bundle));

        EXPECT_EQ(synth::ui::sectionsLaneFor(s.doc(), lfoUuid), nullptr) << "the level lane is gone";
        const auto* amount = synth::ui::amountLaneFor(s.doc(), attenUuid);
        ASSERT_NE(amount, nullptr) << "the routing has an amount lane";
        EXPECT_EQ(pointsOf(amount),
                  (std::vector<Pt>{{0.0, 0.0, kHold}, {32.0, 0.6, kHold}, {64.0, 0.0, kHold}, {96.0, 0.6, kHold}}));
        EXPECT_EQ(s.doc().getTrackForLane(amount->id)->id,
                  s.doc().getTrackForLane(s.doc().getLaneForParam(s.targetUuid, "cutoff")->id)->id);
        EXPECT_FLOAT_EQ(s.parameter(lfoUuid, "level"), 1.0f) << "the LFO is no longer silenced on its own";
        EXPECT_NEAR(s.parameter(attenUuid, "amount"), 0.6f, 1.0e-5f) << "the knob keeps its value";

        for (auto* node : s.graph().getNodes()) {
            const auto uuid = node->properties["uuid"].toString();
            if (positions.count(uuid) > 0)
                EXPECT_EQ(juce::Point<int>((int)node->properties["x"], (int)node->properties["y"]), positions[uuid])
                    << node->getProcessor()->getName() << " moved";
        }
        const auto* reopened = s.mc.getGraphEditor().getMacros().findByMember(lfoUuid);
        ASSERT_NE(reopened, nullptr);
        EXPECT_EQ(reopened->bounds, macroBounds);

        // The migrated lane is the band, and the document opens clean: the migration was not an edit.
        const auto* cutoff = s.doc().getLaneForParam(s.targetUuid, "cutoff");
        s.panel().setTrackAutomationExpanded(s.doc().getTrackForLane(cutoff->id)->id, true);
        EXPECT_EQ(s.panel().laneHeaderForTest(amount->id), nullptr);
        synth::test::flushMessageQueue(); // the undo broadcast is async
        EXPECT_FALSE(s.mc.isProjectDirty());
    }
    bundle.getParentDirectory().deleteRecursively();
}

// `[` and `]` are the Draw tool's own keys (the cycle count of the lane's
// box, or of the next box), so with Draw active the app must take them from every component of the timeline view that
// can hold keyboard focus, with a box being dragged or not: a key the app owns that nothing handles makes macOS play
// its "not available" beep. Keys go through the real window's peer (focus routing, key listeners, keyPressed up the
// parent chain), the mouse through the components' own mouse entry points. Skipped with no display.

using namespace modulator_test;
using namespace automation_lanes_test;
using synth::ui::AutomationLaneEditor;
using synth::ui::DrawShape;
using synth::ui::EditTool;
namespace real_keys = synth::test::real_keys;

namespace {

bool noWindows() {
    return juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr || nativeWindowsAbortHere();
}

void putOnDesktop(MainComponent& mc) {
    mc.addToDesktop(juce::ComponentPeer::windowHasTitleBar);
    mc.setVisible(true);
    mc.resized();
}

// Every component under `root` that takes keyboard focus and is on screen, found by walking the real tree.
void collectFocusOwners(juce::Component& root, std::vector<juce::Component*>& out) {
    for (auto* child : root.getChildren()) {
        if (child->isShowing() && child->isEnabled() && child->getWantsKeyboardFocus())
            out.push_back(child);
        collectFocusOwners(*child, out);
    }
}

std::vector<juce::Component*> focusOwnersOf(juce::Component& panel) {
    std::vector<juce::Component*> owners;
    if (panel.getWantsKeyboardFocus())
        owners.push_back(&panel);
    collectFocusOwners(panel, owners);
    return owners;
}

juce::String describe(const juce::Component& c) {
    juce::String text = c.getComponentID().isNotEmpty() ? c.getComponentID() : juce::String(typeid(c).name());
    return text + " (" + juce::String(typeid(c).name()) + ")";
}

// A Draw box from beat 0 to `beats` on `editor`, still held. Returns the gesture's chip.
void pressBox(AutomationLaneEditor& editor, synth::ui::TimelinePanelComponent& panel, double beats) {
    const juce::Point<float> from{(float)panel.getViewState().beatToX(0.0), (float)editor.valueToY(0.8)};
    const juce::Point<float> to{(float)panel.getViewState().beatToX(beats), (float)editor.valueToY(0.2)};
    editor.mouseDown(makeClickEvent(editor, from, leftButton()));
    editor.mouseDrag(makeDragEvent(editor, to, from, leftButton()));
}

void releaseBox(AutomationLaneEditor& editor, synth::ui::TimelinePanelComponent& panel, double beats) {
    const juce::Point<float> from{(float)panel.getViewState().beatToX(0.0), (float)editor.valueToY(0.8)};
    const juce::Point<float> to{(float)panel.getViewState().beatToX(beats), (float)editor.valueToY(0.2)};
    editor.mouseUp(makeDragEvent(editor, to, from, leftButton()));
}

// Both brackets from `owner`, with a box live on `editor` or not. Records what was not taken (or did not step).
void sweepOwner(juce::Component& owner, AutomationLaneEditor& editor, synth::ui::TimelinePanelComponent& panel,
                bool live, const juce::String& where, std::set<std::string>& failures) {
    for (const auto& key : {kOpen, kClose}) {
        if (live)
            pressBox(editor, panel, 4.0);
        if (!real_keys::takeFocus(owner)) {
            if (live)
                releaseBox(editor, panel, 4.0);
            continue; // JUCE would not give this component focus: nothing can press a key there
        }
        // A sibling lane's editor holding the keyboard steps its own lane's count, as it should: only it answers.
        const bool isOtherLaneEditor = dynamic_cast<AutomationLaneEditor*>(&owner) != nullptr && &owner != &editor;
        const auto before = editor.getShapeGesture().getChipText();
        const auto delivery = real_keys::deliver(owner, key);
        const auto label = (where + " / " + describe(owner) + (live ? " / box live" : " / no box") + " / " +
                            (key == kOpen ? "[" : "]"))
                               .toStdString();
        if (!delivery.handled)
            failures.insert(label + ": not consumed");
        else if (live && !isOtherLaneEditor && editor.getShapeGesture().getChipText() == before)
            failures.insert(label + ": consumed but the cycle count did not change");
        if (live)
            releaseBox(editor, panel, 4.0);
    }
}

} // namespace

TEST_F(TimelinePanelIntegrationTest, EveryAdvertisedToolKeyIsConsumedFromEveryFocusOwner) {
    if (noWindows())
        GTEST_SKIP() << "needs a display";
    Scene s;
    putOnDesktop(s.mc);
    auto& panel = s.panel();
    panel.getViewState().snapEnabled = false;
    panel.getViewState().pixelsPerBeat = 40.0;
    panel.getViewState().firstVisibleBeat = 0.0;
    panel.setActiveTool(EditTool::Draw);
    panel.setDrawShape(DrawShape::Sine);
    auto* editor = panel.laneEditorForTest(s.lane);
    ASSERT_NE(editor, nullptr);

    const auto owners = focusOwnersOf(panel);
    ASSERT_GT(owners.size(), 2u) << "the lane editor, the lane header and the track header at least";
    std::set<std::string> failures;
    for (auto* owner : owners)
        for (const bool live : {false, true})
            sweepOwner(*owner, *editor, panel, live, "Cutoff lane", failures);
    for (const auto& failure : failures)
        ADD_FAILURE() << failure;
}

// The pen reached through the right-click flyout (Select first), a lane made after Draw was chosen, and the same
// keys with Snap on (the key says why instead of changing the count, but is still taken).
TEST_F(TimelinePanelIntegrationTest, TheBracketKeysAreTakenWhateverWayDrawWasChosenAndWhenTheShapeCannotStep) {
    if (noWindows())
        GTEST_SKIP() << "needs a display";
    Scene s;
    putOnDesktop(s.mc);
    auto& panel = s.panel();
    panel.getViewState().snapEnabled = false;
    panel.getViewState().pixelsPerBeat = 40.0;
    panel.setActiveTool(EditTool::Select);

    std::unique_ptr<synth::ui::DrawShapeFlyout> flyout;
    synth::ui::test_hooks::drawShapeFlyoutHookForTest() = [&](auto f) { flyout = std::move(f); };
    panel.openShapeFlyout();
    synth::ui::test_hooks::drawShapeFlyoutHookForTest() = nullptr;
    ASSERT_NE(flyout, nullptr);
    flyout->pick(DrawShape::Sine);
    flyout.reset();
    ASSERT_EQ(panel.getActiveTool(), EditTool::Draw) << "a shape picked from the flyout makes Draw the tool";

    auto* first = panel.laneEditorForTest(s.lane);
    ASSERT_NE(first, nullptr);
    std::set<std::string> failures;
    for (auto* owner : focusOwnersOf(panel))
        for (const bool live : {false, true})
            sweepOwner(*owner, *first, panel, live, "flyout-picked Draw", failures);

    // A lane added after Draw was chosen.
    const auto later = s.doc().addLane(s.track, s.targetUuid, "resonance", {0.0f, 1.0f, 0.5f});
    panel.setTrackAutomationExpanded(s.track, false);
    panel.setTrackAutomationExpanded(s.track, true);
    auto* second = panel.laneEditorForTest(later);
    ASSERT_NE(second, nullptr);
    for (auto* owner : focusOwnersOf(panel))
        for (const bool live : {false, true})
            sweepOwner(*owner, *second, panel, live, "lane added after Draw", failures);

    // A shape with no cycles: the key is still the app's, never left to beep.
    panel.setDrawShape(DrawShape::Free);
    for (auto* owner : focusOwnersOf(panel)) {
        if (!real_keys::takeFocus(*owner))
            continue;
        for (const auto& key : {kOpen, kClose})
            if (!real_keys::deliver(*owner, key).handled)
                failures.insert(("Free pen / " + describe(*owner) + " / not consumed").toStdString());
    }
    for (const auto& failure : failures)
        ADD_FAILURE() << failure;
}

TEST_F(TimelinePanelIntegrationTest, TheBracketKeysStepTheCycleCountOfAModulatorBandsBoxToo) {
    if (noWindows())
        GTEST_SKIP() << "needs a display";
    amount_test::AmountScene s(EditTool::Draw);
    putOnDesktop(s.mc);
    auto& panel = s.panel();
    panel.getViewState().snapEnabled = false;
    panel.setDrawShape(DrawShape::Sine);
    auto* band = s.band();
    ASSERT_NE(band, nullptr);
    ASSERT_NE(band->getEditor(), nullptr);
    auto& editor = *band->getEditor();
    std::set<std::string> failures;
    std::vector<juce::Component*> owners = focusOwnersOf(panel);
    for (auto* owner : owners)
        for (const bool live : {false, true})
            sweepOwner(*owner, editor, panel, live, "modulator band", failures);
    for (const auto& failure : failures)
        ADD_FAILURE() << failure;
}
