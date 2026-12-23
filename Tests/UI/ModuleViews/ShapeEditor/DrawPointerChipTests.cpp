// DrawPointerChipTests.cpp -- the Draw pen's count chip beside the mouse pointer: the shared placement rule, and both
// surfaces (the shape windows' pen and the timeline lane's Draw box) driven with real mouse events, inside a larger
// top-level component so "outside the editor" means something.
#include "../../../TestSettingsHelpers.h"
#include "../../Timeline/AutomationLanes/CountLane.h"
#include "../CurveEditor/CurveEditorTestHelpers.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/PointerChip/PointerChip.h"
#include "UI/Layout/PointerChip/PointerChipPlacement.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/CurveEditor/CurveDrawGesture.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"

using namespace synth::ui;
using namespace synth::ui::test;
using automation_lanes_test::CountLane;
using automation_lanes_test::leftButton;

namespace {

using Rect = juce::Rectangle<int>;
const Rect kArea(0, 0, 800, 600);

PointerChipPlacement place(juce::Point<int> pointer, Rect avoid, Rect area = kArea) {
    return placePointerChip({60, 22}, pointer, {pointer.x, pointer.y - 20, 20, 24}, avoid, area);
}

/** One surface under a pen: real events at points given in the surface's coordinates. */
struct Surface {
    juce::Component* surface = nullptr;
    PointerChip* chip = nullptr;
    std::function<void(juce::Point<float>)> press;
    std::function<void(juce::Point<float>, bool alt)> drag;
    std::function<void()> release;
    std::function<void(const juce::KeyPress&)> key;
    std::function<juce::String()> chipText;

    juce::Component& top() const { return *surface->getTopLevelComponent(); }
    Rect chipBounds() const { return chip->getComponent()->getBounds(); }
    juce::Point<int> inTop(juce::Point<float> p) const { return top().getLocalPoint(surface, p).roundToInt(); }
};

/** The pen on a bare curve editor, as a shape window hosts it. */
struct ShapeSurface {
    CurveEditorComponent curve;
    juce::Component window;
    Surface s;
    juce::Point<float> anchor, last;

    ShapeSurface() {
        window.setSize(1100, 700);
        window.addAndMakeVisible(curve);
        curve.setBounds(200, 200, 700, 300);
        curve.setModel(curveModelFromWave(synth::LfoCustomWave::defaultWave()));
        curve.setDrawPen(DrawShape::Sine);
        s.surface = &curve;
        s.chip = &curve.getDrawGesture().getPointerChipForTest();
        s.press = [this](juce::Point<float> p) {
            anchor = last = p;
            curve.mouseDown(makeCurveMouseEvent(curve, p, leftButton(), false, p));
        };
        s.drag = [this](juce::Point<float> p, bool alt) {
            last = p;
            curve.mouseDrag(
                makeCurveMouseEvent(curve, p, leftButton(alt ? juce::ModifierKeys::altModifier : 0), true, anchor));
        };
        s.release = [this] { curve.mouseUp(makeCurveMouseEvent(curve, last, leftButton(), true, anchor)); };
        s.key = [this](const juce::KeyPress& k) { curve.keyPressed(k); };
        s.chipText = [this] { return curve.getDrawGesture().chipText(); };
    }
};

struct LaneSurface {
    CountLane lane;
    juce::Component window;
    Surface s;
    juce::Point<float> anchor, last;

    LaneSurface() {
        window.setSize(lane.panel.getWidth() + 400, lane.panel.getHeight() + 400);
        window.addAndMakeVisible(lane.panel);
        lane.panel.setTopLeftPosition(200, 200);
        auto& editor = *lane.editor;
        s.surface = &editor;
        s.chip = &lane.gesture().getPointerChipForTest();
        s.press = [this, &editor](juce::Point<float> p) {
            anchor = last = p;
            editor.mouseDown(makeClickEvent(editor, p, leftButton()));
        };
        s.drag = [this, &editor](juce::Point<float> p, bool alt) {
            last = p;
            editor.mouseDrag(makeDragEvent(editor, p, anchor, leftButton(alt ? juce::ModifierKeys::altModifier : 0)));
        };
        s.release = [this, &editor] { editor.mouseUp(makeDragEvent(editor, last, anchor, leftButton())); };
        s.key = [&editor](const juce::KeyPress& k) { editor.keyPressed(k); };
        s.chipText = [this] { return lane.gesture().getChipText(); };
    }
};

/** Puts the Animations mode and the off-screen fade seam back however a test leaves it. */
struct MotionRestore {
    const AnimationMode mode = animationMode();
    ~MotionRestore() {
        setAnimationMode(mode);
        ShownFade::setAnimateOffScreenForTest(false);
    }
};

/** Presses low-left and drags up-right to `to`, in the surface's own proportions. */
juce::Point<float> dragBox(Surface& s) {
    const auto w = (float)s.surface->getWidth(), h = (float)s.surface->getHeight();
    const juce::Point<float> to{w * 0.5f, h * 0.3f};
    s.press({w * 0.1f, h * 0.8f});
    s.drag(to, false);
    return to;
}

void expectBesideThePointer(Surface& s) {
    const auto to = dragBox(s);
    ASSERT_TRUE(s.chip->isShown());
    EXPECT_EQ(s.chip->getText(), s.chipText()) << "the chip reads what the gesture reads";
    EXPECT_TRUE(s.chip->getText().contains("cycle"));
    EXPECT_EQ(s.chip->getComponent()->getParentComponent(), &s.top()) << "above the window, not clipped to the editor";
    const auto at = s.inTop(to);
    EXPECT_GT(s.chipBounds().getX(), at.x);
    EXPECT_GT(s.chipBounds().getY(), at.y);
    EXPECT_LE(s.chipBounds().getX() - at.x, 16);
    EXPECT_TRUE(AppTooltipWindow::hoverTipsBlocked()) << "no helper tip over a held drag";
    s.release();
    EXPECT_FALSE(s.chip->isShown());
    EXPECT_FALSE(s.chip->getComponent()->isVisible());
    EXPECT_FALSE(AppTooltipWindow::hoverTipsBlocked());
}

void expectFollowsAnOptionDragOutOfTheEditor(Surface& s) {
    const auto to = dragBox(s);
    const juce::Point<float> outside{to.x, -60.0f};
    s.drag({to.x, to.y}, true); // Option goes down here
    s.drag(outside, true);
    ASSERT_TRUE(s.chip->isShown()) << s.chipText();
    const auto at = s.inTop(outside);
    EXPECT_LT(s.chipBounds().getY(), s.top().getLocalArea(s.surface, s.surface->getLocalBounds()).getY());
    EXPECT_LE(std::abs(s.chipBounds().getY() - at.y), 40);
    EXPECT_LE(s.chipBounds().getX() - at.x, 16);
    s.release();
}

void expectEscapeAndBracketKeys(Surface& s) {
    dragBox(s);
    const auto before = s.chip->getText();
    s.key(juce::KeyPress(']'));
    EXPECT_NE(s.chip->getText(), before) << "a bracket step updates the chip mid-drag";
    s.key(juce::KeyPress(juce::KeyPress::escapeKey));
    EXPECT_FALSE(s.chip->isShown());
    EXPECT_FALSE(AppTooltipWindow::hoverTipsBlocked());
    s.key(juce::KeyPress(']'));
    EXPECT_FALSE(s.chip->isShown()) << "no pointer chip between strokes";
}

/** A hover tip the surface has is withheld for the whole held drag and is back after it. juce gives no tip outside
 *  the foreground app, which a headless Linux process never is; a hidden automation process counts as foreground. */
void expectNoHoverTipDuringTheDrag(Surface& s) {
    const bool hidden = juce::ComponentPeer::hideWindowsForAutomation;
    juce::ComponentPeer::hideWindowsForAutomation = true;
    {
        AppTooltipWindow tips(&s.top());
        auto& client = *dynamic_cast<juce::SettableTooltipClient*>(s.surface);
        client.setTooltip("Long helper tip");
        EXPECT_TRUE(tips.getTipFor(*s.surface).isNotEmpty()) << "the surface has a tip at rest";
        dragBox(s);
        EXPECT_TRUE(tips.getTipFor(*s.surface).isEmpty()) << "a tip beside the pointer chip";
        s.release();
        EXPECT_TRUE(tips.getTipFor(*s.surface).isNotEmpty());
    }
    juce::ComponentPeer::hideWindowsForAutomation = hidden;
}

void expectFades(Surface& s) {
    const MotionRestore restore;
    setAnimationMode(AnimationMode::full);
    ShownFade::setAnimateOffScreenForTest(true);
    dragBox(s);
    EXPECT_LT(s.chip->getAlpha(), 1.0f);
    s.chip->stepFadeForTest(80.0);
    EXPECT_GT(s.chip->getAlpha(), 0.0f);
    EXPECT_LT(s.chip->getAlpha(), 1.0f);
    s.chip->stepFadeForTest(200.0);
    EXPECT_FLOAT_EQ(s.chip->getAlpha(), 1.0f);
    s.release();
    EXPECT_TRUE(s.chip->getText().isNotEmpty()) << "the text goes with the fade, not before it";
    s.chip->stepFadeForTest(55.0);
    EXPECT_GT(s.chip->getAlpha(), 0.0f);
    EXPECT_LT(s.chip->getAlpha(), 1.0f);
    s.chip->stepFadeForTest(200.0);
    EXPECT_FLOAT_EQ(s.chip->getAlpha(), 0.0f);
    EXPECT_FALSE(s.chip->getComponent()->isVisible());
}

} // namespace

TEST(DrawPointerChipPlacement, SitsDownRightOfThePointerOnWholePixels) {
    const auto p = place({200, 100}, {20, 40, 180, 60});
    EXPECT_EQ(p.spot, 0);
    EXPECT_EQ(p.bounds, Rect(212, 108, 60, 22));
}

TEST(DrawPointerChipPlacement, FlipsAtTheWindowEdges) {
    const auto right = place({790, 100}, {500, 40, 290, 60});
    EXPECT_NE(right.spot, 0);
    EXPECT_LE(right.bounds.getRight(), kArea.getRight());
    const auto bottom = place({200, 595}, {20, 300, 180, 295});
    EXPECT_LT(bottom.bounds.getBottom(), 595);
    EXPECT_GT(bottom.bounds.getX(), 200);
}

TEST(DrawPointerChipPlacement, NeverCoversTheBoxOrThePointerWhereverThePointerIs) {
    const Rect box(300, 200, 200, 150);
    for (int x = 0; x <= 800; x += 7)
        for (int y = 0; y <= 600; y += 7) {
            const Rect cursor(x, y - 20, 20, 24);
            const auto p = place({x, y}, box);
            ASSERT_TRUE(kArea.contains(p.bounds)) << x << "," << y;
            ASSERT_FALSE(p.bounds.intersects(box)) << x << "," << y;
            ASSERT_FALSE(p.bounds.intersects(cursor)) << x << "," << y;
        }
}

TEST(DrawPointerChipPlacement, AtTheRightEdgeOfAWideBoxTheChipStaysByThePointer) {
    const Rect box(100, 200, 690, 40);
    const auto p = place({790, 205}, box);
    EXPECT_FALSE(p.bounds.intersects(box));
    EXPECT_LE(std::abs(p.bounds.getCentreX() - 790), 70);
    EXPECT_LE(std::abs(p.bounds.getCentreY() - 205), 70);
}

TEST(DrawPointerChipPlacement, APointerOutsideTheWindowKeepsTheChipInsideIt) {
    EXPECT_TRUE(kArea.contains(place({400, -300}, {300, 200, 200, 150}).bounds));
    EXPECT_TRUE(kArea.contains(place({900, 900}, {300, 200, 200, 150}).bounds));
}

TEST(DrawPointerChip, ShapePenShowsTheCountBesideThePointerAndDropsItOnRelease) {
    ShapeSurface shape;
    expectBesideThePointer(shape.s);
}

TEST(DrawPointerChip, LaneBoxShowsTheCountBesideThePointerAndDropsItOnRelease) {
    LaneSurface lane;
    expectBesideThePointer(lane.s);
}

TEST(DrawPointerChip, ShapePenShowsNoHoverTipDuringTheDrag) {
    ShapeSurface shape;
    expectNoHoverTipDuringTheDrag(shape.s);
}

TEST(DrawPointerChip, LaneShowsNoHoverTipDuringTheDrag) {
    LaneSurface lane;
    expectNoHoverTipDuringTheDrag(lane.s);
}

TEST(DrawPointerChip, ShapePenChipFollowsAnOptionDragOutOfTheEditor) {
    ShapeSurface shape;
    expectFollowsAnOptionDragOutOfTheEditor(shape.s);
}

TEST(DrawPointerChip, LaneChipFollowsAnOptionDragOutOfTheEditor) {
    LaneSurface lane;
    expectFollowsAnOptionDragOutOfTheEditor(lane.s);
}

TEST(DrawPointerChip, ShapePenEscapeHidesItAndBracketsOnlyUpdateItMidDrag) {
    ShapeSurface shape;
    expectEscapeAndBracketKeys(shape.s);
}

TEST(DrawPointerChip, LaneEscapeHidesItAndBracketsOnlyUpdateItMidDrag) {
    LaneSurface lane;
    expectEscapeAndBracketKeys(lane.s);
}

TEST(DrawPointerChip, ShapePenChipFadesInAndOutAsTheDragReadoutsDo) {
    ShapeSurface shape;
    expectFades(shape.s);
}

TEST(DrawPointerChip, LaneChipFadesInAndOutAsTheDragReadoutsDo) {
    LaneSurface lane;
    expectFades(lane.s);
}

TEST(DrawPointerChip, ChangingThePenDropsTheChip) {
    ShapeSurface shape;
    dragBox(shape.s);
    shape.curve.setDrawPen(DrawShape::Line);
    EXPECT_FALSE(shape.s.chip->isShown());
    EXPECT_FALSE(AppTooltipWindow::hoverTipsBlocked());
    LaneSurface lane;
    dragBox(lane.s);
    lane.lane.panel.setDrawShape(DrawShape::Square);
    EXPECT_FALSE(lane.s.chip->isShown());
    lane.s.release();
}

TEST(DrawPointerChip, AFlipGlidesAndLandsAtOnceWithAnimationsOff) {
    const MotionRestore restore;
    for (const bool animations : {true, false}) {
        setAnimationMode(animations ? AnimationMode::full : AnimationMode::off);
        ShapeSurface shape;
        shape.s.chip->animateGlideForTest(true);
        const auto to = dragBox(shape.s);
        const auto first = shape.s.chipBounds().getPosition();
        const juce::Point<float> farRight{(float)shape.s.top().getWidth() - 202.0f, to.y};
        shape.s.drag(farRight, false);
        const auto started = shape.s.chipBounds().getPosition();
        shape.s.chip->stepGlideForTest(400.0);
        const auto landed = shape.s.chipBounds().getPosition();
        EXPECT_LT(landed.x, shape.s.inTop(farRight).x) << "flipped to the pointer's left";
        if (animations)
            EXPECT_EQ(started, first) << "the flip starts where the chip was drawn";
        else
            EXPECT_EQ(started, landed) << "no glide with animations off";
        shape.s.release();
    }
}

// Both surfaces place their chip by placePointerChip: down-right of the pointer by the same side gap.
TEST(DrawPointerChip, LaneAndShapePenFollowTheSamePositionRule) {
    ShapeSurface shape;
    LaneSurface lane;
    const auto shapeTo = dragBox(shape.s);
    const auto laneTo = dragBox(lane.s);
    EXPECT_EQ(shape.s.chipBounds().getX() - shape.s.inTop(shapeTo).x,
              lane.s.chipBounds().getX() - lane.s.inTop(laneTo).x);
    EXPECT_EQ(shape.s.chipBounds().getHeight(), lane.s.chipBounds().getHeight());
    shape.s.release();
    lane.s.release();
}

// A grid message stays where it always was: no pointer chip for it.
TEST(DrawPointerChip, AGridMessageDoesNotFollowThePointer) {
    LaneSurface lane;
    lane.lane.panel.getViewState().snapEnabled = true;
    const auto to = dragBox(lane.s);
    lane.s.drag(to, true);
    EXPECT_TRUE(lane.s.chipText().contains("Grid"));
    EXPECT_FALSE(lane.s.chip->isShown());
    lane.s.release();
}
