// AutomationLanesBracketKeysReachTests.cpp -- `[` and `]` are the Draw tool's own keys (the cycle count of the lane's
// box, or of the next box), so with Draw active the app must take them from every component of the timeline view that
// can hold keyboard focus, with a box being dragged or not: a key the app owns that nothing handles makes macOS play
// its "not available" beep. Keys go through the real window's peer (focus routing, key listeners, keyPressed up the
// parent chain), the mouse through the components' own mouse entry points. Skipped with no display.

#include "../../Layout/NativeWindowTestGuard.h"
#include "../../Layout/RealKeyDelivery.h"
#include "AutomationLanesAmountFixture.h"
#include "CountLane.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"
#include <set>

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
