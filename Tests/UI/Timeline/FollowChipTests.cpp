// FollowChipTests.cpp: the timeline bar's Follow button is the Snap chip's size and rows with ONE outline of its own
// (kind painted-ignores-own-shape). The panel used to paint a second, taller outline behind it. Every theme,
// every look level and state: nothing is painted outside the chip's own rounded shape, and the chip stands in the same
// rows as Snap's, so both keep the same gap to the panel's top edge.
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../Mixer/MixerZonesTestRig.h"
#include "AppUndoManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/DepthLevel.h"
#include "UI/Timeline/FollowPlayheadButton.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {

float distanceOutside(juce::Point<float> p, juce::Rectangle<float> box, float radius) {
    const float qx = std::abs(p.x - box.getCentreX()) - (box.getWidth() * 0.5f - radius);
    const float qy = std::abs(p.y - box.getCentreY()) - (box.getHeight() * 0.5f - radius);
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - radius;
}

juce::Image paintOnBar(juce::Component& c, juce::Colour bar) {
    juce::Image img(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(img);
    g.fillAll(bar);
    c.paintEntireComponent(g, false);
    return img;
}

const auto kChipRadius = synth::ui::toolbarChipSpec(synth::ui::ToolbarButtonLayout::Inline).chipRadius;

} // namespace

// Alone (no icon asset, so only the button's own painter can show it): visible at rest, and every pixel it paints is
// inside its chip.
TEST(FollowChip, PaintsOneVisibleOutlineAndNothingOutsideItsChipInEveryThemeAndState) {
    for (auto theme : synth::theme::builtInThemes())
        for (const auto depth : {synth::theme::DepthLevel::Soft, synth::theme::DepthLevel::Rich})
            for (const bool lit : {false, true})
                for (const auto state :
                     {juce::Button::buttonNormal, juce::Button::buttonOver, juce::Button::buttonDown}) {
                    theme.treatment.depth = depth;
                    synth::theme::AppLookAndFeel lf;
                    lf.applyTheme(theme);
                    synth::ui::FollowPlayheadButton button("Follow Playhead");
                    button.setLookAndFeel(&lf);
                    button.setSize(41, 35);
                    button.setToggleState(lit, juce::dontSendNotification);
                    button.setState(state);
                    const auto what = theme.name + (depth == synth::theme::DepthLevel::Rich ? " rich" : " soft") +
                                      (lit ? " lit" : " unlit") + " state " + juce::String((int)state);
                    const auto chip = synth::theme::toolbarIconChipIn(button.getLocalBounds().toFloat());
                    const auto img = paintOnBar(button, theme.colors.bg0);
                    juce::Image bare(juce::Image::ARGB, 41, 35, true, juce::SoftwareImageType());
                    {
                        juce::Graphics g(bare);
                        g.fillAll(theme.colors.bg0);
                    }
                    const auto bg = bare.getPixelAt(0, 0);
                    int outside = 0;
                    for (int y = 0; y < img.getHeight(); ++y)
                        for (int x = 0; x < img.getWidth(); ++x)
                            if (img.getPixelAt(x, y) != bg &&
                                distanceOutside({(float)x + 0.5f, (float)y + 0.5f}, chip, kChipRadius) > 0.8f)
                                ++outside;
                    EXPECT_EQ(outside, 0) << what << ": paint outside the chip's own shape";
                    // The border's top edge is drawn at rest: the chip does not vanish with no icon.
                    EXPECT_NE(img.getPixelAt((int)chip.getCentreX(), (int)chip.getY()), bg)
                        << what << ": no outline at the chip's top edge";
                    // One outline: just inside the border (2 and 4 px in) a resting chip shows its fill, not a second
                    // border line, so the row of pixels 1 and 2 px in from the top are the same colour.
                    if (!lit && state == juce::Button::buttonNormal)
                        EXPECT_EQ(img.getPixelAt((int)chip.getCentreX(), (int)chip.getY() + 2),
                                  img.getPixelAt((int)chip.getCentreX(), (int)chip.getY() + 4))
                            << what << ": a second border inside the first";
                    button.setLookAndFeel(nullptr);
                }
}

namespace {
struct BarFixture {
    BottomDockActiveTabResetGuardMDT resetGuard;
    synth::TimelineDoc doc;
    synth::ui::TimelinePanelComponent panel;
    BarFixture() {
        panel.setSize(1600, 400);
        panel.setTimelineDoc(&doc);
    }
};
} // namespace

// In the panel: the Follow chip and the Snap chip share their rows (so the same height and the same gap to the panel's
// top edge), and the panel paints nothing of its own behind the button: hiding it changes only pixels inside the chip.
TEST(FollowChip, StandsInSnapsRowsAndThePanelPaintsNothingBehindIt) {
    for (auto theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lf;
        lf.applyTheme(theme);
        BarFixture f;
        f.panel.setLookAndFeel(&lf);
        f.panel.setSize(1600, 401); // lay out again under the theme
        f.panel.setSize(1600, 400);
        auto& follow = f.panel.getFollowPlayheadButtonForTest();
        auto& snap = f.panel.getSnapToggleButton();
        const auto followChip =
            f.panel.getLocalArea(&follow, synth::theme::toolbarIconChipIn(follow.getLocalBounds().toFloat()));
        const auto snapChip = f.panel.getLocalArea(&snap, synth::theme::toolbarChipBounds(snap));
        EXPECT_FLOAT_EQ(followChip.getY(), snapChip.getY()) << theme.name << ": the chips start in different rows";
        EXPECT_FLOAT_EQ(followChip.getHeight(), snapChip.getHeight()) << theme.name;
        EXPECT_EQ(follow.getY(), snap.getY()) << theme.name << ": the buttons' boxes differ in top";
        EXPECT_EQ(follow.getHeight(), snap.getHeight()) << theme.name << ": the buttons' boxes differ in height";

        const auto bar = f.panel.getBounds().withHeight(40);
        juce::Image with(juce::Image::ARGB, bar.getWidth(), bar.getHeight(), true, juce::SoftwareImageType());
        juce::Image without = with.createCopy();
        {
            juce::Graphics g(with);
            f.panel.paintEntireComponent(g, false);
        }
        const auto home = follow.getBounds();
        follow.setBounds(-200, -200, home.getWidth(), home.getHeight()); // off the bar: nothing of it paints
        {
            juce::Graphics g(without);
            f.panel.paintEntireComponent(g, false);
        }
        int outside = 0, inside = 0;
        for (int y = 0; y < with.getHeight(); ++y)
            for (int x = 0; x < with.getWidth(); ++x)
                if (with.getPixelAt(x, y) != without.getPixelAt(x, y))
                    (distanceOutside({(float)x + 0.5f, (float)y + 0.5f}, followChip, kChipRadius) > 0.8f ? outside
                                                                                                         : inside) += 1;
        EXPECT_GT(inside, 20) << theme.name << ": the Follow chip paints nothing";
        EXPECT_EQ(outside, 0) << theme.name << ": something outside the chip's own shape changes with the button";
        f.panel.setLookAndFeel(nullptr);
    }
}
