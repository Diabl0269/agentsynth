// TimelineSectionStripSelectedLookTests.cpp: a selected section looks selected (a lifted fill and a rim in its own
// hue), and only the keyboard's section wears the accent focus ring. Pixel checks around a block's edge.
#include "TimelineSectionStripFixture.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include <gtest/gtest.h>

using namespace sectionstrip_test;

namespace {

struct RingsShown {
    RingsShown() { synth::ui::setFocusRingsShownForTest(true); }
    ~RingsShown() { synth::ui::setFocusRingsShownForTest(false); }
};

juce::Image paintStrip(StripFixture& f) {
    juce::Image image(juce::Image::ARGB, f.strip.getWidth(), f.strip.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    f.strip.paintEntireComponent(g, true);
    return image;
}

// The pixel just outside the block's left edge, mid height: where the old outline and the ring both sit.
juce::Colour outsideEdge(StripFixture& f, double beat) {
    return paintStrip(f).getPixelAt((int)f.x(beat) - 1, f.strip.getHeight() / 2);
}

} // namespace

TEST(TimelineSectionStripSelectedLook, ASelectedBlockDrawsNothingAroundItWhileTheStripHasNoFocus) {
    StripFixture f;
    const auto first = f.makeRepeatedSection();
    const auto second = f.doc.getPlacements().back().id;
    const auto resting = outsideEdge(f, 16.0);
    const auto inside = paintStrip(f).getPixelAt((int)f.x(16.0), f.strip.getHeight() / 2);

    f.strip.selectPlacement(second);
    EXPECT_EQ(outsideEdge(f, 16.0), resting) << "no outline that reads as focus";
    EXPECT_NE(paintStrip(f).getPixelAt((int)f.x(16.0), f.strip.getHeight() / 2), inside) << "it still looks selected";

    f.strip.selectPlacement(first);
    EXPECT_EQ(paintStrip(f).getPixelAt((int)f.x(16.0), f.strip.getHeight() / 2), inside) << "and lets go of the look";
}

TEST(TimelineSectionStripSelectedLook, TheSelectedLookFadesInFromWhereItIsDrawn) {
    StripFixture f;
    f.makeRepeatedSection();
    const auto second = f.doc.getPlacements().back().id;
    const int y = f.strip.getHeight() / 2;
    const auto before = paintStrip(f).getPixelAt((int)f.x(16.0), y);
    auto& glide = f.strip.getSelectGlideForTest();
    glide.forceAnimateForTest(true);
    f.strip.selectPlacement(second);
    glide.stepForTest(0.0);
    EXPECT_EQ(paintStrip(f).getPixelAt((int)f.x(16.0), y), before) << "the first frame is the unselected look";
    glide.completeForTest();
    EXPECT_NE(paintStrip(f).getPixelAt((int)f.x(16.0), y), before);
}

TEST(TimelineSectionStripSelectedLook, OnALightThemeTheSelectedRimIsDarkerThanTheUnselectedOne) {
    StripFixture f;
    synth::theme::AppLookAndFeel lookAndFeel;
    lookAndFeel.applyTheme(synth::theme::makeDaylight());
    f.strip.setLookAndFeel(&lookAndFeel);
    f.makeRepeatedSection();
    const auto second = f.doc.getPlacements().back().id;
    const int y = f.strip.getHeight() / 2;
    const auto unselectedRim = paintStrip(f).getPixelAt((int)f.x(16.0), y);

    f.strip.selectPlacement(second);
    EXPECT_LT(paintStrip(f).getPixelAt((int)f.x(16.0), y).getPerceivedBrightness(),
              unselectedRim.getPerceivedBrightness());
    f.strip.setLookAndFeel(nullptr);
}
