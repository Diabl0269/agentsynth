// OnCardEditorSessionTests.cpp -- how an on-card editing session ends: Done keeps the result (every change
// was already its own undo step), Cancel and Esc put the layout back as it opened as one more undo step.
// And the edit bar's tab (OnCardEditTab.*): it stands on the card's top edge, grows out of it and shrinks back into it
// on every way of closing (a fade under Reduce Motion, nothing under Animations Off), is the first Tab stop, lets
// clicks through beside it, is shown by a pan when the card is at the top of the view, and the mini map gives way to
// it. Bug kinds: motion-over-time, motion-origin, click-area-mismatch, layout-overlap.

#include "../../../../TestWait.h"
#include "../../../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "OnCardEditBarTitleCheck.h"
#include "OnCardOutlineCheck.h"
#include "OnCardTestHelpers.h"
#include "Project/ViewDoc.h"
#include "UI/Graph/CardBody/CardLayoutOverride.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardEditorOwner.h"
#include "UI/Graph/CardOutline.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"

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

// ---- The floating edit bar ----

using synth::ui::AnimationMode;
using synth::ui::CardLayoutEditBar;
using synth::ui::CardLayoutEditTab;

namespace {

juce::Rectangle<int> barIn(CardLayoutOnCardEditor& editor) {
    return editor.getEditBarForTest().getBounds() + editor.getEditTabForTest().getPosition();
}

/** The bar as it is drawn right now (the tab's grow applied), in overlay pixels. */
juce::Rectangle<float> shownBar(CardLayoutOnCardEditor& editor) {
    auto& tab = editor.getEditTabForTest();
    return tab.restingBarBounds().toFloat().transformedBy(tab.getTransform()) + tab.getPosition().toFloat();
}

/** The bar's foot stands on the card's top edge (at most 2 px short of it) and the bar is at most 40% of its size. */
void expectBarAtTheCardEdge(CardLayoutOnCardEditor& editor, const juce::String& where) {
    const auto rest = editor.getEditTabForTest().restingBarBounds().toFloat();
    const auto now = shownBar(editor);
    EXPECT_LE(now.getWidth(), rest.getWidth() * 0.4f + 0.5f) << where;
    EXPECT_LE(now.getHeight(), rest.getHeight() * 0.4f + 0.5f) << where;
    EXPECT_LE(now.getBottom(), (float)CardLayoutOnCardEditor::kTabRoom + 0.01f) << where;
    EXPECT_GE(now.getBottom(), (float)CardLayoutOnCardEditor::kTabRoom - 2.0f) << where;
    EXPECT_NEAR(now.getCentreX(), rest.getCentreX(), 0.6f) << where;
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
    {"Enter",
     [](CardLayoutOnCardEditor& e) {
         juce::Component& done = e.getEditBarForTest().getDoneButton();
         done.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
         synth::test::flushMessageQueue(); // the button posts its click
     }},
};

juce::Image rendered(juce::Component& component) {
    juce::Image image(juce::Image::ARGB, component.getWidth(), component.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    if (auto* tab = dynamic_cast<CardLayoutEditTab*>(&component))
        tab->paint(g); // the glow alone, without the bar over it
    else
        component.paintEntireComponent(g, false);
    return image;
}

/** An open session whose editor wears `themeId`. */
struct ThemedOpen : Open {
    explicit ThemedOpen(const char* themeId) {
        synth::theme::ThemeManager themes;
        themes.setActiveTheme(themeId);
        laf.applyTheme(themes.getActiveTheme());
        if (editor != nullptr)
            editor->setLookAndFeel(&laf);
    }
    ~ThemedOpen() {
        if (editor != nullptr)
            editor->setLookAndFeel(nullptr);
    }
    synth::theme::AppLookAndFeel laf;
};

} // namespace

TEST(OnCardEditTab, TheBarFloatsFourPixelsAboveTheCardAndTheAddStripStaysBelow) {
    Open open;
    ASSERT_NE(open.editor, nullptr);
    auto& card = *open.card(open.id);
    checkEditBarClearOfTitle("Filter", card, *open.editor); // the title ink itself is swept in every theme elsewhere
    const int cardTop = card.getY() - open.editor->getY();
    EXPECT_EQ(cardTop, CardLayoutOnCardEditor::kTabRoom);
    const auto bar = barIn(*open.editor);
    EXPECT_EQ(cardTop - bar.getBottom(), 4);
    EXPECT_EQ(bar.getHeight(), 30);
    auto& edit = open.editor->getEditBarForTest();
    for (auto* button :
         {&edit.getPresetButton(), &edit.getApplyToButton(), &edit.getCancelButton(), &edit.getDoneButton()}) {
        EXPECT_EQ(button->getHeight(), 22);
        EXPECT_EQ(button->getY(), edit.getHeight() - button->getBottom()) << button->getButtonText() << " centred";
    }
    EXPECT_GE(open.editor->getAddButtonForTest().getY(), cardTop + card.getHeight());
    EXPECT_FLOAT_EQ(open.editor->getEditTabForTest().getGrow(), 1.0f);
}

TEST(OnCardEditTab, TheBarIsFilledLikeTheCardsHeaderAndOutlinedAllRoundInEveryTheme) {
    for (const char* themeId : {"obsidian", "neon", "warm", "daylight"}) {
        ThemedOpen open(themeId);
        ASSERT_NE(open.editor, nullptr);
        auto& bar = open.editor->getEditBarForTest();
        const auto drawn = rendered(bar);
        auto& card = *open.card(open.id);
        // A glass theme's surface is see-through: both are compared over the canvas, as they are seen.
        const auto canvas = open.laf.getTheme().colors.bg0;
        juce::Image panel(juce::Image::ARGB, card.getWidth(), card.getHeight(), true, juce::SoftwareImageType());
        {
            juce::Graphics g(panel);
            g.fillAll(canvas);
            open.laf.drawModulePanelBody(g, card.getLocalBounds().toFloat(), ModuleComponent::kHeaderHeight, false,
                                         false);
        }
        const auto fill = canvas.overlaidWith(drawn.getPixelAt(4, bar.getHeight() / 2));
        const auto header = panel.getPixelAt(card.getWidth() / 2, 6);
        EXPECT_NEAR(fill.getRed(), header.getRed(), 6) << themeId;
        EXPECT_NEAR(fill.getGreen(), header.getGreen(), 6) << themeId;
        EXPECT_NEAR(fill.getBlue(), header.getBlue(), 6) << themeId;
        const auto accent = open.laf.getTheme().colors.accent;
        for (const auto at : {juce::Point<int>(bar.getWidth() / 2, 0),
                              {bar.getWidth() / 2, bar.getHeight() - 1},
                              {0, bar.getHeight() / 2},
                              {bar.getWidth() - 1, bar.getHeight() / 2}}) {
            const auto edge = drawn.getPixelAt(at.x, at.y);
            EXPECT_NEAR(edge.getRed(), accent.getRed(), 40) << themeId << " " << at.toString();
            EXPECT_NEAR(edge.getGreen(), accent.getGreen(), 40) << themeId << " " << at.toString();
            EXPECT_NEAR(edge.getBlue(), accent.getBlue(), 40) << themeId << " " << at.toString();
        }
        for (const auto corner : {juce::Point<int>(0, 0),
                                  {bar.getWidth() - 1, 0},
                                  {0, bar.getHeight() - 1},
                                  {bar.getWidth() - 1, bar.getHeight() - 1}})
            EXPECT_LT(drawn.getPixelAt(corner.x, corner.y).getAlpha(), 40) << themeId << " round corner";
    }
}

TEST(OnCardEditTab, TheGlowFadesOutBeforeTheCardAndTheSidesInEveryTheme) {
    for (const char* themeId : {"obsidian", "neon", "warm", "daylight"}) {
        ThemedOpen open(themeId);
        ASSERT_NE(open.editor, nullptr);
        auto& tab = open.editor->getEditTabForTest();
        const auto drawn = rendered(tab);
        const auto bar = open.editor->getEditBarForTest().getBounds();
        EXPECT_GT(drawn.getPixelAt(bar.getCentreX(), bar.getY() - 2).getAlpha(), 16) << themeId << " it glows";
        for (int x = 0; x < drawn.getWidth(); ++x)
            EXPECT_LE(drawn.getPixelAt(x, drawn.getHeight() - 1).getAlpha(), 4) << themeId << " cut at card, x " << x;
        for (int y = 0; y < drawn.getHeight(); ++y) {
            EXPECT_LE(drawn.getPixelAt(0, y).getAlpha(), 4) << themeId << " cut at the left, y " << y;
            EXPECT_LE(drawn.getPixelAt(drawn.getWidth() - 1, y).getAlpha(), 4)
                << themeId << " cut at the right, y " << y;
        }
    }
}

TEST(OnCardEditTab, DoneIsFilledWithTheAccent) {
    Open open;
    ASSERT_NE(open.editor, nullptr);
    auto& done = open.editor->getEditBarForTest().getDoneButton();
    EXPECT_EQ(done.findColour(juce::TextButton::buttonColourId), synth::theme::themeOf(done).colors.accent);
}

TEST(OnCardEditTab, TheBarGrowsOutOfTheCardsTopEdgeAndLandsAtRest) {
    Open open;
    ASSERT_NE(open.editor, nullptr);
    const auto rest = shownBar(*open.editor);
    animate(*open.editor, false);
    open.editor->playEntranceForTest();
    EXPECT_FLOAT_EQ(open.editor->getAlpha(), 0.0f);
    expectBarAtTheCardEdge(*open.editor, "first opening frame"); // the guard: a grow starts at the edge, small
    open.editor->stepFadeForTest(60.0);
    const auto early = shownBar(*open.editor);
    EXPECT_GT(early.getWidth(), rest.getWidth() * 0.4f);
    EXPECT_LT(early.getWidth(), rest.getWidth());
    EXPECT_LE(early.getBottom(), (float)CardLayoutOnCardEditor::kTabRoom + 0.01f);
    EXPECT_GT(open.editor->getAlpha(), 0.0f);
    EXPECT_LT(open.editor->getAlpha(), 1.0f);
    open.editor->stepFadeForTest(115.0); // halfway: the grow is well on, not done
    EXPECT_LT(shownBar(*open.editor).getWidth(), rest.getWidth() * 1.04f);
    open.editor->stepFadeForTest(230.0);
    EXPECT_NEAR(shownBar(*open.editor).getWidth(), rest.getWidth(), 0.01f);
    EXPECT_NEAR(shownBar(*open.editor).getY(), rest.getY(), 0.01f);
    EXPECT_FLOAT_EQ(open.editor->getAlpha(), 1.0f);
    EXPECT_FLOAT_EQ(open.editor->getEditTabForTest().getGrow(), 1.0f);
}

TEST(OnCardEditTab, TheGlowGrowsWithTheBar) {
    Open open;
    ASSERT_NE(open.editor, nullptr);
    animate(*open.editor, false);
    open.editor->playEntranceForTest();
    // The glow is the tab's own picture: scaling the tab scales it with the bar, about the same edge.
    auto& tab = open.editor->getEditTabForTest();
    const auto glow = tab.getLocalBounds().toFloat().transformedBy(tab.getTransform()) + tab.getPosition().toFloat();
    EXPECT_LE(glow.getWidth(), (float)tab.getWidth() * 0.4f + 0.5f);
    EXPECT_NEAR(glow.getBottom(), (float)CardLayoutOnCardEditor::kTabRoom, 0.01f);
}

TEST(OnCardEditTab, EveryCloseShrinksTheBarBackIntoTheCardsTopEdge) {
    for (const auto& [name, close] : kClosePaths) {
        Open open;
        ASSERT_NE(open.editor, nullptr);
        const auto rest = shownBar(*open.editor);
        animate(*open.editor, false);
        close(*open.editor);
        ASSERT_TRUE(open.editor->isClosed()) << name;
        open.editor->stepFadeForTest(85.0);
        const auto mid = shownBar(*open.editor);
        EXPECT_LT(mid.getWidth(), rest.getWidth()) << name;
        EXPECT_GT(mid.getWidth(), rest.getWidth() * 0.1f) << name;
        EXPECT_LE(mid.getBottom(), (float)CardLayoutOnCardEditor::kTabRoom + 0.01f) << name;
        EXPECT_GT(open.editor->getAlpha(), 0.0f) << name;
        EXPECT_LT(open.editor->getAlpha(), 1.0f) << name;
        open.editor->stepFadeForTest(170.0);
        EXPECT_FLOAT_EQ(open.editor->getAlpha(), 0.0f) << name;
        expectBarAtTheCardEdge(*open.editor, juce::String("last closing frame, ") + name); // the guard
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
        EXPECT_EQ(barIn(*open.editor).getY(), rest) << "no rise in";
        EXPECT_LT(open.editor->getAlpha(), 1.0f);
        open.editor->stepFadeForTest(80.0);
        close(*open.editor);
        open.editor->stepFadeForTest(40.0);
        EXPECT_EQ(barIn(*open.editor).getY(), rest) << name << ": no rise out";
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
    const auto tabTop = (float)(open.card(open.id)->getY() - CardLayoutEditBar::kHeight - CardLayoutEditTab::kCardGap);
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

TEST(OnCardEditor, OneOutlineFollowsAModuleCardsCornersInEveryTheme) {
    for (const auto& theme : synth::test::theme_sweep::sweepThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel look;
        look.applyTheme(theme);
        OnCardRig rig;
        rig.canvas.editor.setLookAndFeel(&look);
        const auto id = rig.add(std::make_unique<FilterModule>(), 200, 200);
        auto* editor = rig.openOnCard(id);
        ASSERT_NE(editor, nullptr);
        const auto card = rig.card(id)->getLocalBounds();
        const auto body = synth::ui::cardBodyRect(card.toFloat());
        const float radius = theme.metrics.cornerRadius;
        expectOneOutline(*editor, roundedPath(body, radius), roundedPath(body.expanded(1.0f), radius + 1.0f), card);
        rig.canvas.editor.selectModule(id, false);
        const auto selected = cardUnderOverlay(*rig.card(id), *editor);
        rig.canvas.editor.clearSelection();
        const auto plain = cardUnderOverlay(*rig.card(id), *editor);
        expectNoRimShows(selected, plain, roundedPath(body.reduced(2.0f), radius - 2.0f));
        rig.canvas.editor.setLookAndFeel(nullptr);
    }
}
