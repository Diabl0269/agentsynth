#pragma once

// The toolbar chip's part of the chip sweep, apart from ChipSweepSupport.h so tests of other chips do not include
// ToolbarButton.h. Header-only; not registered in Tests/CMakeLists.txt.
#include "ChipSweepSupport.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"

namespace chipsweep {

// The lit chip `chip` inside `root` (shown in `window`) is one box, whole, lit with and without keyboard focus (a click
// gives it focus; `clickable` false focuses it by key instead, for a chip whose click does something), and its tile
// stands inside its button with room for the focus ring on all four sides. Returns how many states were measured.
inline int expectLitChipWhole(juce::Component& root, synth::ui::ToolbarButton& chip, const synth::theme::Theme& theme,
                              Window& window, bool clickable) {
    chip.refreshArt();
    const auto tile = root.getLocalArea(&chip, synth::theme::toolbarChipBounds(chip).toNearestInt());
    const auto box = root.getLocalArea(&chip, chip.getLocalBounds());
    int measured = 0;
    juce::Rectangle<int> unfocused;
    juce::Colour fillColour;
    for (const auto state : {State::Lit, State::ClickFocused, State::KeyFocused}) {
        SCOPED_TRACE(name(state));
        rest(chip);
        chip.setToggleState(true, juce::dontSendNotification);
        drive(chip, state, window, clickable);
        chip.setToggleState(true, juce::dontSendNotification);
        synth::ui::ButtonStateEase::stepAllForTest(1.0f);
        const auto image = render(root);
        // Read without focus only: once the fill steps in from the ring, a small icon-only tile shows more of the bar
        // than of its fill.
        if (state == State::Lit)
            fillColour = dominantColour(image, tile.reduced(2));
        const auto fillBox = boxOf(image, tile.expanded(1), [&](int x, int y) {
            return channelDiff(image.getPixelAt(x, y), fillColour) <= kLitTolerance;
        });
        EXPECT_FALSE(fillBox.isEmpty());
        EXPECT_GE(fillBox.getWidth(), tile.getWidth() - 2) << "the fill reaches the chip's own box";
        EXPECT_GE(fillBox.getHeight(), tile.getHeight() - 2) << "the fill reaches the chip's own box";
        if (state == State::Lit)
            unfocused = fillBox;
        else
            EXPECT_EQ(fillBox, unfocused) << "the lit tile does not shrink while focused";
        ++measured;
    }
    rest(chip);
    if (chip.isNeutral()) { // its ring runs inside the chip, so the chip may fill its button
        EXPECT_TRUE(box.contains(tile));
        return measured;
    }
    // The ring clears the tile: the tile sits inside the button with room for the ring and its gap on every side.
    const auto inset =
        (int)std::ceil(synth::ui::focusRingInset(theme) - synth::ui::kFocusRingGap + synth::ui::kFocusFillGap);
    EXPECT_GE(tile.getX() - box.getX(), inset) << "left";
    EXPECT_GE(tile.getY() - box.getY(), inset) << "top";
    EXPECT_LE(tile.getRight(), box.getRight() - inset) << "right";
    EXPECT_LE(tile.getBottom(), box.getBottom() - inset) << "bottom";
    return measured;
}

} // namespace chipsweep
