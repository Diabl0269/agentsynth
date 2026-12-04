// ThemeSweepSwitchToggleTests.cpp -- a switch-styled toggle in every sweep theme, off and on, measured from rendered
// pixels: the pill reads on the window surface (3:1 for its outline off and its fill on) and the knob sits on the left
// when off and on the right when on. Bug kind theme-sweep.
#include "../../Layout/NativeWindowTestGuard.h"
#include "ThemeSweepSupport.h"
#include "ThemeSweepSurfaces.h"
#include "UI/Layout/SwitchGlide.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"
#include <gtest/gtest.h>

using namespace synth::test::theme_sweep;

class ThemeSweepSwitchToggle : public NeedsDisplayTest {};

TEST_F(ThemeSweepSwitchToggle, TheSwitchReadsInEveryThemeOffAndOn) {
    for (const auto& theme : sweepThemes()) {
        for (const bool on : {false, true}) {
            SweepEnvironment env(theme);
            struct Surface : juce::Component {
                juce::Colour colour;
                void paint(juce::Graphics& g) override { g.fillAll(colour); }
            } surface;
            surface.colour = juce::LookAndFeel::getDefaultLookAndFeel()
                                 .findColour(juce::ResizableWindow::backgroundColourId)
                                 .withAlpha(1.0f);
            juce::ToggleButton toggle("Natural scrolling");
            toggle.getProperties().set(synth::ui::kSwitchToggleProperty, true);
            toggle.setToggleState(on, juce::dontSendNotification);
            surface.setSize(240, 24);
            surface.addAndMakeVisible(toggle);
            toggle.setBounds(surface.getLocalBounds());
            const auto image = renderToImage(surface);
            writeSweepPng(juce::String("switch-toggle-") + (on ? "on" : "off"), theme.id, image);

            const juce::String where = theme.id + (on ? " (on)" : " (off)");
            const int left = synth::ui::kTickToggleBoxInset;
            const int right = left + synth::ui::SwitchGlide::kWidth - 1;
            const int midY = 12;
            // The pill's outline (off) or fill (on) on its straight top edge, where no curve thins the line.
            const int top = (24 - synth::ui::SwitchGlide::kHeight) / 2;
            EXPECT_GE(contrastRatio(image.getPixelAt(left + synth::ui::SwitchGlide::kWidth / 2, top), surface.colour),
                      3.0)
                << where;
            // The knob's centre: left half off, right half on; it stands out from what is around it in the pill.
            const int knobX = on ? right - 6 : left + 7;
            const int emptyX = on ? left + 7 : right - 6;
            EXPECT_GE(contrastRatio(image.getPixelAt(knobX, midY), image.getPixelAt(emptyX, midY)), 2.5) << where;
        }
    }
}
