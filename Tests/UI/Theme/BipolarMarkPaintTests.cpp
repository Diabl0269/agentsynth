// BipolarMarkPaintTests.cpp -- what the bipolar mark (docs/layout/polarity-mark.md) paints, in software images: a
// knob's arc starts at 12 o'clock and a centre tick shows in the text colour, in every style; a fader fills from its
// middle with a notch either side, in every fader style; a mark of 0 paints exactly what the plain knob or fader does.

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeelFader.h"
#include "UI/Theme/AppLookAndFeel/KnobPainter.h"
#include "UI/Theme/BipolarMark.h"
#include "UI/Theme/ThemeManager.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {

using namespace synth::theme;

constexpr KnobStyle kStyles[] = {KnobStyle::Classic, KnobStyle::Hardware, KnobStyle::Analog, KnobStyle::Neon,
                                 KnobStyle::Ring};

// A built-in theme by id, through the manager (it registers them), so this file does not include BuiltInThemes.h.
Theme builtIn(const char* id) {
    ThemeManager manager;
    for (const auto& t : manager.getThemes())
        if (t.id == id)
            return t;
    return manager.getActiveTheme();
}
Theme makeObsidian() { return builtIn("obsidian"); }
Theme makeDaylight() { return builtIn("daylight"); }

juce::Image blank(int w, int h) { return juce::Image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType()); }

int distance(juce::Colour a, juce::Colour b) {
    return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) +
           std::abs(a.getBlue() - b.getBlue());
}

juce::Colour onSurface(const Theme& theme, juce::Colour pixel) { return theme.colors.surface.overlaidWith(pixel); }

bool sameImage(const juce::Image& a, const juce::Image& b) {
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                return false;
    return true;
}

juce::Image knob(const Theme& theme, KnobStyle style, float pos, float mark, bool plain = false) {
    auto img = blank(54, 54);
    juce::Graphics g(img);
    const juce::Rectangle<float> bounds(0, 0, 54, 54);
    if (plain)
        paintKnob(g, theme, style, bounds, pos, theme.colors.accent, 0.0f);
    else
        paintKnobWithBipolarMark(g, theme, style, bounds, pos, theme.colors.accent, 0.0f, mark);
    return img;
}

// The tick's own pixel: on the knob's top edge at 12 o'clock, the closest to the text colour along the tick.
int tickDistance(const Theme& theme, const juce::Image& img) {
    const auto line = bipolarCentreTick(theme, {0, 0, 54, 54});
    int best = 765;
    for (int y = (int)line.getStartY(); y <= (int)line.getEndY(); ++y)
        best = std::min(best,
                        distance(onSurface(theme, img.getPixelAt((int)line.getStartX(), y)), theme.colors.textPrimary));
    return best;
}

} // namespace

TEST(BipolarMarkPaint, AMarkOfZeroPaintsThePlainKnobInEveryStyle) {
    const auto theme = makeObsidian();
    for (auto style : kStyles)
        EXPECT_TRUE(sameImage(knob(theme, style, 0.3f, 0.0f), knob(theme, style, 0.3f, 0.0f, true)))
            << knobStyleId(style);
}

TEST(BipolarMarkPaint, ABipolarKnobShowsTheCentreTickInTheTextColourInEveryStyle) {
    for (const auto& theme : {makeObsidian(), makeDaylight()}) {
        for (auto style : kStyles) {
            const auto marked = knob(theme, style, 0.3f, 1.0f);
            EXPECT_LT(tickDistance(theme, marked), 120) << knobStyleId(style) << " shows the tick";
            EXPECT_FALSE(sameImage(marked, knob(theme, style, 0.3f, 0.0f))) << knobStyleId(style);
        }
    }
}

TEST(BipolarMarkPaint, TheClassicArcStartsAtTwelveOClockWhenBipolar) {
    const auto theme = makeObsidian();
    // Value 0.3: unipolar the arc runs from 7 o'clock up to it; bipolar it runs from 12 o'clock back down to it, so
    // the sweep's start (bottom left) is lit only when unipolar.
    const auto uni = knob(theme, KnobStyle::Classic, 0.3f, 0.0f);
    const auto bi = knob(theme, KnobStyle::Classic, 0.3f, 1.0f);
    // On the arc's radius (half the knob less the track width), 5 % into the sweep from its start at -135 degrees.
    const float radius = 27.0f - theme.metrics.knobTrackWidth;
    const float angle = juce::degreesToRadians(-135.0f + 0.05f * 270.0f);
    const auto at = juce::Point<float>(27.0f + radius * std::sin(angle), 27.0f - radius * std::cos(angle)).toInt();
    EXPECT_LT(distance(onSurface(theme, uni.getPixelAt(at.x, at.y)), theme.colors.accent) + 100,
              distance(onSurface(theme, bi.getPixelAt(at.x, at.y)), theme.colors.accent));
}

TEST(BipolarMarkPaint, AHalfFadedMarkSitsBetweenTheTwoPictures) {
    const auto theme = makeObsidian();
    for (auto style : kStyles) {
        const auto mid = knob(theme, style, 0.3f, 0.5f);
        EXPECT_FALSE(sameImage(mid, knob(theme, style, 0.3f, 0.0f))) << knobStyleId(style);
        EXPECT_FALSE(sameImage(mid, knob(theme, style, 0.3f, 1.0f))) << knobStyleId(style);
    }
}

namespace {

struct FaderRig {
    FaderRig(KnobStyle style, float mark, double value) {
        laf.applyTheme(theme);
        laf.setKnobAppearance({KnobStyle::Classic, true, style});
        slider.setSliderStyle(juce::Slider::LinearVertical);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        slider.setRange(0.0, 1.0, 0.0);
        slider.setLookAndFeel(&laf);
        slider.setBounds(0, 0, 40, 140);
        slider.setValue(value, juce::dontSendNotification);
        setBipolarMark(slider, mark);
    }
    ~FaderRig() { slider.setLookAndFeel(nullptr); }
    juce::Image paint() {
        auto img = blank(slider.getWidth(), slider.getHeight());
        juce::Graphics g(img);
        slider.paintEntireComponent(g, false);
        return img;
    }
    int yAt(double value) { return juce::roundToInt(slider.getPositionOfValue(value)); }
    bool lit(const juce::Image& img, double value) {
        // Nearer the fill colour than the empty slot's: Analog's fill starts at 60 % strength.
        const auto pixel = onSurface(theme, img.getPixelAt(slider.getWidth() / 2, yAt(value)));
        return distance(pixel, theme.colors.accent) < distance(pixel, theme.colors.bg0);
    }

    Theme theme = makeObsidian();
    AppLookAndFeel laf;
    juce::Slider slider;
};

} // namespace

TEST(BipolarMarkPaint, ABipolarFaderFillsFromItsMiddleInEveryFaderStyle) {
    for (auto style : kStyles) {
        if (style == KnobStyle::Ring)
            continue; // a 2 px hairline: checked by the image comparison below
        FaderRig uni(style, 0.0f, 0.2);
        FaderRig bi(style, 1.0f, 0.2);
        const auto u = uni.paint();
        const auto b = bi.paint();
        EXPECT_TRUE(uni.lit(u, 0.08)) << knobStyleId(style) << ": unipolar fills from the bottom";
        EXPECT_FALSE(bi.lit(b, 0.08)) << knobStyleId(style) << ": bipolar leaves below the value dark";
        EXPECT_TRUE(bi.lit(b, 0.4)) << knobStyleId(style) << ": bipolar fills from the middle down to the value";
        EXPECT_FALSE(uni.lit(u, 0.4)) << knobStyleId(style);
    }
    FaderRig uni(KnobStyle::Ring, 0.0f, 0.2);
    FaderRig bi(KnobStyle::Ring, 1.0f, 0.2);
    EXPECT_FALSE(sameImage(uni.paint(), bi.paint()));
}

TEST(BipolarMarkPaint, ABipolarFaderShowsANotchEitherSideOfItsMiddle) {
    FaderRig bi(KnobStyle::Classic, 1.0f, 0.9);
    FaderRig uni(KnobStyle::Classic, 0.0f, 0.9);
    const auto metrics = fader::metricsFor(true, 40, 140);
    const auto travel = juce::Rectangle<float>(0, 0, 40, 140).reduced(0, (float)fader::thumbRadiusFor(true, 40, 140));
    const auto [left, right] = fader::centreNotches(travel, true, metrics);
    for (const auto& line : {left, right}) {
        const auto at = line.getPointAlongLineProportionally(0.5f).roundToInt();
        const int marked =
            distance(onSurface(bi.theme, bi.paint().getPixelAt(at.x, at.y)), bi.theme.colors.textPrimary);
        const int plain =
            distance(onSurface(uni.theme, uni.paint().getPixelAt(at.x, at.y)), uni.theme.colors.textPrimary);
        EXPECT_LT(marked + 150, plain) << "the notch is drawn in the text colour where the plain fader has none";
    }
    EXPECT_FLOAT_EQ(fader::fillOrigin(travel, true, 0.0f), travel.getBottom());
    EXPECT_FLOAT_EQ(fader::fillOrigin(travel, true, 1.0f), travel.getCentreY());
}
