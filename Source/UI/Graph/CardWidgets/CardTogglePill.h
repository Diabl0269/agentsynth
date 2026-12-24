#pragma once

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::theme {
enum class Glyph;              // UI/Theme/IconGlyphs.h
extern const Glyph kSyncGlyph; // what every Sync pill shows; defined beside the glyphs
} // namespace synth::theme

namespace synth::ui {

/**
 * Draws `toggle` as the small toggle pill of a card's footer row, or (`pill` false) as the tick box
 * again. Only the look changes: the toggle keeps its attachment, focus, title, tooltip and keys.
 * AppLookAndFeel paints it (paintTogglePill). docs/layout/module-card.md#the-footer-row.
 */
inline void setTogglePillStyle(juce::ToggleButton& toggle, bool pill) {
    toggle.getProperties().set(synth::theme::AppLookAndFeel::kTogglePillProperty, pill);
    toggle.repaint();
}

/** A pill whose word says its state: `off` and `on` cross-fade as the pill lights, over the same ease. The button's
 *  own text is still the owner's to set (tests and screen readers read it). */
inline void setTogglePillWords(juce::ToggleButton& toggle, const juce::String& off, const juce::String& on) {
    toggle.getProperties().set(synth::theme::AppLookAndFeel::kPillOffWordProperty, off);
    toggle.getProperties().set(synth::theme::AppLookAndFeel::kPillOnWordProperty, on);
    toggle.repaint();
}

/** A pill that shows `glyph` in place of its word; its text still sizes the pill and names it. */
inline void setTogglePillGlyph(juce::ToggleButton& toggle, synth::theme::Glyph glyph) {
    toggle.getProperties().set(synth::theme::AppLookAndFeel::kPillGlyphProperty, (int)glyph);
    toggle.repaint();
}

/** Draws the pill as a rounded square on the window's own dark fill, like the chips of a timeline row. */
inline void setTogglePillChip(juce::ToggleButton& toggle, bool chip) {
    toggle.getProperties().set(synth::theme::AppLookAndFeel::kPillChipProperty, chip);
    toggle.repaint();
}

} // namespace synth::ui
