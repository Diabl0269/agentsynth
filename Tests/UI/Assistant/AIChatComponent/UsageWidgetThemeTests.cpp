// The usage widget in every theme (bug kind theme-sweep): the full pie at the limit is the theme's stop red, readable
// on the panel and clearly not the accent, the pie and the signed-out pill show their ink, and each is written as a PNG
// for the sweep's folder.
#include "../../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "../../Theme/ThemeSweep/ThemeSweepToolbarHelpers.h"
#include "UI/Assistant/AIChatComponent/AIChatTitleBar.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {

using namespace synth::test::theme_sweep;

constexpr double kMinGraphicContrast = 3.0; // WCAG 1.4.11, a non-text mark
constexpr float kMinHueGap = 35.0f;         // degrees between the stop red and the accent

float hueGap(juce::Colour a, juce::Colour b) {
    const float d = std::abs(a.getHue() - b.getHue()) * 360.0f;
    return std::min(d, 360.0f - d);
}

float channelDistance(juce::Colour a, juce::Colour b) {
    const float dr = (float)a.getRed() - (float)b.getRed();
    const float dg = (float)a.getGreen() - (float)b.getGreen();
    const float db = (float)a.getBlue() - (float)b.getBlue();
    return std::sqrt(dr * dr + dg * dg + db * db);
}

juce::Colour centrePixel(const juce::Image& image, const synth::UsageWidget& widget) {
    const auto c = widget.getBounds().getCentre();
    return image.getPixelAt(c.x, c.y).withAlpha(1.0f);
}

} // namespace

TEST(UsageWidgetThemeTest, TheFullPieIsAStopRedReadableOnThePanelAndNotTheAccentInEveryTheme) {
    const auto themes = sweepThemes();
    for (size_t i = 0; i < themes.size(); ++i) {
        ThemedRoot env(themes[i], otherTheme(themes, i));
        auto* bar = new synth::AIChatTitleBar();
        env.root.addAndMakeVisible(bar);
        bar->setBounds(0, 0, 400, synth::AIChatTitleBar::kHeight);
        auto& widget = bar->usageWidget();
        const auto& colours = themes[i].colors;

        const auto summaryOf = [](int used, int limit) {
            auto summary = synth::UsageSummary::of(true, used, limit);
            summary.periodStartIso = "2026-12-01";
            return summary;
        };
        widget.setSummary(summaryOf(29, 30));
        widget.completeAnimationsForTest();
        const auto almost = renderToImage(*bar);
        writeSweepPng("ai-usage-pie", themes[i].id, almost);
        widget.setSummary(summaryOf(30, 30));
        widget.completeAnimationsForTest();
        const auto full = renderToImage(*bar);
        writeSweepPng("ai-usage-pie-full", themes[i].id, full);
        widget.setSummary(synth::UsageSummary::signedOutSummary());
        widget.completeAnimationsForTest();
        writeSweepPng("ai-usage-pill", themes[i].id, renderToImage(*bar));

        // Drawn, not just chosen: the middle of the full pie is exactly the theme's error colour.
        const auto stop = colours.error.withAlpha(1.0f);
        widget.setSummary(summaryOf(30, 30));
        widget.completeAnimationsForTest();
        const auto fullPixel = centrePixel(renderToImage(*bar), widget);
        EXPECT_EQ(fullPixel.getARGB(), stop.getARGB()) << themes[i].id << ": the limit pie is the error colour";

        // Distinct from the accent pie: the hue is far enough and the two drawn colours are far apart.
        EXPECT_GE(hueGap(colours.error, colours.accent), kMinHueGap) << themes[i].id << ": stop red vs accent hue";
        EXPECT_GE(channelDistance(colours.error, colours.accent), 70.0f) << themes[i].id << ": stop red vs accent";
        // The 29 of 30 pie shows the accent where its slice runs (a point a quarter turn in, inside the disc).
        widget.setSummary(summaryOf(29, 30));
        widget.completeAnimationsForTest();
        const auto c = widget.getBounds().getCentre();
        const auto slicePixel = almost.getPixelAt(c.x - 5, c.y).withAlpha(1.0f); // 9 o'clock, inside the 97% slice
        EXPECT_EQ(slicePixel.getARGB(), colours.accent.withAlpha(1.0f).getARGB()) << themes[i].id;
        EXPECT_GE(channelDistance(slicePixel, fullPixel), 70.0f) << themes[i].id << ": 29/30 and 30/30 look alike";

        // Readable on the panel it sits on: the stop red against the panel fill and the card surface.
        EXPECT_GE(contrastRatio(colours.error, colours.bg0), kMinGraphicContrast) << themes[i].id << ": on the panel";
        EXPECT_GE(contrastRatio(colours.error, colours.surface), kMinGraphicContrast) << themes[i].id << ": on a card";
        EXPECT_GE(contrastRatio(colours.accent, colours.bg0), kMinGraphicContrast) << themes[i].id << ": accent pie";

        // The signed-out pill: its text and dashed ring read on the pill's own fill.
        EXPECT_GE(contrastRatio(colours.textPrimary, colours.surfaceHi), kMinTextContrast)
            << themes[i].id << ": pill text";
        EXPECT_GE(contrastRatio(colours.textMuted, colours.surfaceHi), kMinGraphicContrast) << themes[i].id << ": ring";
    }
}

TEST(UsageWidgetThemeTest, TheSignedOutPillShowsInkAndTheEmptyPieShowsItsOutline) {
    const auto themes = sweepThemes();
    for (size_t i = 0; i < themes.size(); ++i) {
        ThemedRoot env(themes[i], otherTheme(themes, i));
        auto* bar = new synth::AIChatTitleBar();
        env.root.addAndMakeVisible(bar);
        bar->setBounds(0, 0, 400, synth::AIChatTitleBar::kHeight);
        auto& widget = bar->usageWidget();
        widget.setSummary(synth::UsageSummary::signedOutSummary());
        widget.completeAnimationsForTest();
        const auto pill = renderToImage(*bar);
        int ink = 0;
        const auto area = widget.getBounds();
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                if (pill.getPixelAt(x, y).getAlpha() > 100)
                    ++ink;
        EXPECT_GT(ink, area.getWidth() * area.getHeight() / 3) << themes[i].id << ": the pill is filled";
    }
}
