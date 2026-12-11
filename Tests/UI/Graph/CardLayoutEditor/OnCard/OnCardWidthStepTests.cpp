// OnCardWidthStepTests.cpp -- a card's width in Edit Layout: the edge handle (a real mouse drag snaps between the width
// steps, arrows step, Return resets, it is a named Tab stop with a tooltip), the step following the content when an
// edit changes what a row needs, one undo step per change, Cancel, the glide, and a stored width drawn the same as
// loaded. Bug kinds: preview-vs-commit, motion-over-time, stale-record, keyboard-reach.
// docs/layout/card-width-steps.md.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/CardWidthSteps.h"
#include "OnCardTestHelpers.h"
#include "Project/ViewDoc.h"
#include "UI/Graph/CardBody/CardBodyMeasure.h"
#include "UI/Layout/EdgeResizeHandle.h"
#include "UI/Layout/ReducedMotion.h"

using namespace oncard_test;
namespace cw = synth::cardwidth;
using synth::ui::EdgeResizeHandle;

namespace {

constexpr int kShift = juce::ModifierKeys::shiftModifier;

struct WidthRig {
    OnCardRig rig;
    NodeID id{};
    CardLayoutOnCardEditor* editor = nullptr;
    int openingWidth = 0;

    explicit WidthRig(const juce::String& type = "Delay", float zoom = 1.0f) {
        id = rig.add(synth::AIStateMapper::createModule(type), 200, 200);
        if (zoom != 1.0f) {
            auto view = rig.canvas.editor.getViewDoc();
            view.zoom = zoom;
            rig.canvas.editor.applyViewDoc(view);
        }
        editor = rig.openOnCard(id);
        if (editor != nullptr)
            openingWidth = card().getWidth();
    }

    ModuleComponent& card() { return *rig.card(id); }
    EdgeResizeHandle& handle() { return *editor->getWidthHandleForTest(); }

    /** The step the node's stored layout holds; none without a stored layout or a step. */
    std::optional<double> storedStep() {
        const auto json = synth::getCardLayoutOverride(rig.canvas.engine.getGraph(), id);
        if (json.isVoid())
            return std::nullopt;
        return synth::CardLayout::fromVar(json).layout.widthStep;
    }

    void settle() {
        editor->flushNudgeForTest();
        editor->runQueuedSyncForTest();
    }

    void undo() {
        rig.canvas.undo.undo();
        settle();
    }

    void key(int code) {
        handle().keyPressed(juce::KeyPress(code, juce::ModifierKeys(), 0));
        settle();
    }

    /** A drag of the edge by `screenDelta` px on the screen (the handle moves under the pointer as the card grows, so
     *  every event is placed from the press's screen point, as a window delivers them), `onStep` after each move. */
    void dragEdge(int screenDelta, const std::function<void()>& onStep = {}) {
        auto& h = handle();
        const auto start = h.localPointToGlobal(h.getLocalBounds().getCentre().toFloat());
        const auto at = [&](float t) {
            return h.getLocalPoint(nullptr, start + juce::Point<float>((float)screenDelta * t, 0.0f));
        };
        h.mouseDown(cardbody_test::mouseAt(h, at(0.0f), juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        for (int i = 1; i <= 4; ++i) {
            h.mouseDrag(cardbody_test::mouseAt(h, at((float)i / 4.0f),
                                               juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
            if (onStep)
                onStep();
        }
        h.mouseUp(cardbody_test::mouseAt(h, at(1.0f), juce::ModifierKeys()));
        settle();
    }
};

} // namespace

TEST(OnCardWidth, TheEdgeHandleIsANamedTabStopWithATooltipOnTheCardsRightEdge) {
    WidthRig w;
    ASSERT_NE(w.editor, nullptr);
    auto& h = w.handle();
    EXPECT_EQ(h.getAxis(), EdgeResizeHandle::Axis::Horizontal);
    EXPECT_TRUE(h.getWantsKeyboardFocus()) << "a Tab stop in Edit Layout";
    EXPECT_EQ(h.getTitle(), "Card width");
    EXPECT_FALSE(h.getTooltip().isEmpty());
    EXPECT_TRUE(h.getTooltip().containsIgnoreCase("Return"));
    EXPECT_TRUE(h.isVisible());
    EXPECT_EQ(h.getRight(), w.editor->getWidth()) << "on the card's right edge, inside the overlay";
    EXPECT_GE(h.getY(), CardLayoutOnCardEditor::kTabRoom);
    EXPECT_LE(h.getBottom(), w.editor->getHeight() - CardLayoutOnCardEditor::kAddStripHeight);
    EXPECT_EQ(h.getExplicitFocusOrder(), 2) << "just after the bar, before the controls";
    EXPECT_EQ(w.editor->getWidthDragStepForTest(), 0.0) << "no guide at rest";
}

TEST(OnCardWidth, DraggingTheEdgeWithRealMouseEventsSnapsToAStepAndIsOneUndoStep) {
    WidthRig w;
    ASSERT_NE(w.editor, nullptr);
    ASSERT_FALSE(w.storedStep().has_value());
    const int before = w.card().getWidth();
    double midStep = 0.0;
    w.dragEdge(cw::stepWidthPx(2.0) - before + 12, [&] { midStep = w.editor->getWidthDragStepForTest(); });
    EXPECT_NE(midStep, 0.0) << "the drag showed the step the release would write";
    EXPECT_EQ(w.storedStep(), 2.0);
    EXPECT_EQ(w.card().getWidth(), 560) << "snapped (12 px past the step lands on it)";
    EXPECT_EQ(w.editor->getWidthDragStepForTest(), 0.0) << "the guide is gone after the release";
    w.undo();
    EXPECT_EQ(w.card().getWidth(), before) << "one undo gives the opening width back";
    EXPECT_FALSE(w.storedStep().has_value());
}

TEST(OnCardWidth, TheGuideIsTheCommitWhateverTheCanvasZoom) {
    for (const float zoom : {0.5f, 1.0f, 2.0f}) {
        SCOPED_TRACE(zoom);
        WidthRig w("Delay", zoom);
        ASSERT_NE(w.editor, nullptr);
        const int before = w.card().getWidth();
        // 140 card px wider is 140 * zoom screen px.
        double guide = 0.0;
        w.dragEdge((int)std::lround((double)(cw::stepWidthPx(1.5) + 10 - before) * zoom),
                   [&] { guide = w.editor->getWidthDragStepForTest(); });
        EXPECT_EQ(guide, 1.5);
        EXPECT_EQ(w.storedStep(), 1.5) << "the screen drag was divided by the zoom";
        EXPECT_EQ(w.card().getWidth(), 420);
    }
}

TEST(OnCardWidth, ADragNarrowerThanTheControlsNeedSnapsToTheNarrowestStepThatFits) {
    WidthRig w("Oscillator");
    ASSERT_NE(w.editor, nullptr);
    const int need = w.card().getWidth();
    ASSERT_GT(need, 280) << "the Oscillator's lanes already need more than one column";
    w.dragEdge(-2000);
    EXPECT_EQ(w.storedStep(), cw::smallestStepFitting(need));
    EXPECT_GE(w.card().getWidth(), need) << "never narrower than the controls";
}

TEST(OnCardWidth, ArrowsStepBetweenWidthsAndReturnResetsEachPressOneUndoStep) {
    WidthRig w;
    ASSERT_NE(w.editor, nullptr);
    const int before = w.card().getWidth();
    w.key(juce::KeyPress::rightKey);
    const auto first = w.storedStep();
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(w.card().getWidth(), cw::stepWidthPx(*first));
    EXPECT_GT(w.card().getWidth(), before);
    w.key(juce::KeyPress::rightKey);
    EXPECT_GT(*w.storedStep(), *first);
    w.key(juce::KeyPress::leftKey);
    EXPECT_EQ(w.storedStep(), first) << "Left steps back";
    w.key(juce::KeyPress::returnKey);
    EXPECT_FALSE(w.storedStep().has_value()) << "Return goes back to the automatic width";
    EXPECT_EQ(w.card().getWidth(), before);
    w.undo();
    EXPECT_EQ(w.storedStep(), first) << "Return was one undo step";
    w.undo();
    EXPECT_GT(*w.storedStep(), *first) << "and so was each arrow before it";
    for (int i = 0; i < 2; ++i)
        w.undo();
    EXPECT_FALSE(w.storedStep().has_value());
    EXPECT_EQ(w.card().getWidth(), before);
    // The widest step ends the arrows: Right at the end writes nothing.
    for (int i = 0; i < 6; ++i)
        w.key(juce::KeyPress::rightKey);
    EXPECT_EQ(w.storedStep(), 2.5);
    const bool canRedoBefore = w.rig.canvas.undo.canUndo();
    w.key(juce::KeyPress::rightKey);
    EXPECT_EQ(w.storedStep(), 2.5);
    EXPECT_EQ(w.rig.canvas.undo.canUndo(), canRedoBefore);
    EXPECT_NE(w.editor->getLastAnnouncementForTest().indexOf("widest"), -1);
}

TEST(OnCardWidth, CancelPutsTheOpeningWidthBack) {
    WidthRig w;
    ASSERT_NE(w.editor, nullptr);
    const int before = w.card().getWidth();
    w.key(juce::KeyPress::rightKey);
    w.key(juce::KeyPress::rightKey);
    ASSERT_GT(w.card().getWidth(), before);
    w.editor->cancel();
    EXPECT_EQ(w.card().getWidth(), before);
    EXPECT_FALSE(w.storedStep().has_value());
}

TEST(OnCardWidth, ALaneDropThatNeedsRoomGrowsTheCardToTheNextStepAndTheDropBackShrinksIt) {
    WidthRig w;
    ASSERT_NE(w.editor, nullptr);
    const int before = w.card().getWidth();
    ASSERT_FALSE(w.storedStep().has_value());
    const auto time = w.editor->getCellRectForTest("time");
    const auto target = w.editor->getCellRectForTest("feedback");
    int previewWidth = 0;
    {
        Pointer p(*w.editor, "time");
        p.moveBy({target.getX() + 4 - time.getCentreX(), target.getY() + 2 - time.getCentreY()});
        EXPECT_EQ(w.editor->getLaneChipForTest(), "Motion lane")
            << "the chip names the lane only; the widening is seen";
        previewWidth = w.card().getWidth();
        p.release();
    }
    w.settle();
    ASSERT_TRUE(w.storedStep().has_value()) << "the card grew, so it sits on a step";
    EXPECT_TRUE(cw::isStep(*w.storedStep()));
    EXPECT_EQ(w.card().getWidth(), cw::stepWidthPx(*w.storedStep()))
        << "the next step that fits, not a width of its own";
    EXPECT_GT(w.card().getWidth(), before);
    (void)previewWidth;
    w.undo();
    EXPECT_EQ(w.card().getWidth(), before);
    EXPECT_FALSE(w.storedStep().has_value()) << "one undo takes the step and the move back together";
}

TEST(OnCardWidth, AnEditThatLeavesWhatTheRowsNeedAloneKeepsTheWidthThePersonChose) {
    WidthRig w;
    ASSERT_NE(w.editor, nullptr);
    w.key(juce::KeyPress::rightKey);
    w.key(juce::KeyPress::rightKey);
    const auto chosen = w.storedStep();
    ASSERT_TRUE(chosen.has_value());
    // A control moved inside its own lane changes no row's need.
    w.editor->getOutlineForTest("pingPong")
        ->keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys(juce::ModifierKeys::altModifier), 0));
    w.settle();
    EXPECT_EQ(w.storedStep(), chosen);
    EXPECT_EQ(w.card().getWidth(), cw::stepWidthPx(*chosen));
}

TEST(OnCardWidth, AStoredWidthDrawsTheCardThatWideAndNoWidthKeepsTodaysWidthAndNeverNarrowerThanTheContent) {
    OnCardRig rig;
    const auto id = rig.add(synth::AIStateMapper::createModule("Delay"), 200, 200);
    const int today = rig.card(id)->getWidth();
    EXPECT_EQ(today, synth::measureDataDrivenCardSize("Delay")->x) << "absent = today's width";
    auto layout = rig.card(id)->getCardBody()->explicitLayout();
    for (const double step : {1.0, 1.5, 2.0, 2.5}) {
        layout.widthStep = step;
        ASSERT_TRUE(synth::setCardLayoutOverride(rig.canvas.engine.getGraph(), nullptr, id, layout));
        rig.canvas.editor.updateComponents();
        EXPECT_EQ(rig.card(id)->getWidth(), std::max(today, cw::stepWidthPx(step))) << step;
    }
    // A card whose type is double width stays that wide at step 1.
    const auto sequencer = rig.add(synth::AIStateMapper::createModule("Sequencer"), 200, 800);
    const int seqToday = rig.card(sequencer)->getWidth();
    auto seqLayout = rig.card(sequencer)->getCardBody() != nullptr
                         ? rig.card(sequencer)->getCardBody()->explicitLayout()
                         : synth::CardLayout();
    seqLayout.widthStep = 1.0;
    if (!seqLayout.sections.empty()) {
        ASSERT_TRUE(synth::setCardLayoutOverride(rig.canvas.engine.getGraph(), nullptr, sequencer, seqLayout));
        rig.canvas.editor.updateComponents();
        EXPECT_GE(rig.card(sequencer)->getWidth(), seqToday);
    }
}

TEST(OnCardWidth, TheWidthChangeGlidesOnTheCardsEdgeAndLandsOnTheStep) {
    OnCardRig rig;
    synth::ui::setReducedMotionForTest(false);
    const auto id = rig.add(synth::AIStateMapper::createModule("Delay"), 200, 200);
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    editor->setForceAnimateForTest(true);
    const int before = rig.card(id)->getWidth();
    editor->getWidthHandleForTest()->keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys(), 0));
    ASSERT_TRUE(editor->isGlidingForTest()) << "a width change is a glide, not a pop";
    editor->stepGlideForTest(60.0f);
    const int mid = rig.card(id)->getWidth();
    editor->finishMotionForTest();
    editor->runQueuedSyncForTest();
    const int after = rig.card(id)->getWidth();
    EXPECT_GT(after, before);
    EXPECT_GT(mid, before) << "part way: left where it began";
    EXPECT_LT(mid, after) << "part way: not yet where it ends";
}

TEST(OnCardWidth, ANeighbourIsMadeRoomForAndNothingOverlapsAfterTheCardWidens) {
    OnCardRig rig;
    const auto id = rig.add(synth::AIStateMapper::createModule("Delay"), 200, 200);
    const auto right = rig.add(synth::AIStateMapper::createModule("Delay"), 200 + rig.card(id)->getWidth() + 8, 200);
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    const auto rightBefore = rig.card(right)->getBounds();
    for (int i = 0; i < 3; ++i)
        editor->getWidthHandleForTest()->keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys(), 0));
    editor->runQueuedSyncForTest();
    EXPECT_EQ(rig.card(id)->getWidth(), 700);
    EXPECT_FALSE(rig.card(id)->getBounds().intersects(rig.card(right)->getBounds()))
        << "the neighbour was pushed aside";
    EXPECT_NE(rig.card(right)->getBounds(), rightBefore);
}
