// MorphMapFitHelpers.h -- shared checks for the morph map's fit: dots and the cursor at the four corners stay inside
// the plot's border, and the plot leaves no empty band at its sides.
#pragma once
#include "UI/Layout/FocusRing.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/Theme/Theme.h"
#include <gtest/gtest.h>
#include <vector>

namespace synth::ui::test {

/** Shows the focus rings for one test and hides them again, so no later test sees them. */
struct ScopedFocusRings {
    ScopedFocusRings() { setFocusRingsShownForTest(true); }
    ~ScopedFocusRings() { setFocusRingsShownForTest(false); }
};

inline constexpr juce::Point<float> kCorners[] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}};

/** Dots at the four corners and the cursor on each in turn: the drawn dot, its selected ring and the keyboard stops'
    rings are whole inside the plot, and the plot's own ring (a theme's thickness, in) stands outside all of them. */
inline void expectCornersInsideTheBorder(MorphMap& map, const synth::theme::Theme& theme, const juce::String& what) {
    const auto plot = map.getPlotArea();
    const auto border = plot.expanded(kFocusRingGap - focusRingThickness(theme));
    constexpr float kRing = MorphMap::kDotRadius + MorphMap::kDotRingGap + 1.0f;
    std::vector<MorphMap::Dot> dots;
    for (size_t i = 0; i < 4; ++i)
        dots.push_back({"d" + juce::String((int)i), kCorners[i].x, kCorners[i].y, std::nullopt, (int)i});
    map.setDots(dots);
    for (int i = 0; i < 4; ++i) {
        map.setSelected(i);
        const auto c = map.getDotCentre(i);
        EXPECT_TRUE(plot.contains(juce::Rectangle<float>(kRing * 2.0f, kRing * 2.0f).withCentre(c)))
            << what << " dot " << i << ": its selected ring crosses the border";
        ASSERT_NE(map.getDotStop(i), nullptr);
        EXPECT_TRUE(border.contains(map.getDotStop(i)->getBounds().toFloat()))
            << what << " dot " << i << ": its keyboard ring crosses the border";
    }
    for (const auto corner : kCorners) {
        map.setCursor(corner.x, corner.y);
        const auto c = map.getCursorCentre();
        EXPECT_TRUE(plot.contains(juce::Rectangle<float>(16.0f, 16.0f).withCentre(c)))
            << what << " cursor at " << corner.x << "," << corner.y;
        EXPECT_TRUE(border.contains(map.getCursorStop()->getBounds().toFloat())) << what << " cursor ring";
        // The pointer maps back to the same place, so a drag, a hit test and the keys agree with the drawing.
        const auto back = map.toMap(c);
        EXPECT_NEAR(back.x, corner.x, 1e-4f);
        EXPECT_NEAR(back.y, corner.y, 1e-4f);
    }
}

inline void expectNoEmptySideBand(MorphMap& map, const juce::String& what) {
    const auto plot = map.getPlotArea();
    EXPECT_NEAR((float)map.getWidth() - plot.getRight(), MorphMap::kPlotMargin, 0.01f)
        << what << ": an empty band stands right of the plot";
    EXPECT_GT(plot.getX(), MorphMap::kPlotMargin) << what << ": the left side keeps the sliders' room";
}

} // namespace synth::ui::test
