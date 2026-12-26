// The no-pop check's classification: a change that shows up partway first is an animation, one that is complete in the
// first frame that shows it is a pop.

#include "TestMode/TestModePopWatch.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

using synth::testmode::CaptureWindow;
using synth::testmode::classifyPop;
using synth::testmode::ignoreMovedFocusRing;

namespace {

constexpr int kW = 100;
constexpr int kH = 40;

juce::Image blank() {
    juce::Image image(juce::Image::ARGB, kW, kH, true, juce::SoftwareImageType());
    juce::Graphics(image).fillAll(juce::Colours::black);
    return image;
}

// A black picture with a white bar `width` pixels wide from x 10.
juce::Image withBar(int width, int x = 10) {
    auto image = blank();
    juce::Graphics g(image);
    g.setColour(juce::Colours::white);
    g.fillRect(x, 10, width, 20);
    return image;
}

// A black picture with a bar of `colour` (the shape stays, only the colour changes) and a second bar that slides.
juce::Image withColouredBar(juce::Colour colour, int slideWidth = 0) {
    auto image = blank();
    juce::Graphics g(image);
    g.setColour(colour);
    g.fillRect(10, 10, 60, 20);
    g.setColour(juce::Colours::white);
    g.fillRect(75, 10, slideWidth, 20);
    return image;
}

} // namespace

TEST(TestModePopWatch, AFadeShowsPartOfTheChangeInItsFirstFrame) {
    const auto v = classifyPop(blank(), {withBar(20), withBar(60), withBar(80)}, withBar(80), {});
    EXPECT_TRUE(v.changed);
    EXPECT_FALSE(v.pop);
    EXPECT_EQ(v.firstFrame, 0);
    EXPECT_EQ(v.regionPixels, 80 * 20);
    EXPECT_EQ(v.region, juce::Rectangle<int>(10, 10, 80, 20));
    EXPECT_EQ(v.intermediateFrames, 2);
}

TEST(TestModePopWatch, ASlideShowsTheOldPlaceBeforeTheNewOne) {
    // The bar moves from x 10 to x 60: the middle frame has it half way.
    const auto v =
        classifyPop(withBar(20, 10), {withBar(20, 30), withBar(20, 45), withBar(20, 60)}, withBar(20, 60), {});
    EXPECT_TRUE(v.changed);
    EXPECT_FALSE(v.pop);
}

TEST(TestModePopWatch, AFirstChangedFrameThatAlreadyEqualsTheFinalOneIsAPop) {
    const auto v = classifyPop(blank(), {blank(), withBar(80), withBar(80)}, withBar(80), {});
    EXPECT_TRUE(v.changed);
    EXPECT_TRUE(v.pop);
    EXPECT_EQ(v.firstFrame, 1);
    EXPECT_EQ(v.intermediateFrames, 0);
}

TEST(TestModePopWatch, AChangeNoCapturedFrameShowsIsAPop) {
    const auto v = classifyPop(blank(), {blank()}, withBar(80), {});
    EXPECT_TRUE(v.changed);
    EXPECT_TRUE(v.pop);
    EXPECT_EQ(v.firstFrame, -1);
}

TEST(TestModePopWatch, NoChangeIsNotAPop) {
    const auto v = classifyPop(withBar(30), {withBar(30)}, withBar(30), {});
    EXPECT_FALSE(v.changed);
    EXPECT_FALSE(v.pop);
    EXPECT_EQ(v.regionPixels, 0);
}

TEST(TestModePopWatch, AChangeInsideAnIgnoredAreaDoesNotCount) {
    juce::RectangleList<int> ignore;
    ignore.add({0, 0, kW, kH});
    EXPECT_FALSE(classifyPop(blank(), {withBar(80)}, withBar(80), ignore).changed);
    ignore.clear();
    ignore.add({0, 0, 40, kH}); // the left part is ignored, the rest still pops
    const auto v = classifyPop(blank(), {withBar(80)}, withBar(80), ignore);
    EXPECT_TRUE(v.changed);
    EXPECT_EQ(v.region.getX(), 40);
}

TEST(TestModePopWatch, AFrameOfAnotherSizeIsSkipped) {
    juce::Image small(juce::Image::ARGB, 10, 10, true, juce::SoftwareImageType());
    const auto v = classifyPop(blank(), {small}, withBar(80), {});
    EXPECT_TRUE(v.pop);
    EXPECT_EQ(v.firstFrame, -1);
}

TEST(TestModePopWatch, AStepWhoseFramesArriveLateStillKeepsThem) {
    // Armed at 0 ms, the machine answers the input at 2000 ms: the motion is presented at 2000..2300 ms.
    CaptureWindow window(600.0, 40);
    int kept = 0;
    for (const double t : {2000.0, 2100.0, 2200.0, 2300.0})
        kept += window.admit(t) ? 1 : 0;
    EXPECT_EQ(kept, 4);
}

TEST(TestModePopWatch, FramesAfterTheWindowOrTheLimitAreDropped) {
    CaptureWindow window(600.0, 3);
    EXPECT_TRUE(window.admit(2000.0));
    EXPECT_TRUE(window.admit(2500.0));
    EXPECT_FALSE(window.admit(2700.0)); // past 600 ms from the first changed frame
    CaptureWindow few(600.0, 2);
    EXPECT_TRUE(few.admit(0.0));
    EXPECT_TRUE(few.admit(10.0));
    EXPECT_FALSE(few.admit(20.0));
}

TEST(TestModePopWatch, ALateRealPopStillFailsBecauseItsOneFrameIsTheFinalPicture) {
    CaptureWindow window(600.0, 40);
    std::vector<juce::Image> kept;
    if (window.admit(2000.0))
        kept.push_back(withBar(80));
    const auto v = classifyPop(blank(), kept, withBar(80), {});
    EXPECT_EQ(kept.size(), 1u);
    EXPECT_TRUE(v.pop);
}

// Regression test for FRO2866: a track dimmed from full colour to a muted one in one frame (same shapes, only the
// colour changed) went unreported.
TEST(TestModePopWatch, AColourThatSwitchesInOneFrameIsAPop) {
    const auto full = juce::Colour(0xff40c0ff);
    const auto dimmed = full.withMultipliedSaturation(0.4f).withMultipliedBrightness(0.55f);
    const auto v = classifyPop(withColouredBar(full), {withColouredBar(dimmed), withColouredBar(dimmed)},
                               withColouredBar(dimmed), {});
    EXPECT_TRUE(v.changed);
    EXPECT_TRUE(v.pop);
}

TEST(TestModePopWatch, AColourStepIsAPopEvenWhenAnotherPartOfTheChangeAnimates) {
    // The first changed frame has only the sliding bar part way; the colour is already final in it.
    const auto full = juce::Colour(0xff40c0ff);
    const auto dimmed = full.withMultipliedSaturation(0.4f).withMultipliedBrightness(0.55f);
    const auto v = classifyPop(withColouredBar(full), {withColouredBar(dimmed, 5), withColouredBar(dimmed, 10)},
                               withColouredBar(dimmed, 10), {});
    EXPECT_TRUE(v.pop);
}

TEST(TestModePopWatch, AColourThatPassesThroughColoursBetweenIsAFade) {
    const auto full = juce::Colour(0xff40c0ff);
    const auto dimmed = full.withMultipliedSaturation(0.4f).withMultipliedBrightness(0.55f);
    const auto v = classifyPop(withColouredBar(full),
                               {withColouredBar(full.interpolatedWith(dimmed, 0.3f)),
                                withColouredBar(full.interpolatedWith(dimmed, 0.7f)), withColouredBar(dimmed)},
                               withColouredBar(dimmed), {});
    EXPECT_TRUE(v.changed);
    EXPECT_FALSE(v.pop);
    EXPECT_EQ(v.intermediateFrames, 2);
}

// Regression test for FRO3072: a fade between two close dark colours has no colour far enough from both ends, so every
// pixel of it read as a jump and smooth fades failed the pop check.
TEST(TestModePopWatch, AFadeBetweenTwoCloseColoursIsNotAPop) {
    const auto from = juce::Colour(0xff14171c);
    const auto to = juce::Colour(0xff1f222a);
    const auto v = classifyPop(withColouredBar(from),
                               {withColouredBar(from, 5), withColouredBar(from.interpolatedWith(to, 0.3f), 10),
                                withColouredBar(from.interpolatedWith(to, 0.7f), 10), withColouredBar(to, 10)},
                               withColouredBar(to, 10), {});
    EXPECT_TRUE(v.changed);
    EXPECT_FALSE(v.pop);
}

TEST(TestModePopWatch, AnOutlineThatArrivesWhileAnotherPartAnimatesIsNotAPop) {
    const auto withRing = [](int slideWidth) {
        auto image = withColouredBar(juce::Colours::grey, slideWidth);
        juce::Graphics g(image);
        g.setColour(juce::Colours::cyan);
        g.drawRect(image.getBounds(), 2);
        return image;
    };
    const auto v = classifyPop(withColouredBar(juce::Colours::grey),
                               {withColouredBar(juce::Colours::grey, 5), withRing(10)}, withRing(10), {});
    EXPECT_TRUE(v.changed);
    EXPECT_FALSE(v.pop);
}

// A tab's focus ring and the 4 px band inside it left in one frame as the keys moved away, while a button
// faded; the band is wider than the thin-line rule, so the ring alone read as a jump.
TEST(TestModePopWatch, AFocusRingThatLeavesIsNotAPopButAJumpInsideTheControlStillIs) {
    const juce::Rectangle<int> control(0, 0, kW, kH);
    const auto frame = [](bool ring, juce::Colour fill, float button) {
        auto image = blank();
        juce::Graphics g(image);
        g.setColour(fill);
        g.fillRect(juce::Rectangle<int>(0, 0, kW, kH).reduced(ring ? 4 : 0));
        if (ring) {
            g.setColour(juce::Colours::white);
            g.drawRect(juce::Rectangle<int>(0, 0, kW, kH), 2);
        }
        g.setColour(juce::Colours::black.interpolatedWith(juce::Colours::white, button));
        g.fillRect(40, 15, 12, 8);
        return image;
    };
    const auto red = juce::Colours::red;
    const auto before = frame(true, red, 0.0f);
    const std::vector<juce::Image> fading{frame(false, red, 0.0f), frame(false, red, 0.5f), frame(false, red, 1.0f)};
    ASSERT_TRUE(classifyPop(before, fading, fading.back(), {}).pop);

    juce::RectangleList<int> ignore;
    ignoreMovedFocusRing(ignore, control, {});
    EXPECT_FALSE(classifyPop(before, fading, fading.back(), ignore).pop);

    const auto green = juce::Colours::green;
    const std::vector<juce::Image> jumped{frame(false, green, 0.0f), frame(false, green, 1.0f)};
    EXPECT_TRUE(classifyPop(before, jumped, jumped.back(), ignore).pop);

    juce::RectangleList<int> still;
    ignoreMovedFocusRing(still, control, control);
    EXPECT_TRUE(still.isEmpty()) << "a ring that did not move hides nothing";
}
