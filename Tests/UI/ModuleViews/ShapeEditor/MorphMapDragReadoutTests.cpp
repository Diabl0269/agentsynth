// MorphMapDragReadoutTests.cpp -- the value readout a press on the morph map shows ("Morph X 0.42"), through real mouse
// events delivered to the map's own window: a slider, the cursor and a dot show it while held and let it go on release,
// a key step shows it for a moment, it holds the app's hover tips off exactly while it is up, and its fade runs the
// popups' 160 ms in and 110 ms out.
#include "../../../TestWait.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "ShapeEditorTestHelpers.h"
#include "TestMode/TestModeInput.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

class MorphReadoutNative : public NeedsDisplayTest {
protected:
    void SetUp() override {
        NeedsDisplayTest::SetUp();
        if (IsSkipped())
            return;
        previousOrder_ = juce::ComponentPeer::ignoreWindowOrderForHitTests;
        juce::ComponentPeer::ignoreWindowOrderForHitTests = true;
        previousMode_ = animationMode();
        setAnimationMode(AnimationMode::off); // the fade lands at once; the fade test sets its own mode
        rig_ = std::make_unique<ShapeRig>();
        map_ = std::make_unique<MorphMap>();
        map_->setSize(252, 150);
        controller_ = std::make_unique<ShapeMapController>(*map_, *rig_->adapter);
        controller_->refresh();
        map_->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        map_->setVisible(true);
    }
    void TearDown() override {
        controller_.reset();
        map_.reset();
        rig_.reset();
        if (IsSkipped())
            return;
        setAnimationMode(previousMode_);
        juce::ComponentPeer::ignoreWindowOrderForHitTests = previousOrder_;
        clearSyntheticPointer();
    }

    void mouse(juce::Point<float> at, bool down) {
        juce::String error;
        ASSERT_TRUE(synth::testmode::sendMouse({map_.get(), at.roundToInt(), {}, down}, error)) << error;
    }
    MorphMap& map() { return *map_; }

    std::unique_ptr<ShapeRig> rig_;
    std::unique_ptr<MorphMap> map_;
    std::unique_ptr<ShapeMapController> controller_;
    bool previousOrder_ = false;
    AnimationMode previousMode_ = AnimationMode::followSystem;
};

} // namespace

// The Morph X slider's dot: pressed, a box names the value; dragged, it follows the pointer's value; released, it goes.
TEST_F(MorphReadoutNative, PressingTheXSliderDotShowsMorphXWithItsValueAndReleaseHidesIt) {
    EXPECT_TRUE(map().getDragReadoutText().isEmpty());
    const auto strip = map().getStripBounds(MorphMap::Axis::X);
    const auto at = [&](float t) {
        return juce::Point<float>(strip.getX() + strip.getWidth() * t, strip.getCentreY());
    };
    mouse(at(0.5f), true);
    EXPECT_EQ(map().getDragReadoutText(), "Morph X 0.50");
    EXPECT_FLOAT_EQ(map().getDragReadoutAlpha(), 1.0f);
    mouse(at(0.25f), true);
    EXPECT_EQ(map().getDragReadoutText(), "Morph X " + juce::String(map().getCursor().x, 2));
    EXPECT_NEAR(map().getCursor().x, 0.25f, 0.01f);
    mouse(at(0.25f), false);
    EXPECT_TRUE(map().getDragReadoutText().isEmpty()) << "the readout outlived the release";
    EXPECT_FLOAT_EQ(map().getDragReadoutAlpha(), 0.0f);
}

TEST_F(MorphReadoutNative, PressingTheYSliderDotShowsMorphY) {
    const auto strip = map().getStripBounds(MorphMap::Axis::Y);
    const auto at = juce::Point<float>(strip.getCentreX(), strip.getY() + strip.getHeight() * 0.75f);
    mouse(at, true);
    EXPECT_NEAR(map().getCursor().y, 0.75f, 0.01f);
    EXPECT_EQ(map().getDragReadoutText(), "Morph Y " + juce::String(map().getCursor().y, 2));
    mouse(at, false);
    EXPECT_TRUE(map().getDragReadoutText().isEmpty());
}

TEST_F(MorphReadoutNative, PressingTheCursorAndADotEachShowTheirValues) {
    mouse(map().getCursorCentre(), true);
    EXPECT_EQ(map().getDragReadoutText(), "Morph X 0.50, Morph Y 0.50");
    mouse(map().getCursorCentre(), false);
    EXPECT_TRUE(map().getDragReadoutText().isEmpty());

    const auto dot = map().getDotCentre(0);
    mouse(dot, true);
    const auto& d = map().getDots()[0];
    EXPECT_EQ(map().getDragReadoutText(), d.name + " X " + juce::String(d.x, 2) + ", Y " + juce::String(d.y, 2));
    mouse(dot + juce::Point<float>(20.0f, 10.0f), true);
    EXPECT_EQ(map().getDragReadoutText(), map().getDots()[0].name + " X " + juce::String(map().getDots()[0].x, 2) +
                                              ", Y " + juce::String(map().getDots()[0].y, 2))
        << "the readout follows the dragged dot";
    mouse(dot, false);
    EXPECT_TRUE(map().getDragReadoutText().isEmpty());
}

// juce hides a tip on a press, but a pointer that rests on another component within half a second gets that one's tip
// at once; the readout is the gesture's one tip, so the hover tips are held off while it is up and not a moment longer.
TEST_F(MorphReadoutNative, TheReadoutHoldsHoverTipsOffWhileItIsUpAndGivesThemBack) {
    ASSERT_FALSE(AppTooltipWindow::hoverTipsBlocked());
    const auto thumb = map().getStripBounds(MorphMap::Axis::X).getCentre();
    mouse(thumb, true);
    mouse(thumb + juce::Point<float>(5.0f, 0.0f), true);
    EXPECT_TRUE(AppTooltipWindow::hoverTipsBlocked());
    mouse(thumb, false);
    EXPECT_FALSE(AppTooltipWindow::hoverTipsBlocked());

    mouse(thumb, true); // and a map taken down mid-press gives the count back too
    ASSERT_TRUE(AppTooltipWindow::hoverTipsBlocked());
    controller_.reset();
    map_.reset();
    EXPECT_FALSE(AppTooltipWindow::hoverTipsBlocked()) << "a destroyed map left every tooltip in the app blocked";
}

// The keyboard reports through the same gesture callbacks, so a step shows the readout too; it has no release, so it
// goes by itself a moment after the last step.
TEST_F(MorphReadoutNative, AKeyStepOnASliderShowsTheReadoutAndItGoesByItself) {
    auto* stop = map().getStripStop(MorphMap::Axis::X);
    ASSERT_NE(stop, nullptr);
    juce::String error;
    bool handled = false;
    ASSERT_TRUE(synth::testmode::pressKey(map(), juce::KeyPress(juce::KeyPress::rightKey), handled, error)) << error;
    // Focus calls do nothing without a native window focus, so the stop gets the key directly.
    EXPECT_TRUE(stop->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(map().getDragReadoutText(), "Morph X " + juce::String(map().getCursor().x, 2));
    EXPECT_TRUE(map().isDragReadoutShown());
    EXPECT_TRUE(AppTooltipWindow::hoverTipsBlocked());
    EXPECT_TRUE(synth::test::waitUntil([&] { return !map().isDragReadoutShown(); }, 3000))
        << "the key readout never went";
    EXPECT_FALSE(AppTooltipWindow::hoverTipsBlocked());
    EXPECT_TRUE(map().getDragReadoutText().isEmpty());
}

// The popups' numbers: 160 ms in, 110 ms out; the text stays through the fade-out so the box keeps drawing.
TEST_F(MorphReadoutNative, TheReadoutFadesInOver160MsAndOutOver110Ms) {
    setAnimationMode(AnimationMode::full);
    MorphMap::setAnimateOffScreenForTest(true);
    ShownFade::setAnimateOffScreenForTest(true);
    const auto thumb = map().getStripBounds(MorphMap::Axis::X).getCentre();
    mouse(thumb, true);
    EXPECT_LT(map().getDragReadoutAlpha(), 1.0f);
    map().stepReadoutForTest(80.0);
    EXPECT_GT(map().getDragReadoutAlpha(), 0.0f);
    EXPECT_LT(map().getDragReadoutAlpha(), 1.0f);
    map().stepReadoutForTest(200.0);
    EXPECT_FLOAT_EQ(map().getDragReadoutAlpha(), 1.0f);
    mouse(thumb, false);
    EXPECT_FALSE(map().isDragReadoutShown());
    EXPECT_TRUE(map().getDragReadoutText().isNotEmpty()) << "the text goes with the fade, not before it";
    map().stepReadoutForTest(60.0);
    EXPECT_GT(map().getDragReadoutAlpha(), 0.0f);
    map().stepReadoutForTest(200.0);
    EXPECT_FLOAT_EQ(map().getDragReadoutAlpha(), 0.0f);
    EXPECT_TRUE(map().getDragReadoutText().isEmpty());
    ShownFade::setAnimateOffScreenForTest(false);
    MorphMap::setAnimateOffScreenForTest(false);
}

// The box stays inside the map (the paint clips to it), even for a slider at its far end.
TEST_F(MorphReadoutNative, TheReadoutBoxStaysInsideTheMapAtEveryEnd) {
    for (const auto axis : {MorphMap::Axis::X, MorphMap::Axis::Y}) {
        const auto strip = map().getStripBounds(axis);
        for (const float t : {0.0f, 1.0f}) {
            const auto at = axis == MorphMap::Axis::X
                                ? juce::Point<float>(strip.getX() + strip.getWidth() * t, strip.getCentreY())
                                : juce::Point<float>(strip.getCentreX(), strip.getY() + strip.getHeight() * t);
            mouse(at, true);
            EXPECT_EQ(map().getDragReadoutAlpha(), 1.0f);
            EXPECT_TRUE(map().getLocalBounds().toFloat().contains(map().getDragReadoutBoxForTest()))
                << (axis == MorphMap::Axis::X ? "X " : "Y ") << t;
            mouse(at, false);
        }
    }
}
