// Corners and smooth points in the curve editor (setCornersEditable): the C key, the point's menu, typing a position,
// and the pens that follow the mouse writing them.
#include "CurveEditorTestHelpers.h"
#include "Modules/Lfo/LfoCustomWave.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDrawStroke.h"
#include "UI/Timeline/AutomationLanes/PointReadout/PointValueField.h"
#include <gtest/gtest.h>

using namespace synth::ui;
using synth::LfoCustomWave;

namespace {

struct Editor {
    CurveEditorComponent curve;
    int gestures = 0;
    explicit Editor(bool corners = true) {
        curve.setSize(400, 200);
        curve.setCornersEditable(corners);
        LfoCustomWave wave;
        wave.points = {{0, 0, 0}, {0.3f, 0.9f, 0.4f}, {0.7f, 0.2f, 0}, {1, 1, 0}};
        curve.setModel(curveModelFromWave(wave));
        curve.onGestureEnd = [this] { ++gestures; };
    }
    bool press(int code) { return curve.keyPressed(juce::KeyPress(code)); }
    void choose(int index) {
        curve.clearSelection();
        for (int i = 0; i <= index; ++i)
            press(juce::KeyPress::rightKey);
        ASSERT_EQ(curve.getSelectedIndex(), index);
    }
    std::vector<juce::PopupMenu::Item> menu() {
        std::vector<juce::PopupMenu::Item> items;
        const auto made = curve.makePointMenu();
        for (juce::PopupMenu::MenuItemIterator it(made); it.next();)
            items.push_back(it.getItem());
        return items;
    }
};

} // namespace

TEST(CurveEditorCorners, CTurnsThePointSmoothInOneGestureAndTakesTheBendBesideItAway) {
    Editor e;
    e.choose(1);
    EXPECT_TRUE(e.press('c'));
    EXPECT_TRUE(e.curve.getModel().getNode(1).smooth);
    EXPECT_EQ(e.curve.getModel().getBend(1), 0.0f);
    EXPECT_EQ(e.gestures, 1);
    EXPECT_TRUE(e.press('c'));
    EXPECT_FALSE(e.curve.getModel().getNode(1).smooth);
}

TEST(CurveEditorCorners, AnEndPointStaysACornerAndAnEditorWithoutCornersIgnoresTheKey) {
    Editor e;
    e.choose(0);
    e.press('c');
    EXPECT_FALSE(e.curve.getModel().getNode(0).smooth);
    EXPECT_EQ(e.gestures, 0);
    Editor plain(false);
    plain.choose(1);
    EXPECT_FALSE(plain.press('c'));
    EXPECT_FALSE(plain.curve.getModel().getNode(1).smooth);
}

TEST(CurveEditorCorners, ThePointMenuTicksItsKindAndEveryRowWorks) {
    Editor e;
    e.choose(2);
    auto items = e.menu();
    ASSERT_EQ(items.size(), 6u);
    EXPECT_EQ(items[0].text, "Corner");
    EXPECT_TRUE(items[0].isTicked);
    EXPECT_EQ(items[1].text, "Smooth");
    EXPECT_TRUE(items[2].isSeparator);
    EXPECT_EQ(items[3].text, "Type its position...");
    EXPECT_TRUE(items[4].isSeparator);
    EXPECT_EQ(items[5].text, "Delete");
    items[1].action();
    EXPECT_TRUE(e.curve.getModel().getNode(2).smooth);
    EXPECT_TRUE(e.menu()[1].isTicked);
    e.menu()[5].action();
    EXPECT_EQ(e.curve.getModel().getNumNodes(), 3);
}

TEST(CurveEditorCorners, ATypedPositionMovesThePointInOneGestureAndAWrongOneStaysOpen) {
    Editor e;
    e.choose(1);
    e.curve.typePointPosition();
    PointValueField* field = nullptr;
    for (auto* child : e.curve.getChildren())
        if (auto* found = dynamic_cast<PointValueField*>(child))
            field = found;
    ASSERT_NE(field, nullptr);
    EXPECT_EQ(field->getText(), "-0.4, 0.8") << "-1 to 1 both ways, as a formula has them";
    field->setText("0.5", juce::dontSendNotification);
    field->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    EXPECT_TRUE(field->isOpen()) << "one number is not a place";
    EXPECT_EQ(e.gestures, 0);
    field->setText("-0.5, 0", juce::dontSendNotification);
    field->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    EXPECT_NEAR(e.curve.getModel().getNode(1).x, 0.25, 1e-4);
    EXPECT_NEAR(e.curve.getModel().getNode(1).y, 0.5, 1e-4);
    EXPECT_EQ(e.gestures, 1);
}

TEST(CurveEditorCorners, TheFreePenRoundsWhatIsRoundAndKeepsACornerSharp) {
    ShapeDrawStroke stroke;
    stroke.shape = DrawShape::Free;
    stroke.roundsPoints = true;
    for (int i = 0; i <= 120; ++i) {
        const float x = (float)i / 120.0f;
        // One hump, then a sharp V.
        stroke.freehand.push_back(
            {x, x < 0.5f ? 0.2f + 0.6f * std::sin(x * juce::MathConstants<float>::twoPi) : 0.2f + std::abs(x - 0.75f)});
    }
    LfoCustomWave flat;
    flat.points = {{0, 0.5f, 0}, {1, 0.5f, 0}};
    const auto drawn = commitOnCurve(flat, stroke).curve;
    EXPECT_LE(drawn.points.size(), 20u);
    bool smoothHump = false, sharpValley = false;
    for (const auto& p : drawn.points) {
        smoothHump = smoothHump || (p.smooth && std::abs(p.x - 0.25f) < 0.1f);
        sharpValley = sharpValley || (!p.smooth && std::abs(p.x - 0.75f) < 0.03f);
        EXPECT_EQ(p.bend, 0.0f);
    }
    EXPECT_TRUE(smoothHump);
    EXPECT_TRUE(sharpValley);
}

TEST(CurveEditorCorners, TheStepsPenHoldsEachCellAndLeavesTheRestAlone) {
    ShapeDrawStroke stroke;
    stroke.shape = DrawShape::Steps;
    stroke.cycleWidth = 1.0 / 8;
    stroke.freehand = {{0.26f, 0.9f}, {0.30f, 0.8f}, {0.70f, 0.1f}};
    LfoCustomWave ramp;
    ramp.points = {{0, 0, 0}, {1, 1, 0}};
    const auto drawn = commitOnCurve(ramp, stroke).curve;
    EXPECT_NEAR(drawn.evaluate(0.27f), 0.8f, 1e-4f) << "the last level the pen had in the cell";
    EXPECT_NEAR(drawn.evaluate(0.37f), 0.8f, 1e-4f);
    EXPECT_NEAR(drawn.evaluate(0.65f), 0.1f, 1e-4f);
    EXPECT_NEAR(drawn.evaluate(0.1f), 0.1f, 1e-3f);
    EXPECT_NEAR(drawn.evaluate(0.9f), 0.9f, 1e-3f);
    EXPECT_GT(drawn.evaluate(0.45f), 0.1f) << "a fast hand's skipped cells step between";
    EXPECT_LT(drawn.evaluate(0.45f), 0.8f);
}

TEST(CurveEditorCorners, ACrowdedCurveIsDrawnAsItsLineWithoutDotsOrBendHandles) {
    // A dot or handle is an outline round an empty middle; the bare line never leaves its own column's few pixels.
    const auto inkPerColumn = [](int points) {
        Editor e;
        LfoCustomWave wave;
        for (int i = 0; i <= points; ++i)
            wave.points.push_back({(float)i / (float)points, 0.5f, 0.0f});
        e.curve.setModel(curveModelFromWave(wave));
        const auto image = e.curve.createComponentSnapshot(e.curve.getLocalBounds());
        const int off = e.curve.getHeight() / 2 + 3; // just past the line, where only a dot or a handle reaches
        int ink = 0;
        for (int x = 0; x < image.getWidth(); ++x)
            ink += image.getPixelAt(x, off) != image.getPixelAt(x, off + 12) ? 1 : 0;
        return ink;
    };
    EXPECT_GT(inkPerColumn(8), 20);
    EXPECT_LT(inkPerColumn(200), 20);
}
