// The chip style's border: 3:1 against bg0 by default, and against the button's own backdrop when it is named.

#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/ButtonStyles.h"
#include "UI/Theme/ReadableText.h"
#include <gtest/gtest.h>

namespace {

TEST(ButtonStylesTests, ChipBorderDefaultsToContrastWithTheWindowBackground) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        juce::TextButton button;
        synth::theme::applyChipStyle(button, theme.colors);
        EXPECT_EQ(button.findColour(juce::ComboBox::outlineColourId),
                  synth::theme::nudgeToContrast(theme.colors.border, {theme.colors.bg0}, 3.0))
            << theme.name;
    }
}

TEST(ButtonStylesTests, ChipBorderReachesContrastOnASurfaceTile) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        const auto& c = theme.colors;
        juce::TextButton button;
        synth::theme::applyChipStyle(button, c, {c.surface});
        const auto border = button.findColour(juce::ComboBox::outlineColourId);
        EXPECT_GE(synth::theme::contrastBetween(border, c.bg0), 3.0) << theme.name;
        EXPECT_GE(synth::theme::contrastBetween(border, c.bg0.overlaidWith(c.surface)), 3.0) << theme.name;
    }
}

} // namespace
