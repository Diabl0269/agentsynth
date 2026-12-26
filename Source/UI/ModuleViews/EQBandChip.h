#pragma once

#include "Modules/FX/ParametricEQ/ParametricEQBandTypes.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <utility>

namespace synth::ui {

/** The dash and gap lengths for a switched-off chip's outline of the given length: scaled so a whole number of
 *  dash-gap periods fits around it, so the seam where the path closes lands on a dash, not on a longer gap. */
std::pair<float, float> eqChipDashPattern(float outlineLength);

/** The power or headphones button inside the selected EQ band chip. The chip paints the icon; this paints only its
 *  focus ring (hover thickens the chip's icon), so the button can move from chip to chip as the selection does. A right
 * click is left to the card (MIDI Learn) and never presses it. */
class EQChipIconButton : public midilearn::RightClickSafeButton<juce::Button> {
public:
    explicit EQChipIconButton(const juce::String& name);
    void paintButton(juce::Graphics& g, bool over, bool down) override;
    bool keyPressed(const juce::KeyPress& key) override;
    /** Asked at hover time, so a tooltip that names a key follows a rebind. */
    std::function<juce::String()> liveTooltip;
    juce::String getTooltip() override;
};

/** The small round cross on the top left corner of a band chip; a click deletes that chip's band. The strip owns one
 * and moves it to the chip under the pointer or holding the keyboard focus. Never a keyboard stop: Delete on the chip
 * is the keyboard path. */
class EQChipDeleteCross : public juce::Button {
public:
    static constexpr int kSize = 14;

    EQChipDeleteCross();
    /** A click: one per press, never the second click of a double-click. */
    std::function<void()> onDelete;

    void paintButton(juce::Graphics& g, bool over, bool down) override;
    void mouseDown(const juce::MouseEvent& e) override;

protected:
    void clicked() override;

private:
    bool repeatClick_ = false;
};

/** One band's chip under an EQ curve (or the + chip, band -1): its number then its type's response-curve glyph,
 *  tinted by the band's kind. The selected chip opens (EQBandStrip animates its width between closedWidth() and
 *  openWidth()) to show a divider, a power icon and a headphones icon; the buttons over them are hosted with host().
 *  A band switched off keeps its chip, dimmed with a dashed outline. */
class EQBandChip : public juce::Button {
public:
    explicit EQBandChip(int band);

    int band() const noexcept { return band_; }
    /** Asked at hover time, so a tooltip that names a key follows a rebind. */
    std::function<juce::String()> liveTooltip;
    /** Left/Right on this chip (true for Right); the strip walks focus in the order the chips are shown. */
    std::function<void(bool)> onArrow;
    /** Delete or Backspace, and right-click, on a band's chip (the + chip sets neither). */
    std::function<void()> onDelete;
    std::function<void()> onContextMenu;
    /** The keyboard focus came to or left this chip or a button it hosts. */
    std::function<void()> onFocusChanged;
    /** A press (click, Space, a screen reader's press): select the band, or add one on the + chip. Set this, never
     *  onClick. */
    std::function<void()> onPress;
    /** A click with Alt held: the strip switches the band on or off without selecting it. */
    std::function<void()> onAltClick;
    /** A click on the type glyph of an open chip: the strip opens the type menu. */
    std::function<void()> onGlyphClick;
    /** Every key this chip does not own (Delete, Backspace and Left/Right are its own): the strip hands it to the
     *  curve for this chip's band. True when it was used. */
    std::function<bool(const juce::KeyPress&)> onOtherKey;
    /** A key went down or up while this chip has focus: the curve's held Alt+arrows end on the key-up it hears. */
    std::function<void(bool)> onKeyState;
    /** The pointer entering (true) or leaving (false) a band's chip: the curve shows that band's readout. */
    std::function<void(bool)> onHover;

    void setContent(const juce::String& label, synth::eq::BandType type, bool on, bool selected, bool soloed);
    const juce::String& label() const noexcept { return label_; }
    bool isOn() const noexcept { return on_; }
    bool isSoloed() const noexcept { return soloed_; }

    /** Width of the chip closed (number and glyph) and open (plus the divider, power and headphones). */
    int closedWidth() const;
    int openWidth() const;
    /** The width the strip lays this chip out at: open while selected. */
    int idealWidth() const;
    /** How far the chip is drawn open now (0 closed, 1 open), from its drawn width. */
    float openness() const;

    /** Whether a cable's dot sits on this chip's corner: the chip then cuts a gap in its outline around it. */
    void setCornerBadge(bool badge);
    bool hasCornerBadge() const noexcept { return badge_; }
    /** True while the pointer is over the open chip's number and glyph, the type menu's click target. */
    bool isTypeHovered() const noexcept { return typeHover_; }
    /** Where a cable's dot sits on this chip, in its own coordinates: on its outline at the top-right corner's 45
     * degree point. */
    juce::Point<float> badgeCentre() const;
    /** The diameter of the dot the cable layer draws there (the card's knob-landing dot). */
    static constexpr float kBadgeDotDiameter = 7.0f;

    /** Puts `power` and `solo` (null to release them) over this chip's icons; they follow its width. */
    void host(juce::Component* power, juce::Component* solo);

    /** Tests: the glyph's box, how far the new type's glyph has faded in (1 at rest), and the icon boxes. */
    juce::Rectangle<float> glyphArea() const;
    float glyphFadeValue() const noexcept { return glyphFade_.value(); }
    juce::Rectangle<float> powerIconArea() const;
    juce::Rectangle<float> soloIconArea() const;

    void paintButton(juce::Graphics& g, bool over, bool down) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    /** The next key that reaches this chip goes on to its parents untouched (one a hosted button does not use). */
    void passNextKeyOn() noexcept { passKeyOn_ = true; }
    bool keyStateChanged(bool isKeyDown) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    void focusOfChildComponentChanged(FocusChangeType cause) override;
    juce::String getTooltip() override;

protected:
    void clicked(const juce::ModifierKeys& mods) override;

private:
    juce::String numberText() const { return juce::String(band_ + 1); }
    float numberWidth() const;
    juce::Rectangle<int> powerSlot() const;
    juce::Rectangle<int> soloSlot() const;
    void paintBody(juce::Graphics& g, bool over, float alpha);
    void paintIcons(juce::Graphics& g, juce::Colour ink);

    int band_;
    juce::String label_;
    synth::eq::BandType type_ = synth::eq::BandType::Peak;
    synth::eq::BandType fromType_ = synth::eq::BandType::Peak;
    FadeAmount glyphFade_{*this};
    bool on_ = true;
    bool soloed_ = false;
    bool badge_ = false;
    bool typeHover_ = false; // the pointer is over the open chip's number and glyph (the type menu's target)
    juce::Rectangle<float> typeSegment() const;
    void setTypeHover(bool hover);
    juce::Rectangle<float> bodyArea() const;
    juce::Point<int> pressAt_;
    bool pressedByPointer_ = false;
    bool pressedByReturn_ = false;
    bool passKeyOn_ = false;
    juce::Component* power_ = nullptr;
    juce::Component* solo_ = nullptr;
};

} // namespace synth::ui
