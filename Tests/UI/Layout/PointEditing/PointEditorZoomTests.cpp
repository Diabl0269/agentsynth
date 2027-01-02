// PointEditorZoomTests.cpp -- the zoom every point editor window shares (PointViewZoom, PointZoomView, PointZoomBar)
// and what the curve editor and the EQ curve do with it: the view's own arithmetic, its motion, a drag that scrolls it,
// glides and grid lines under a moving view, and the card that leaves it all to the canvas. The behaviour matrix runs
// the shared edits zoomed in (PointEditorBehaviourMatrixTests.cpp).
#include "../../ModuleViews/CurveEditor/CurveEditorTestHelpers.h"
#include "../ViewportDragFollow.h"
#include "PointEditorMatrixDriver.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/EdgeScrollPump.h"
#include "UI/Layout/PointEditing/PointZoomBar.h"
#include "UI/Layout/PointEditing/PointZoomView.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/FrequencyFineGrid.h"
#include <gtest/gtest.h>

using namespace synth::ui;
using point_matrix::PointDriver;

namespace {

std::unique_ptr<PointDriver> driverFor(const std::string& editor) {
    for (const auto& row : point_matrix::matrixRows())
        if (row.name == editor)
            return row.make();
    return nullptr;
}

juce::MouseWheelDetails notch(float dy) {
    juce::MouseWheelDetails details;
    details.deltaX = 0.0f;
    details.deltaY = dy;
    details.isReversed = false;
    details.isSmooth = false;
    details.isInertial = false;
    return details;
}

juce::MouseEvent eventOn(juce::Component& comp, juce::Point<float> at, int mods = 0) {
    return synth::ui::test::makeCurveMouseEvent(comp, at, juce::ModifierKeys(mods), false, at);
}

juce::KeyPress cmdKey(int code, int more = 0) {
    return juce::KeyPress(code, juce::ModifierKeys(juce::ModifierKeys::commandModifier | more), 0);
}

// What a canvas behind a card gets.
struct Behind : juce::Component {
    int wheels = 0, pinches = 0;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override { ++wheels; }
    void mouseMagnify(const juce::MouseEvent&, float) override { ++pinches; }
};

CurveModel threeDots() {
    CurveModel model(CurveMode::Free);
    model.setNodes({{0.0, 0.5f, false, false},
                    {0.25, 0.2f, true, true},
                    {0.5, 0.6f, true, true},
                    {0.75, 0.4f, true, true},
                    {1.0, 0.5f, false, false}});
    return model;
}

struct ZoomedCurve {
    explicit ZoomedCurve(PointViewZoom view = {}) {
        curve.setBounds(0, 0, 400, 160);
        curve.setModel(threeDots());
        curve.setZoomEnabled(true);
        curve.getZoomView()->setView(view);
    }
    PointZoomView& zoom() { return *curve.getZoomView(); }
    void pick(int node) {
        while (curve.getSelectedIndex() != node)
            ASSERT_GE(curve.selectNodeRelative(1), 0);
    }
    float x(int node) const { return curve.getGeometryForTest().nodePosition(node).x; }
    CurveEditorComponent curve;
};

// A dot of a zoomed editor held by the pointer, for the two rules every drag that scrolls its view keeps.
struct EdgeDrag {
    explicit EdgeDrag(std::string name)
        : editor(std::move(name)) {}
    void grab(float atX) {
        driver = driverFor(editor);
        const int p = driver->movePoint();
        zoom = driver->zoomView(); // switches the zoom on
        driver->pinch(driver->dot(p), 4.0f);
        const auto dot = driver->dot(p);
        if (atX > 0.0f) // pan so that the dot sits there
            zoom->setView(zoom->view().pannedBy((dot.x - atX) / width() * zoom->view().span));
        at = driver->dot(p);
        driver->press(at);
    }
    float width() const { return (float)driver->surface().getWidth(); }
    void to(float x) {
        at.x = x;
        driver->dragTo(at, juce::ModifierKeys::altModifier);
    }
    void frame() { zoom->edgeScrollForTest().frameForTest(); }
    viewport_drag_follow::PressInZone pressInZone() {
        return {[this] { grab(width0 - 8.0f), to(at.x); }, [this] { to(at.x), frame(); }, [this] { to(at.x + 6.0f); },
                [this] { return zoom->view().start; }, [this] { driver->release(at); }};
    }
    viewport_drag_follow::PastWindow pastWindow() {
        return {[this] { grab(0.0f); },
                [this](float past) { to(width() + past); },
                [this] { frame(); },
                [this] { return zoom->view().start; },
                [this] {
                    for (int i = 0; i < driver->points(); ++i)
                        if (driver->selectedDot(i))
                            return driver->dot(i).x >= 0.0f && driver->dot(i).x <= width();
                    return false;
                },
                [this] { driver->release(at); }};
    }
    std::string editor;
    float width0 = (float)driverFor(editor)->surface().getWidth();
    std::unique_ptr<PointDriver> driver;
    PointZoomView* zoom = nullptr;
    juce::Point<float> at;
};

struct ReducedMotion {
    explicit ReducedMotion(bool on) { setReducedMotionForTest(on); }
    ~ReducedMotion() { setReducedMotionForTest(std::nullopt); }
};

} // namespace

TEST(PointEditorZoom, TheViewKeepsTheAnchorAndStaysOnTheAxis) {
    PointViewZoom view;
    EXPECT_TRUE(view.isFit());
    const auto in = view.zoomedAround(0.3, 4.0);
    EXPECT_DOUBLE_EQ(in.zoom(), 4.0);
    EXPECT_NEAR(in.pixelFor(0.3, 10.0, 400.0), 10.0 + 0.3 * 400.0, 1.0e-9);
    EXPECT_NEAR(in.placeFor(in.pixelFor(0.37, 10.0, 400.0), 10.0, 400.0), 0.37, 1.0e-12);
    EXPECT_DOUBLE_EQ(view.zoomedAround(0.0, 1000.0).zoom(), PointViewZoom::kMaxZoom);
    EXPECT_DOUBLE_EQ(in.pannedBy(5.0).end(), 1.0);
    EXPECT_DOUBLE_EQ(in.pannedBy(-5.0).start, 0.0);
    EXPECT_EQ(in.zoomedAround(0.3, 0.01), PointViewZoom{});
    EXPECT_EQ(in.zoomedAround(0.3, 0.0), in) << "a broken gesture event changes nothing";
    EXPECT_EQ(in.zoomedAround(0.3, std::numeric_limits<double>::quiet_NaN()), in);
    // Half way between two views, a place both show at one pixel is still there.
    const auto deep = in.zoomedAround(0.3, 8.0);
    EXPECT_NEAR(in.towards(deep, 0.5).pixelFor(0.3, 0.0, 400.0), 120.0, 1.0e-6);
}

TEST(PointEditorZoom, ADotHeldAtTheEdgeOfAZoomedCurveScrollsTheViewWithIt) {
    for (const char* editor : {"Curve editor (free)", "Curve editor (shape window)", "Mod curve editor"}) {
        const auto driver = driverFor(editor);
        ASSERT_NE(driver, nullptr) << editor;
        EXPECT_EQ(driver->dragToEdge(), "") << editor;
        SCOPED_TRACE(editor);
        EdgeDrag drag(editor);
        viewport_drag_follow::expectPressInZoneHoldsStill(drag.pressInZone());
        viewport_drag_follow::expectPastWindowFollows(drag.pastWindow());
    }
}

TEST(PointEditorZoom, ABandHeldAtTheEdgeOfAZoomedEqScrollsTheViewWithIt) {
    const auto driver = driverFor("EQ curve");
    ASSERT_NE(driver, nullptr);
    EXPECT_EQ(driver->dragToEdge(), "");
    EdgeDrag drag("EQ curve");
    viewport_drag_follow::expectPressInZoneHoldsStill(drag.pressInZone());
    viewport_drag_follow::expectPastWindowFollows(drag.pastWindow());
}

TEST(PointEditorZoom, TheKeysZoomRoundThePickedDotEasedAndAtOnceWithLessMotion) {
    for (const bool reduced : {false, true}) {
        const ReducedMotion motion(reduced);
        ZoomedCurve rig;
        rig.zoom().forceAnimateForTest(true);
        rig.pick(1);
        const float at = rig.x(1);
        ASSERT_TRUE(rig.curve.zoomKeyPressed(cmdKey('='), nullptr));
        if (reduced) {
            EXPECT_FALSE(rig.zoom().isGliding());
            EXPECT_DOUBLE_EQ(rig.zoom().view().zoom(), PointZoomView::kKeyFactor);
        } else {
            EXPECT_TRUE(rig.zoom().view().isFit()) << "it starts from the view that was shown";
            rig.zoom().stepForTest(60.0);
            EXPECT_GT(rig.zoom().view().zoom(), 1.02);
            EXPECT_LT(rig.zoom().view().zoom(), PointZoomView::kKeyFactor - 0.02);
            EXPECT_NEAR(rig.x(1), at, 0.5f) << "the dot stands still on the way";
            ASSERT_TRUE(rig.curve.zoomKeyPressed(cmdKey('='), nullptr)) << "a second press adds up";
            rig.zoom().stepForTest(1000.0);
            EXPECT_NEAR(rig.zoom().view().zoom(), PointZoomView::kKeyFactor * PointZoomView::kKeyFactor, 1.0e-9);
        }
        EXPECT_NEAR(rig.x(1), at, 0.5f);
        ASSERT_TRUE(rig.curve.zoomKeyPressed(cmdKey('0', juce::ModifierKeys::shiftModifier), nullptr));
        rig.zoom().stepForTest(1000.0);
        EXPECT_TRUE(rig.zoom().view().isFit());
        EXPECT_FALSE(rig.curve.zoomKeyPressed(cmdKey('0'), nullptr)) << "Cmd+0 stays the app's";
    }
}

TEST(PointEditorZoom, TheKeysFollowARebinding) {
    ShortcutManager shortcuts;
    shortcuts.setBinding("pointEditorZoomFit", juce::KeyPress('k', juce::ModifierKeys::commandModifier, 0));
    ZoomedCurve rig({0.25, 0.25});
    EXPECT_FALSE(rig.curve.zoomKeyPressed(cmdKey('0', juce::ModifierKeys::shiftModifier), &shortcuts));
    EXPECT_TRUE(rig.curve.zoomKeyPressed(cmdKey('k'), &shortcuts));
    EXPECT_TRUE(rig.zoom().view().isFit());
}

TEST(PointEditorZoom, TheScrollDirectionSettingTurnsTheWheelRound) {
    ZoomedCurve rig({0.25, 0.25});
    setPointZoomScrollInverted(true);
    rig.curve.mouseWheelMove(eventOn(rig.curve, {200.0f, 80.0f}, juce::ModifierKeys::commandModifier), notch(0.25f));
    setPointZoomScrollInverted(false);
    EXPECT_LT(rig.zoom().view().zoom(), 4.0);
}

TEST(PointEditorZoom, ACardLeavesCmdWheelAndThePinchToTheCanvas) {
    Behind canvas;
    canvas.setBounds(0, 0, 800, 400);
    CurveEditorComponent curve;
    curve.setBounds(0, 0, 400, 160);
    curve.setModel(threeDots());
    canvas.addAndMakeVisible(curve);
    curve.mouseWheelMove(eventOn(curve, {100.0f, 60.0f}, juce::ModifierKeys::commandModifier), notch(0.25f));
    curve.mouseMagnify(eventOn(curve, {100.0f, 60.0f}), 1.2f);
    EXPECT_EQ(canvas.wheels, 1);
    EXPECT_EQ(canvas.pinches, 1);
}

TEST(PointEditorZoom, AGlidingDotAndAHeldBoxGoWithAMovingView) {
    ZoomedCurve rig;
    rig.curve.getPointTweenForTest().forceAnimateForTest(true);
    rig.pick(2);
    rig.curve.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::altModifier, 0));
    rig.curve.getPointTweenForTest().stepForTest(40.0);
    const auto drawn = [&] { return rig.curve.getDrawnDotsForTest()[2].pos.x; };
    const float before = drawn(), rest = rig.x(2);
    const PointViewZoom view{0.25, 0.5};
    rig.zoom().setView(view);
    EXPECT_NEAR(rig.x(2) - drawn(), (rest - before) * 2.0f, 0.6f)
        << "the part of the glide still to go is as wide on the axis as it was";

    // A box held while the view moves keeps the place it was pressed at.
    const auto geometry = rig.curve.getGeometryForTest();
    const juce::Point<float> press(geometry.nodePosition(1).x + 20.0f, 4.0f);
    rig.curve.mouseDown(synth::ui::test::curveLeftClick(rig.curve, press));
    rig.curve.mouseDrag(synth::ui::test::curveLeftDrag(rig.curve, {press.x + 60.0f, 120.0f}, press));
    const double place = view.placeFor(press.x, geometry.getAxisArea().getX(), geometry.getAxisArea().getWidth());
    rig.zoom().setView({0.15, 0.5});
    rig.curve.mouseDrag(synth::ui::test::curveLeftDrag(rig.curve, {395.0f, 158.0f}, press));
    rig.curve.mouseUp(synth::ui::test::curveLeftClick(rig.curve, {395.0f, 158.0f}));
    EXPECT_GT(place, 0.25);
    EXPECT_EQ(rig.curve.getSelectedIndices(), (std::vector<int>{2}))
        << "the dot left of where the box was pressed is not in it";
}

TEST(PointEditorZoom, AnUndoOutsideTheViewBringsItsDotIntoView) {
    ZoomedCurve rig;
    auto moved = rig.curve.getModel();
    moved.setNodes({{0.0, 0.5f, false, false},
                    {0.25, 0.2f, true, true},
                    {0.5, 0.6f, true, true},
                    {0.75, 0.9f, true, true},
                    {1.0, 0.5f, false, false}});
    rig.zoom().setView({0.1, 0.25});
    rig.curve.setModel(moved, true);
    const auto& view = rig.zoom().view();
    EXPECT_DOUBLE_EQ(view.span, 0.25);
    EXPECT_GT(rig.x(3), 10.0f);
    EXPECT_LT(rig.x(3), 390.0f);

    rig.zoom().setView({0.1, 0.25});
    rig.curve.setModel(threeDots());
    EXPECT_DOUBLE_EQ(rig.zoom().view().start, 0.1) << "a change from elsewhere leaves the view alone";
}

TEST(PointEditorZoom, TheGridGetsFinerLinesOnlyWhereTheyHaveRoom) {
    for (const double pxPerOctave : {40.0, 200.0, 2000.0, 20000.0}) {
        const auto lines = fineFrequencyLines(900.0, 1300.0, pxPerOctave);
        double lastLabel = -1.0;
        for (const auto& line : lines) {
            EXPECT_GE(line.alpha, 0.0f);
            EXPECT_LE(line.alpha, 1.0f);
            if (line.labelAlpha <= 0.0f)
                continue;
            const double x = std::log2(line.hz / 20.0) * pxPerOctave;
            if (lastLabel >= 0.0)
                EXPECT_GT(std::abs(x - lastLabel), 20.0) << line.label << " at " << pxPerOctave;
            lastLabel = x;
        }
    }
    EXPECT_GT(fineFrequencyLines(900.0, 1300.0, 20000.0).size(), fineFrequencyLines(900.0, 1300.0, 40.0).size());
}

TEST(PointEditorZoom, TheBarShowsOnlyWhileZoomedAndADragOnItPans) {
    ZoomedCurve rig;
    PointZoomBar bar;
    bar.attachTo(rig.zoom());
    bar.placeUnder({0, 0, 400, 160});
    EXPECT_FALSE(bar.isShown());
    rig.zoom().setView({0.25, 0.25});
    EXPECT_TRUE(bar.isShown());
    EXPECT_DOUBLE_EQ(bar.getBar().getCurrentRangeStart(), 0.25);
    EXPECT_DOUBLE_EQ(bar.getBar().getCurrentRangeSize(), 0.25);
    bar.getBar().setCurrentRange({0.5, 0.75}, juce::sendNotificationSync);
    EXPECT_DOUBLE_EQ(rig.zoom().view().start, 0.5);
    rig.zoom().setView({});
    EXPECT_FALSE(bar.isShown());
}
