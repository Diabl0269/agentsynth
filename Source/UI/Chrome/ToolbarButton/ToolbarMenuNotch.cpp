// The menu notch of a toolbar button (ClipSizingButton, SnapModeButton): part of the chip, in its lower-right corner,
// outside the glyph's box, so the glyph stays centred and a button with a notch and one without look alike. It follows
// the chip's press squash.
#include "ToolbarMenuNotch.h"

#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

// The notch is the shared side-menu notch (SideMenuMark.h) in the theme's notch ink, which reads against the toolbar
// beside the chip's edge in every state.
void paintToolbarMenuNotch(juce::Graphics& g, const ToolbarButton& button) {
    const auto& theme = synth::theme::themeOf(button);
    const bool neutral = button.isNeutral();
    // Only a Rich tile strokes a border round the chip (paintIconTileOver's 1 px ring); a neutral chip has none.
    const float border = !neutral && theme.treatment.depth == synth::theme::DepthLevel::Rich ? 1.0f : 0.0f;
    const float radius =
        neutral ? neutralChipSpec(button.getLayout()).radius : toolbarChipSpec(button.getLayout()).chipRadius;
    paintSideMenuNotch(g, synth::theme::toolbarChipBounds(button), radius, button.getChipSquash(),
                       sideMenuNotchInk(theme), button.isEnabled(), border);
}

} // namespace synth::ui
