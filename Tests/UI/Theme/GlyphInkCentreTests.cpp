// Concern: every drawn IconButton glyph sits centred in the square it is given: the box round its ink shares the
// square's centre, so an icon never leans to one side of its button. A glyph off its box's centre is listed with the
// reason, on purpose or not yet fixed (shrink-only). docs/layout/theming.md
#include "UI/Theme/IconGlyphs.h"
#include <cmath>
#include <gtest/gtest.h>
#include <map>

namespace {

using synth::theme::Glyph;

// The transport buttons' framed glyph box: a 26 px button less its 1 px frame.
constexpr float kBox = 24.0f;
// Painted this many times larger, so antialiased edges do not eat the tolerance; the result is in button pixels.
constexpr float kScale = 8.0f;
constexpr float kTolerancePx = 0.5f;

// Glyphs whose ink sits off its box's centre: on purpose, or known and not yet fixed. Shrink-only: a glyph fixed here
// leaves the list.
const std::map<Glyph, const char*>& knownOffCentre() {
    static const std::map<Glyph, const char*> entries = {
        {Glyph::Play, "optical centring: a triangle's mass sits left of its box, so it is nudged right on purpose"},
        {Glyph::Pin, "not yet fixed: its ink sits 0.69 px below the square's centre (head high, point to the bottom)"},
        {Glyph::LaneAutomation,
         "not yet fixed: drawn on its 14 px grid, its ink sits 0.81 px above the square's centre"},
    };
    return entries;
}

struct InkBox {
    bool any = false;
    juce::Rectangle<float> box; // in button pixels
};

// The box round every pixel the glyph paints with more than a trace of alpha.
InkBox inkOf(Glyph glyph) {
    const int side = (int)(kBox * kScale);
    juce::Image img(juce::Image::ARGB, side, side, true, juce::SoftwareImageType());
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(kScale));
        synth::theme::paintGlyph(g, glyph, {0.0f, 0.0f, kBox, kBox}, juce::Colours::white);
    }
    int minX = side, minY = side, maxX = -1, maxY = -1;
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            if (img.getPixelAt(x, y).getAlpha() > 32) {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
    if (maxX < 0)
        return {};
    return {true, juce::Rectangle<float>((float)minX, (float)minY, (float)(maxX + 1 - minX), (float)(maxY + 1 - minY)) /
                      kScale};
}

} // namespace

// Regression test for FRO2959: the metronome's note, 58% as wide as its square, was drawn from the square's left edge.
TEST(GlyphInkCentre, TheMetronomeNoteIsCentredInItsSquare) {
    const auto ink = inkOf(Glyph::Metronome);
    ASSERT_TRUE(ink.any);
    EXPECT_NEAR(ink.box.getCentreX(), kBox * 0.5f, kTolerancePx) << ink.box.toString().toStdString();
    EXPECT_NEAR(ink.box.getCentreY(), kBox * 0.5f, kTolerancePx) << ink.box.toString().toStdString();
}

// Every glyph of the set, swept: off centre by more than half a pixel across or down fails, unless it is listed above;
// a listed glyph that is centred now fails too, so the list only shrinks.
TEST(GlyphInkCentre, EveryGlyphIsCentredInItsSquareOrListedWithAReason) {
    for (int i = (int)Glyph::Play; i <= (int)Glyph::Edit; ++i) {
        const auto glyph = (Glyph)i;
        const auto ink = inkOf(glyph);
        if (!ink.any)
            continue; // a glyph that paints nothing at this size has nothing to centre
        const float dx = ink.box.getCentreX() - kBox * 0.5f;
        const float dy = ink.box.getCentreY() - kBox * 0.5f;
        const bool centred = std::abs(dx) <= kTolerancePx && std::abs(dy) <= kTolerancePx;
        const bool listed = knownOffCentre().count(glyph) == 1;
        if (listed)
            EXPECT_FALSE(centred) << "glyph " << i << " is centred now: take it off the known list";
        else
            EXPECT_TRUE(centred) << "glyph " << i << " ink is off its square's centre by " << dx << ", " << dy
                                 << " px (ink " << ink.box.toString().toStdString() << ")";
    }
}
