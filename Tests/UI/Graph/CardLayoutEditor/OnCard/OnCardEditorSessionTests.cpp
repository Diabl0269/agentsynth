// OnCardEditorSessionTests.cpp -- how an on-card editing session ends: Done keeps the result (every change
// was already its own undo step), Cancel and Esc put the layout back as it opened as one more undo step.
// And the edit bar's tab (OnCardEditTab.*): it stands on the card's top edge, slides out from behind it and back on
// every way of closing (a fade under Reduce Motion, nothing under Animations Off), is the first Tab stop, lets clicks
// through beside it, is shown by a pan when the card is at the top of the view, and the mini map gives way to it.
// Bug kinds: motion-over-time, click-area-mismatch, layout-overlap.

#include "../../../../TestWait.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "OnCardEditBarTitleCheck.h"
#include "OnCardTestHelpers.h"
#include "Project/ViewDoc.h"
#include "UI/Graph/CardBody/CardLayoutOverride.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardEditorOwner.h"
#include "UI/Graph/CardOutline.h"

using namespace oncard_test;

namespace {

constexpr int kCommand = juce::ModifierKeys::commandModifier;

void drop(CardLayoutOnCardEditor& editor, const juce::String& key, juce::Point<int> by) {
    Pointer pointer(editor, key);
    pointer.moveBy(by, kCommand);
    pointer.release();
}

juce::String overrideJson(OnCardRig& rig, NodeID id) {
    return juce::JSON::toString(synth::getCardLayoutOverride(rig.canvas.engine.getGraph(), id));
}

} // namespace

TEST(OnCardEditorSession, DoneKeepsEveryDropAndEachWasItsOwnUndoStep) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    const auto start = widgetOf(*rig.card(id), "outputLevel")->getPosition();
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);

    drop(*editor, "outputLevel", {40, 0});
    drop(*editor, "pan", {0, 30});
    ASSERT_TRUE(rig.canvas.undo.canUndo()) << "each drop was recorded as it was made";
    const int serial = rig.canvas.undo.getEditSerial();

    editor->getEditBarForTest().getDoneButton().onClick();
    EXPECT_TRUE(editor->isClosed());
    EXPECT_EQ(widgetOf(*rig.card(id), "outputLevel")->getX(), start.x + 40) << "Done keeps the layout";

    EXPECT_EQ(rig.canvas.undo.getEditSerial(), serial) << "closing records nothing of its own";

    EXPECT_TRUE(rig.canvas.undo.undo());
    EXPECT_EQ(widgetOf(*rig.card(id), "outputLevel")->getX(), start.x + 40) << "the first drop is still there";
    ASSERT_TRUE(rig.canvas.undo.canUndo());
    EXPECT_TRUE(rig.canvas.undo.undo());
    EXPECT_FALSE(rig.canvas.undo.canUndo());
    EXPECT_FALSE(rig.storedLayout(id).has_value());
    EXPECT_EQ(widgetOf(*rig.card(id), "outputLevel")->getPosition(), start) << "undo restores the original card";
}

TEST(OnCardEditorSession, CancelPutsTheOpeningLayoutBackAsOneMoreUndoStepThatBringsTheEditsBack) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    const auto start = widgetOf(*rig.card(id), "outputLevel")->getPosition();
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    drop(*editor, "outputLevel", {40, 0});
    ASSERT_TRUE(rig.storedLayout(id).has_value());

    editor->getEditBarForTest().getCancelButton().onClick();
    EXPECT_TRUE(editor->isClosed());
    EXPECT_FALSE(rig.storedLayout(id).has_value()) << "the card had no layout of its own at open";
    EXPECT_EQ(widgetOf(*rig.card(id), "outputLevel")->getPosition(), start);
    ASSERT_TRUE(rig.canvas.undo.canUndo());

    EXPECT_TRUE(rig.canvas.undo.undo());
    EXPECT_TRUE(rig.storedLayout(id).has_value()) << "Cmd+Z after Cancel brings the move back";
    EXPECT_EQ(widgetOf(*rig.card(id), "outputLevel")->getPosition(), start + juce::Point<int>(40, 0));
}

TEST(OnCardEditorSession, CancelRestoresAnExistingOverrideExactly) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    synth::setCardLayoutOverride(rig.canvas.engine.getGraph(), nullptr, id,
                                 cardbody_test::automaticLayoutHiding(*rig.canvas.processor(id), {"drive"}));
    rig.canvas.editor.updateComponents();
    const auto opened = overrideJson(rig, id);
    ASSERT_NE(opened, "void");
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    drop(*editor, "cutoff", {30, 30});
    ASSERT_NE(overrideJson(rig, id), opened);

    EXPECT_TRUE(editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_EQ(overrideJson(rig, id), opened);
    EXPECT_FALSE(widgetOf(*rig.card(id), "drive")->isVisible()) << "Drive is still in the More row";
}

TEST(OnCardEditorSession, DoneWithNothingChangedRecordsNothing) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    editor->done();
    EXPECT_FALSE(rig.canvas.undo.canUndo());
    EXPECT_FALSE(rig.storedLayout(id).has_value());
}

TEST(OnCardEditorSession, ClosingTheOwnerOfAnOpenSessionKeepsItsLayoutAsDoneDoes) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    drop(*editor, "cutoff", {30, 0});
    rig.close();
    EXPECT_TRUE(rig.storedLayout(id).has_value());
    EXPECT_TRUE(rig.canvas.undo.canUndo());
}

TEST(OnCardEditorSession, ANudgePendingWhenDoneIsPressedIsWrittenFirst) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    const auto start = editor->getCellRectForTest("cutoff");
    editor->getOutlineForTest("cutoff")->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    editor->done();
    EXPECT_EQ(widgetOf(*rig.card(id), "cutoff")->getX(), start.getX() + 1);
}

// ---- The edit bar's tab ----

using synth::ui::AnimationMode;
using synth::ui::CardLayoutEditBar;
using synth::ui::CardLayoutEditTab;

namespace {

juce::Rectangle<int> barIn(CardLayoutOnCardEditor& editor) {
    return editor.getEditBarForTest().getBounds() + editor.getEditTabForTest().getPosition();
}

/** Where `local` (overlay pixels) is in the GraphEditor, and what a press there reaches. */
juce::Component* pressedAt(OnCardRig& rig, CardLayoutOnCardEditor& editor, juce::Point<int> local) {
    return rig.canvas.editor.getComponentAt(rig.canvas.editor.getLocalPoint(&editor, local));
}

struct Open : OnCardRig {
    explicit Open(int x = 200, int y = 200) {
        canvas.editor.setSize(1200, 800);
        id = add(std::make_unique<FilterModule>(), x, y);
        editor = openOnCard(id);
    }
    NodeID id;
    CardLayoutOnCardEditor* editor = nullptr;
};

/** Motion on, for the entrance and the exits. */
void animate(CardLayoutOnCardEditor& editor, bool reduced) {
    synth::ui::setReducedMotionForTest(reduced);
    editor.setForceAnimateForTest(true);
}

using Close = void (*)(CardLayoutOnCardEditor&);
const std::pair<const char*, Close> kClosePaths[] = {
    {"Done", [](CardLayoutOnCardEditor& e) { e.getEditBarForTest().getDoneButton().onClick(); }},
    {"Cancel", [](CardLayoutOnCardEditor& e) { e.getEditBarForTest().getCancelButton().onClick(); }},
    {"Esc", [](CardLayoutOnCardEditor& e) { e.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)); }},
};

} // namespace

TEST(OnCardEditTab, TheBarStandsOnTheCardsTopEdgeAndTheAddStripStaysBelow) {
    Open open;
    ASSERT_NE(open.editor, nullptr);
    auto& card = *open.card(open.id);
    checkEditBarClearOfTitle("Filter", card, *open.editor); // the title ink itself is swept in every theme elsewhere
    const int cardTop = card.getY() - open.editor->getY();
    EXPECT_EQ(cardTop, CardLayoutOnCardEditor::kTabRoom);
    EXPECT_GE(open.editor->getAddButtonForTest().getY(), cardTop + card.getHeight());
    EXPECT_FLOAT_EQ(open.editor->getEditTabForTest().getShown(), 1.0f);
}

// The card draws its outline kCardBodyInset in, and a selected card a second ring 1.5px further: both end under the
// tab.
TEST(OnCardEditTab, TheJoinCoversTheCardsOwnOutlineUnderTheTab) {
    EXPECT_GE((float)CardLayoutEditBar::kJoin, synth::ui::kCardBodyInset + 1.5f + 0.5f);
}

TEST(OnCardEditTab, DoneIsFilledWithTheAccent) {
    Open open;
    ASSERT_NE(open.editor, nullptr);
    auto& done = open.editor->getEditBarForTest().getDoneButton();
    EXPECT_EQ(done.findColour(juce::TextButton::buttonColourId), synth::theme::themeOf(done).colors.accent);
}

TEST(OnCardEditTab, TheTabSlidesOutFromBehindTheCardOnEntering) {
    Open open;
    ASSERT_NE(open.editor, nullptr);
    const int rest = barIn(*open.editor).getY();
    animate(*open.editor, false);
    open.editor->playEntranceForTest();
    EXPECT_GE(barIn(*open.editor).getY(), CardLayoutOnCardEditor::kTabRoom) << "wholly behind the card's top edge";
    open.editor->stepFadeForTest(60.0);
    const int mid = barIn(*open.editor).getY();
    EXPECT_GT(mid, rest);
    EXPECT_LT(mid, CardLayoutOnCardEditor::kTabRoom);
    EXPECT_LE(open.editor->getEditTabForTest().getBottom(), CardLayoutOnCardEditor::kTabRoom + CardLayoutEditBar::kJoin)
        << "the holder clips the bar at the card's edge";
    open.editor->stepFadeForTest(160.0);
    EXPECT_EQ(barIn(*open.editor).getY(), rest);
}

TEST(OnCardEditTab, EveryCloseSlidesTheTabBackBehindTheCard) {
    for (const auto& [name, close] : kClosePaths) {
        Open open;
        ASSERT_NE(open.editor, nullptr);
        const int rest = barIn(*open.editor).getY();
        animate(*open.editor, false);
        close(*open.editor);
        ASSERT_TRUE(open.editor->isClosed()) << name;
        open.editor->stepFadeForTest(80.0);
        EXPECT_GT(barIn(*open.editor).getY(), rest) << name;
        EXPECT_LT(barIn(*open.editor).getY(), CardLayoutOnCardEditor::kTabRoom) << name;
        open.editor->stepFadeForTest(110.0);
        EXPECT_GE(barIn(*open.editor).getY(), CardLayoutOnCardEditor::kTabRoom) << name;
    }
}

TEST(OnCardEditTab, ReduceMotionOnlyFadesTheTab) {
    for (const auto& [name, close] : kClosePaths) {
        Open open;
        ASSERT_NE(open.editor, nullptr);
        const int rest = barIn(*open.editor).getY();
        animate(*open.editor, true);
        open.editor->playEntranceForTest();
        open.editor->stepFadeForTest(40.0);
        EXPECT_EQ(barIn(*open.editor).getY(), rest) << "no slide in";
        EXPECT_LT(open.editor->getAlpha(), 1.0f);
        open.editor->stepFadeForTest(80.0);
        close(*open.editor);
        open.editor->stepFadeForTest(40.0);
        EXPECT_EQ(barIn(*open.editor).getY(), rest) << name << ": no slide out";
        EXPECT_LT(open.editor->getAlpha(), 1.0f) << name;
    }
}

TEST(OnCardEditTab, AnimationsOffIsInstantBothWays) {
    const auto before = synth::ui::animationMode();
    synth::ui::setAnimationMode(AnimationMode::off);
    for (const auto& [name, close] : kClosePaths) {
        Open open;
        ASSERT_NE(open.editor, nullptr);
        const int rest = barIn(*open.editor).getY();
        animate(*open.editor, false);
        open.editor->playEntranceForTest();
        EXPECT_EQ(barIn(*open.editor).getY(), rest);
        EXPECT_FLOAT_EQ(open.editor->getAlpha(), 1.0f);
        close(*open.editor);
        EXPECT_FLOAT_EQ(open.editor->getAlpha(), 0.0f) << name;
        EXPECT_FALSE(open.editor->isVisible()) << name;
    }
    synth::ui::setAnimationMode(before);
}

TEST(OnCardEditTab, TheBarsButtonsAreTheFirstTabStops) {
    Open open;
    ASSERT_NE(open.editor, nullptr);
    auto traverser = open.editor->createKeyboardFocusTraverser();
    const auto all = traverser->getAllComponents(open.editor);
    auto& bar = open.editor->getEditBarForTest();
    ASSERT_GE(all.size(), 4u);
    EXPECT_EQ(all[0], &bar.getPresetButton());
    EXPECT_EQ(all[1], &bar.getApplyToButton());
    EXPECT_EQ(all[2], &bar.getCancelButton());
    EXPECT_EQ(all[3], &bar.getDoneButton());
}

TEST(OnCardEditTab, ClicksBesideAndAboveTheTabPassThrough) {
    Open open;
    ASSERT_NE(open.editor, nullptr);
    const auto bar = barIn(*open.editor);
    const int midY = bar.getCentreY();
    EXPECT_FALSE(open.editor->hitTest(bar.getX() - 3, midY));
    EXPECT_FALSE(open.editor->hitTest(bar.getRight() + 3, midY));
    EXPECT_FALSE(open.editor->hitTest(bar.getCentreX(), bar.getY() - 3));
    EXPECT_TRUE(open.editor->hitTest(bar.getCentreX(), midY));
    auto* beside = pressedAt(open, *open.editor, {bar.getX() - 3, midY});
    EXPECT_FALSE(beside == open.editor || open.editor->isParentOf(beside));
    auto& done = open.editor->getEditBarForTest().getDoneButton();
    EXPECT_EQ(pressedAt(open, *open.editor, open.editor->getLocalArea(&done, done.getLocalBounds()).getCentre()),
              &done);
}

TEST(OnCardEditTab, ACardAtTheCanvasTopIsPannedDownSoItsTabShowsAndCanBeClicked) {
    Open open(200, 0);
    ASSERT_NE(open.editor, nullptr);
    const auto tabTop = (float)(open.card(open.id)->getY() - CardLayoutEditBar::kTabHeight);
    EXPECT_LE(open.canvas.editor.getVisibleCanvasRect().getY(), tabTop);
    auto& done = open.editor->getEditBarForTest().getDoneButton();
    EXPECT_EQ(pressedAt(open, *open.editor, open.editor->getLocalArea(&done, done.getLocalBounds()).getCentre()), &done)
        << "above the canvas's own top wall the button still takes the press";
}

TEST(OnCardEditTab, ACardWellInsideTheViewIsNotPanned) {
    OnCardRig rig;
    rig.canvas.editor.setSize(1200, 800);
    const auto id = rig.add(std::make_unique<FilterModule>(), 200, 200);
    const auto before = rig.canvas.editor.getViewDoc();
    ASSERT_NE(rig.openOnCard(id), nullptr);
    EXPECT_FLOAT_EQ(rig.canvas.editor.getViewDoc().panY, before.panY);
    EXPECT_FLOAT_EQ(rig.canvas.editor.getViewDoc().panX, before.panX);
}

TEST(OnCardEditTab, TheOverlayFollowsAPanAndAZoom) {
    Open open;
    ASSERT_NE(open.editor, nullptr);
    auto view = open.canvas.editor.getViewDoc();
    view.panX += 40.0f;
    view.zoom = 0.8f;
    open.canvas.editor.applyViewDoc(view);
    auto& card = *open.card(open.id);
    const auto cardOnScreen = open.canvas.editor.getLocalArea(&card, card.getLocalBounds());
    const auto overlayCard = open.canvas.editor.getLocalArea(
        open.editor, juce::Rectangle<int>(0, CardLayoutOnCardEditor::kTabRoom, card.getWidth(), card.getHeight()));
    EXPECT_EQ(overlayCard, cardOnScreen);
}

TEST(OnCardEditTab, TheMiniMapGivesWayToTheTabAndComesBack) {
    OnCardRig rig;
    auto& graph = rig.canvas.editor;
    graph.setSize(1200, 800);
    graph.setMinimapVisible(true);
    const auto map = graph.getMinimap().getBounds();
    ASSERT_TRUE(graph.getMinimap().isVisible());
    // A card whose tab lies over the map: its top edge just under the map's.
    const auto at = graph.getVisibleCanvasRect().getTopLeft().roundToInt() + juce::Point<int>(12, map.getY() + 60);
    const auto id = rig.add(std::make_unique<FilterModule>(), at.x, at.y);
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    EXPECT_FALSE(graph.getMinimap().isVisible());
    EXPECT_TRUE(graph.isMinimapVisible()) << "the user's choice is kept";
    editor->done();
    EXPECT_TRUE(graph.getMinimap().isVisible());
}

// Regression test for FRO2605: opening Edit Layout on a second card destroyed the first card's editor at once.
TEST(OnCardEditorOwner, TheSessionBeforePlaysItsCloseAndIsLetGoOnlyOnceItHasClosed) {
    OnCardRig rig;
    const auto first = rig.add(synth::AIStateMapper::createModule("Delay"), 100, 200);
    const auto second = rig.add(synth::AIStateMapper::createModule("Delay"), 700, 200);
    auto& graph = rig.canvas.editor;
    auto opened = CardLayoutOnCardEditor::open(graph, &rig.canvas.undo, first, nullptr);
    ASSERT_NE(opened, nullptr);
    juce::Component::SafePointer<CardLayoutOnCardEditor> a(opened.get());
    synth::ui::adoptOnCardLayoutEditor(graph, std::move(opened));
    synth::ui::setReducedMotionForTest(false);
    a->setForceAnimateForTest(true);

    synth::ui::closeOnCardLayoutEditor(graph);
    auto next = CardLayoutOnCardEditor::open(graph, &rig.canvas.undo, second, nullptr);
    ASSERT_NE(next, nullptr);
    synth::ui::adoptOnCardLayoutEditor(graph, std::move(next));

    ASSERT_NE(a, nullptr) << "still closing";
    EXPECT_TRUE(a->isClosed());
    EXPECT_NE(a->getParentComponent(), nullptr);
    a->stepFadeForTest(55.0);
    EXPECT_GT(a->getAlpha(), 0.0f);
    EXPECT_LT(a->getAlpha(), 1.0f);

    ASSERT_TRUE(a->onClosed != nullptr);
    a->onClosed(); // no frames run off screen, so the end of the fade is said by hand
    EXPECT_TRUE(synth::test::waitUntil([&] { return a == nullptr; }));
    synth::ui::closeOnCardLayoutEditor(graph);
}
