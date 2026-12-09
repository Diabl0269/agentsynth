#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** A small icon-only toggle a card lays over a picture's corner (the Filter's Show Response and Show Spectrum, the
 * Parametric EQ's Show Spectrum and Open EQ Window, and every card's Show Scope in its header): a rounded chip that
 * eases to the accent while on (ButtonStateEase.h), one ActionGlyphs painter, a Tab stop with the shared focus ring. It
 * has no text, so its title names the action for a screen reader and the tooltip starts with that name
 * (ButtonTooltip.h). */
class CardIconToggle : public juce::ToggleButton {
public:
    enum class Glyph { response, spectrum, window, scope };
    enum class Placement {
        onPicture, ///< Bounds are the chip (kSize); a lit fill steps in from the ring while it shows.
        inHeader   ///< Bounds are a card header chip component (CardChipPaint.h): the ring has its own room.
    };
    static constexpr int kSize = 18; ///< The chip's side, in card pixels.

    /** `name` is the action ("Show Response"), `explanation` the tooltip's words after it. */
    CardIconToggle(Glyph glyph, const juce::String& name, const juce::String& explanation,
                   Placement placement = Placement::onPicture);

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    bool hitTest(int x, int y) override;

private:
    Glyph glyph_;
    Placement placement_;
};

} // namespace synth::ui
