// SideMenuNotchBorderTests.cpp -- bug kind painted-ignores-own-shape: a notch never paints on or past the button's
// border (the Draw pen's outline, a Rich chip's ring), and a captioned inline button's hover backdrop is exactly as
// tall as its icon square. Images use SoftwareImageType() so the pixels read back on every platform.
#include "UI/Chrome/ToolbarButton/SnapModeButton.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/DepthLevel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.h"
#include "UI/Timeline/ClipSizingButton.h"
#include <cmath>
#include <gtest/gtest.h>
#include <memory>

namespace {

juce::Image paintOnBar(juce::Component& c, juce::Colour bar) {
    juce::Image img(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(img);
    g.fillAll(bar);
    c.paintEntireComponent(g, false);
    return img;
}

float distanceOutside(juce::Point<float> p, juce::Rectangle<float> box, float radius) {
    const float qx = std::abs(p.x - box.getCentreX()) - (box.getWidth() * 0.5f - radius);
    const float qy = std::abs(p.y - box.getCentreY()) - (box.getHeight() * 0.5f - radius);
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - radius;
}

enum class Kind { Pen, Sizing, Snap };

std::unique_ptr<juce::Button> make(Kind kind) {
    std::unique_ptr<juce::Button> b;
    if (kind == Kind::Pen) {
        b = std::make_unique<synth::ui::DrawPenButton>("pen");
        b->setSize(24, 28);
    } else if (kind == Kind::Sizing) {
        auto sizing = std::make_unique<synth::ui::ClipSizingButton>();
        sizing->setSize(sizing->getFixedWidth(), 28);
        b = std::move(sizing);
    } else {
        auto snap = std::make_unique<synth::ui::SnapModeButton>("borderSnap", "borderSnap");
        snap->setSize(snap->getFixedWidth(), 28);
        b = std::move(snap);
    }
    b->setVisible(true);
    return b;
}

// The button painted with the notch in the theme's ink, or in a clear ink (everything but the notch).
juce::Image paint(Kind kind, synth::theme::Theme theme, bool notch, bool lit, bool hover) {
    if (!notch)
        theme.colors.menuNotch = juce::Colours::transparentBlack;
    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(theme);
    auto b = make(kind);
    b->setLookAndFeel(&lf);
    b->setToggleState(lit, juce::dontSendNotification);
    b->setState(hover ? juce::Button::buttonOver : juce::Button::buttonNormal);
    auto img = paintOnBar(*b, theme.colors.bg0);
    b->setLookAndFeel(nullptr);
    return img;
}

} // namespace

TEST(SideMenuNotchBorder, TheNotchStaysInsideTheBorderOfEveryNotchedButton) {
    for (auto theme : synth::theme::builtInThemes())
        for (const auto depth : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich})
            for (const auto kind : {Kind::Pen, Kind::Sizing, Kind::Snap})
                for (const bool hover : {false, true}) {
                    theme.treatment.depth = depth;
                    // A Soft or Flat chip has no border.
                    if (kind != Kind::Pen && depth != synth::theme::DepthLevel::Rich)
                        continue;
                    juce::Rectangle<float> inner;
                    float radius = 0.0f;
                    {
                        auto b = make(kind);
                        if (kind == Kind::Pen) {
                            inner = b->getLocalBounds().toFloat().reduced(1.0f);
                            radius = theme.metrics.pillRadius - 0.5f;
                        } else {
                            auto& toolbar = static_cast<synth::ui::ToolbarButton&>(*b);
                            inner = synth::theme::toolbarChipBounds(toolbar).reduced(1.0f);
                            radius = synth::ui::toolbarChipSpec(toolbar.getLayout()).chipRadius - 1.0f;
                        }
                    }
                    const auto with = paint(kind, theme, true, false, hover);
                    const auto without = paint(kind, theme, false, false, hover);
                    int inside = 0, outside = 0;
                    for (int y = 0; y < with.getHeight(); ++y)
                        for (int x = 0; x < with.getWidth(); ++x) {
                            if (with.getPixelAt(x, y) == without.getPixelAt(x, y))
                                continue;
                            const float d = distanceOutside({(float)x + 0.5f, (float)y + 0.5f}, inner, radius);
                            (d < 0.8f ? inside : outside) += 1;
                        }
                    const auto what = theme.name + " kind " + juce::String((int)kind) + (hover ? " hover" : " rest");
                    EXPECT_GT(inside, 20) << what << ": no notch painted";
                    EXPECT_EQ(outside, 0) << what << ": the notch paints over or past the border";
                }
}

TEST(SideMenuNotchBorder, ACaptionedInlineButtonsHoverBackdropIsExactlyAsTallAsItsIconSquare) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lf;
        lf.applyTheme(theme);
        synth::ui::ClipSizingButton sizing;
        sizing.setLookAndFeel(&lf);
        sizing.setSize(sizing.getFixedWidth(), 30);
        sizing.setVisible(true);
        const auto chip = synth::theme::toolbarChipBounds(sizing);
        const auto rest = paintOnBar(sizing, theme.colors.bg0);
        sizing.setState(juce::Button::buttonOver);
        EXPECT_EQ(synth::theme::toolbarChipBounds(sizing), chip) << theme.name;
        const auto hovered = paintOnBar(sizing, theme.colors.bg0);
        const int x = (int)chip.getRight() + 2; // between the square and the caption
        int top = -1, bottom = -1;
        for (int y = 0; y < hovered.getHeight(); ++y)
            if (rest.getPixelAt(x, y) != hovered.getPixelAt(x, y)) {
                top = top < 0 ? y : top;
                bottom = y + 1;
            }
        EXPECT_EQ(top, (int)std::floor(chip.getY())) << theme.name;
        EXPECT_EQ(bottom, (int)std::ceil(chip.getBottom())) << theme.name;
        sizing.setLookAndFeel(nullptr);
    }
}
