// The menu notch of a toolbar button (ClipSizingButton, SnapModeButton): part of the chip, in its lower-right corner,
// outside the glyph's box, so the glyph stays centred and a button with a notch and one without look alike. It follows
// the chip's press squash.
#include "ToolbarMenuNotch.h"

#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

// The notch is the shared side-menu notch (SideMenuMark.h): a solid triangle in the glyph's own ink (the group hue
// blended toward the lit ink as the chip lights, as paintToolbarButton blends the AI parts), inset from the chip's
// fill. It is painted after the whole chip, so Rich's wash and highlight never cover it.
void paintToolbarMenuNotch(juce::Graphics& g, const ToolbarButton& button) {
    const auto& theme = synth::theme::themeOf(button);
    const auto ink = toolbarGroupHue(theme, button.getGroup())
                         .interpolatedWith(toolbarLitInk(theme, button.getGroup()), button.getLitAmount());
    const auto fill = synth::theme::toolbarChipFillBounds(button, theme);
    const float radius =
        juce::jmin(toolbarChipSpec(button.getLayout()).chipRadius, fill.getWidth() * 0.5f, fill.getHeight() * 0.5f);
    paintSideMenuNotch(g, fill, radius, button.getChipSquash(), ink, button.isEnabled());
}

} // namespace synth::ui
