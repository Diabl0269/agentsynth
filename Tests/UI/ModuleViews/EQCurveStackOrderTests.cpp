// EQCurveStackOrderTests.cpp -- overlapping band dots stack by what was touched last, not by slot number: the touched
// dot is painted on top and is the one a press on the overlap grabs (bug kind stack-order-by-index).
#include "Modules/FX/ParametricEQModule.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include <cmath>
#include <gtest/gtest.h>
#include <memory>

namespace eq_stack_order_tests {

// Slot 0 (a Bell) and slot 1 (a Notch, so its ring has another colour) a few pixels apart, so their dots overlap.
struct Rig {
    explicit Rig(float secondHz = 1060.0f) {
        for (int b = 0; b < 2; ++b) {
            eq.setBandFreq(b, b == 0 ? 1000.0f : secondHz);
            eq.setBandGain(b, 6.0f);
            eq.setBandEnabled(b, true);
        }
        eq.setBandType(1, synth::eq::BandType::Notch);
        curve = std::make_unique<EQCurveComponent>(eq);
        curve->setBounds(0, 0, 400, 200);
    }

    juce::Point<float> dot(int b) const { return curve->bandPosition(eq.getBandSnapshots()[(size_t)b]); }
    juce::Point<float> between() const { return (dot(0) + dot(1)) * 0.5f; }
    // A point on dot `b`'s disc that the other dot does not reach: its outer side.
    juce::Point<float> clearSideOf(int b) const { return dot(b).translated(b == 0 ? -9.0f : 9.0f, 0.0f); }
    int top() const { return curve->getStackOrder().back(); }

    juce::MouseEvent event(juce::Point<float> p, bool dragged, juce::Point<float> from) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p,
                                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, curve.get(), curve.get(), juce::Time::getCurrentTime(), from,
                                juce::Time::getCurrentTime(), 1, dragged);
    }
    void click(juce::Point<float> at) {
        curve->mouseDown(event(at, false, at));
        curve->mouseUp(event(at, false, at));
    }
    void drag(juce::Point<float> from, juce::Point<float> to) {
        curve->mouseDown(event(from, false, from));
        curve->mouseDrag(event(to, true, from));
        curve->mouseUp(event(to, true, from));
    }

    // The ring pixel at the top of dot `b`, painted with nothing selected.
    juce::Colour ringPixel(int b) {
        curve->setSelectedBand(-1);
        juce::Image image(juce::Image::ARGB, curve->getWidth(), curve->getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        curve->paintEntireComponent(g, true);
        const auto at = dot(b).translated(0.0f, -EQCurveComponent::kHandleRadius);
        return image.getPixelAt((int)at.x, (int)at.y);
    }

    ParametricEQModule eq;
    std::unique_ptr<EQCurveComponent> curve;
};

float colourDistance(juce::Colour a, juce::Colour b) {
    return std::abs(a.getFloatRed() - b.getFloatRed()) + std::abs(a.getFloatGreen() - b.getFloatGreen()) +
           std::abs(a.getFloatBlue() - b.getFloatBlue());
}

} // namespace eq_stack_order_tests

using namespace eq_stack_order_tests;

TEST(EQCurveStackOrder, UntouchedBandsKeepSlotOrderAndAPressOnTheOverlapGrabsTheTopOne) {
    Rig rig;
    EXPECT_EQ(rig.top(), ParametricEQModule::kMaxBands - 1);
    rig.click(rig.between());
    EXPECT_EQ(rig.curve->getSelectedBand(), 1) << "slot 1 starts above slot 0";
}

TEST(EQCurveStackOrder, ADraggedLowerBandEndsOnTopAndGrabsTheOverlap) {
    Rig rig;
    const auto start = rig.clearSideOf(0);
    const auto home = rig.dot(0);
    rig.drag(start, start.translated(0.0f, -30.0f));
    rig.drag(rig.dot(0), home); // and back beside band 1
    EXPECT_EQ(rig.top(), 0);
    rig.curve->setSelectedBand(-1);
    EXPECT_EQ(rig.curve->hitTestBand(rig.between()), 0) << "deselecting leaves it on top";
    EXPECT_EQ(rig.curve->hitTestBand(rig.dot(1)), 0) << "band 0 is drawn over band 1's centre, so it grabs there";
    rig.click(rig.between());
    EXPECT_EQ(rig.curve->getSelectedBand(), 0);

    rig.click(rig.clearSideOf(1)); // touching the other one puts it back on top
    EXPECT_EQ(rig.top(), 1);
    rig.curve->setSelectedBand(-1);
    EXPECT_EQ(rig.curve->hitTestBand(rig.between()), 1);
}

TEST(EQCurveStackOrder, TheTouchedBandIsPaintedOnTop) {
    Rig rig(1000.0f); // exactly under each other
    for (const int band : {0, 1, 0}) {
        rig.curve->setSelectedBand(band);
        const auto pixel = rig.ringPixel(band);
        EXPECT_LT(colourDistance(pixel, rig.curve->getDotRingColourForTest(band)),
                  colourDistance(pixel, rig.curve->getDotRingColourForTest(1 - band)))
            << "band " << band;
    }
}

TEST(EQCurveStackOrder, AKeyboardSelectionPutsTheBandOnTop) {
    Rig rig;
    const auto right = juce::KeyPress(juce::KeyPress::rightKey);
    ASSERT_TRUE(rig.curve->keyPressed(right)); // first band in frequency: slot 0
    ASSERT_EQ(rig.curve->getSelectedBand(), 0);
    EXPECT_EQ(rig.top(), 0);
    ASSERT_TRUE(rig.curve->keyPressed(right));
    EXPECT_EQ(rig.top(), 1);
    ASSERT_TRUE(rig.curve->keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_EQ(rig.top(), 0);
}

TEST(EQCurveStackOrder, AWheelEditPutsTheBandOnTop) {
    Rig rig;
    juce::MouseWheelDetails wheel{};
    wheel.deltaY = 0.2f;
    const auto at = rig.clearSideOf(0);
    rig.curve->mouseWheelMove(rig.event(at, false, at), wheel);
    EXPECT_EQ(rig.top(), 0);
}
