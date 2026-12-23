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
    // Only a Rich tile strokes a border round the chip (paintIconTileOver's 1 px ring).
    const float border = theme.treatment.depth == synth::theme::DepthLevel::Rich ? 1.0f : 0.0f;
    paintSideMenuNotch(g, synth::theme::toolbarChipBounds(button), toolbarChipSpec(button.getLayout()).chipRadius,
                       button.getChipSquash(), sideMenuNotchInk(theme), button.isEnabled(), border);
}

} // namespace synth::ui
