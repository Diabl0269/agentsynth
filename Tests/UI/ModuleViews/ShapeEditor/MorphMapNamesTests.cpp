// MorphMapNamesTests.cpp -- the screen-reader names of the morph map's dots, and the value readout a press on the map
// shows
// ("0.42" for a slider, "X: 0.40, Y: 0.62" for the cursor or a dot, beside the map; real mouse events).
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

// Regression test for FRO1297: a dot's screen-reader name said only its shape and coordinates, never which dot of how
// many it was; keyboard-reach (screen-reader half).
TEST(MorphMapNames, EveryDotIsNamedByItsPlaceInTheListItsShapeAndItsPosition) {
    ShapeRig shapes;
    MorphMap map;
    ShapeMapController controller{map, *shapes.adapter};
    map.setSize(252, 150);
    controller.refresh();
    ASSERT_EQ(map.getNumDots(), 3);
    EXPECT_EQ(map.getDotStop(0)->getTitle(), "Dot 1 of 3, shape ah, position X 20%, Y 25%");
    EXPECT_EQ(map.getDotStop(1)->getTitle(), "Dot 2 of 3, shape ee, position X 80%, Y 25%");
    EXPECT_EQ(map.getDotStop(2)->getTitle(), "Dot 3 of 3, shape oo, position X 50%, Y 80%");

    auto dots = map.getDots();
    dots.insert(dots.begin() + 1, {"mid", 0.5f, 0.25f, std::nullopt});
    map.setDots(dots);
    EXPECT_EQ(map.getDotStop(1)->getTitle(), "Dot 2 of 4, shape mid, position X 50%, Y 25%");
    EXPECT_EQ(map.getDotStop(3)->getTitle(), "Dot 4 of 4, shape oo, position X 50%, Y 80%") << "later dots renumber";

    EXPECT_TRUE(map.getDotStop(0)->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(map.getDotStop(0)->getTitle(), "Dot 1 of 4, shape ah, position X 22%, Y 25%") << "a move renames the dot";
}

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
        // The readout is a child of the map's window, beside the map, so the map sits inside a larger one.
        host_ = std::make_unique<juce::Component>();
        host_->setSize(700, 500);
        host_->addAndMakeVisible(*map_);
        map_->setTopLeftPosition(200, 150);
        host_->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        host_->setVisible(true);
        // A test that destroys the map mid-press leaves the shared mouse source believing a button is down, which turns
        // the next test's first press into a drag; a release on this map gives it back.
        mouse(map_->getLocalBounds().toFloat().getCentre(), false);
    }
    void TearDown() override {
        controller_.reset();
        map_.reset();
        host_.reset();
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
    std::unique_ptr<juce::Component> host_;
    std::unique_ptr<MorphMap> map_;
    std::unique_ptr<ShapeMapController> controller_;
    bool previousOrder_ = false;
    AnimationMode previousMode_ = AnimationMode::followSystem;
};

} // namespace

// The Morph X slider's dot: pressed, a box names the value; dragged, it follows the pointer's value; released, it goes.
TEST_F(MorphReadoutNative, PressingTheXSliderDotShowsItsValueAndReleaseHidesIt) {
    EXPECT_TRUE(map().getDragReadoutText().isEmpty());
    const auto strip = map().getStripBounds(MorphMap::Axis::X);
    const auto at = [&](float t) {
        return juce::Point<float>(strip.getX() + strip.getWidth() * t, strip.getCentreY());
    };
    mouse(at(0.5f), true);
    EXPECT_EQ(map().getDragReadoutText(), "0.50");
    EXPECT_FLOAT_EQ(map().getDragReadoutAlpha(), 1.0f);
    mouse(at(0.25f), true);
    EXPECT_EQ(map().getDragReadoutText(), juce::String(map().getCursor().x, 2));
    EXPECT_NEAR(map().getCursor().x, 0.25f, 0.01f);
    mouse(at(0.25f), false);
    EXPECT_TRUE(map().getDragReadoutText().isEmpty()) << "the readout outlived the release";
    EXPECT_FLOAT_EQ(map().getDragReadoutAlpha(), 0.0f);
}

TEST_F(MorphReadoutNative, PressingTheYSliderDotShowsItsValue) {
    const auto strip = map().getStripBounds(MorphMap::Axis::Y);
    const auto at = juce::Point<float>(strip.getCentreX(), strip.getY() + strip.getHeight() * 0.75f);
    mouse(at, true);
    EXPECT_NEAR(map().getCursor().y, 0.75f, 0.01f);
    EXPECT_EQ(map().getDragReadoutText(), juce::String(map().getCursor().y, 2));
    mouse(at, false);
    EXPECT_TRUE(map().getDragReadoutText().isEmpty());
}

TEST_F(MorphReadoutNative, PressingTheCursorAndADotEachShowTheirValues) {
    mouse(map().getCursorCentre(), true);
    EXPECT_EQ(map().getDragReadoutText(), "X: 0.50, Y: 0.50");
    mouse(map().getCursorCentre(), false);
    EXPECT_TRUE(map().getDragReadoutText().isEmpty());

    const auto dot = map().getDotCentre(0);
    mouse(dot, true);
    const auto& d = map().getDots()[0];
    EXPECT_EQ(map().getDragReadoutText(), "X: " + juce::String(d.x, 2) + ", Y: " + juce::String(d.y, 2));
    mouse(dot + juce::Point<float>(20.0f, 10.0f), true);
    EXPECT_EQ(map().getDragReadoutText(),
              "X: " + juce::String(map().getDots()[0].x, 2) + ", Y: " + juce::String(map().getDots()[0].y, 2))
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
    EXPECT_EQ(map().getDragReadoutText(), juce::String(map().getCursor().x, 2));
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

// Guard for the bug kind readout-covers-subject: every readout case (both sliders, the cursor, every dot, key
// steps), at every corner, at the card's and the shapes window's map size, with the map mid-window and in each corner
// of it: the box covers no part of the map (so no dot or thumb) and stays inside the window.
TEST_F(MorphReadoutNative, TheReadoutNeverCoversTheMapAndStaysInTheWindow) {
    const auto check = [&](const juce::String& what) {
        const auto box = map().getDragReadoutBounds();
        ASSERT_FALSE(box.isEmpty()) << what;
        EXPECT_FALSE(box.intersects(map().getLocalBounds().toFloat())) << what << " covers the map: " << box.toString();
        EXPECT_TRUE(map().getLocalArea(host_.get(), host_->getLocalBounds()).toFloat().contains(box))
            << what << " leaves the window: " << box.toString();
    };
    for (const auto size : {juce::Point<int>(252, 150), juce::Point<int>(420, 300)}) {
        map().setSize(size.x, size.y);
        const int right = host_->getWidth() - size.x, bottom = host_->getHeight() - size.y;
        for (const auto at :
             {juce::Point<int>(right / 2, bottom / 2), juce::Point<int>(0, 0), juce::Point<int>(right, 0),
              juce::Point<int>(0, bottom), juce::Point<int>(right, bottom)}) {
            map().setTopLeftPosition(at);
            const auto where = " size " + size.toString() + " at " + at.toString();
            for (const auto axis : {MorphMap::Axis::X, MorphMap::Axis::Y}) {
                const auto strip = map().getStripBounds(axis);
                for (const float t : {0.0f, 0.5f, 1.0f}) {
                    const auto p = axis == MorphMap::Axis::X
                                       ? juce::Point<float>(strip.getX() + strip.getWidth() * t, strip.getCentreY())
                                       : juce::Point<float>(strip.getCentreX(), strip.getY() + strip.getHeight() * t);
                    mouse(p, true);
                    check((axis == MorphMap::Axis::X ? "slider X" : "slider Y") + where);
                    mouse(p, false);
                }
            }
            for (int item = -1; item < map().getNumDots(); ++item) {
                const auto from = item < 0 ? map().getCursorCentre() : map().getDotCentre(item);
                mouse(from, true);
                for (const auto corner : {juce::Point<float>(0, 0), juce::Point<float>(1, 0), juce::Point<float>(0, 1),
                                          juce::Point<float>(1, 1)}) {
                    mouse(map().toPixels(corner.x, corner.y), true);
                    check("item " + juce::String(item) + where);
                }
                mouse(from, true);
                mouse(from, false);
            }
            for (auto* stop : {map().getCursorStop(), map().getDotStop(0), map().getStripStop(MorphMap::Axis::X),
                               map().getStripStop(MorphMap::Axis::Y)}) {
                stop->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
                stop->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
                check("key step on " + stop->getTitle() + where);
            }
        }
    }
}

// A control beside the map is not covered either: the readout takes another side.
TEST_F(MorphReadoutNative, TheReadoutAvoidsAControlBesideTheMap) {
    juce::Component neighbour;
    neighbour.setBounds(map().getRight(), 0, 200, host_->getHeight());
    host_->addAndMakeVisible(neighbour);
    for (const auto at : {map().getCursorCentre(), map().getDotCentre(0), map().getDotCentre(1)}) {
        mouse(at, true);
        const auto box = host_->getLocalArea(&map(), map().getDragReadoutBounds());
        EXPECT_FALSE(box.intersects(neighbour.getBounds().toFloat())) << box.toString();
        EXPECT_FALSE(box.intersects(map().getBounds().toFloat())) << box.toString();
        mouse(at, false);
    }
}
