#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** A small icon-only toggle a card lays over a picture's corner (the Filter's Show Response and Show Spectrum, the
 * Parametric EQ's Show Spectrum and Open EQ Window, the ADSR's Show Envelope Graph, every card's Show Scope and
 * Snapshots in its header, and a folded custom card's Edit and fold arrow): a rounded chip that eases to the accent
 * while on (ButtonStateEase.h), one painter (ActionGlyphs, and the shared box-with-arrow Detach glyph for a pop-out), a
 * Tab stop with the shared focus ring. It has no text, so its title names the action for a screen reader and the
 * tooltip starts with that name (ButtonTooltip.h). Its component is larger than the chip it paints (CardChipPaint.h):
 * lay it out with the chip's bounds expanded by kCardChipRoom, so the ring has permanent room and a lit fill is one
 * size focused or not. */
class CardIconToggle : public juce::ToggleButton {
public:
    enum class Glyph { response, spectrum, detach, scope, edit, envelope, fold, snapshots, moves };
    static constexpr int kSize = 18; ///< The chip's side, in card pixels (kCardChipSide).

    /** `name` is the action ("Show Response"), `explanation` the tooltip's words after it. */
    CardIconToggle(Glyph glyph, const juce::String& name, const juce::String& explanation);

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    bool hitTest(int x, int y) override;
    // A right press takes the keys and nothing else.
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

    /** The snapshots glyph only: whether its dots are filled (the module holds some). */
    void setGlyphFilled(bool filled);
    bool isGlyphFilled() const noexcept { return glyphFilled_; }

private:
    Glyph glyph_;
    bool glyphFilled_ = false;
};

} // namespace synth::ui
