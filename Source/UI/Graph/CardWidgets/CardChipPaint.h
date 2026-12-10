#pragma once

#include "UI/Layout/ButtonStateEase.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::theme {
struct Theme;
}

namespace synth::ui {

// The one chip a module card's header icons share (Dual I/O, Show Scope, Mute, Bypass, Delete): an 18 px rounded square
// that eases from a surface fill with a border to a solid accent fill while on. Its component is bigger than the chip,
// so the focus ring has permanent room around it (ring outer edge = chip + kFocusFillGap + the ring's stroke): the lit
// fill never steps in when a click gives the chip focus, and the glyph stays centred.
inline constexpr float kCardChipCorner = 4.0f;
inline constexpr float kCardChipGlyphInset = 3.0f; ///< The glyph area is the chip reduced by this on every side.
inline constexpr int kCardChipSide = 18;           ///< The chip's side, in card pixels.
inline constexpr int kCardChipRoom = 5;            ///< Clear band around the chip inside its component, for the ring.
inline constexpr int kCardChipComponentSide = kCardChipSide + 2 * kCardChipRoom;
inline constexpr int kCardChipHitSide = 22; ///< The clickable square around the chip's centre (one header slot).

/** The chip inside a chip component's `bounds`. */
juce::Rectangle<float> cardChipIn(juce::Rectangle<int> bounds);

/** The ink on a chip at `amounts`: muted at rest, primary on hover, the page colour on the accent fill. */
juce::Colour cardChipInk(const synth::theme::Theme& theme, const ButtonStateEase::Amounts& amounts);

/** Paints the chip's fill and border in `chip`, eased by `amounts`. */
void paintCardChipSurface(juce::Graphics& g, const synth::theme::Theme& theme, const ButtonStateEase::Amounts& amounts,
                          juce::Rectangle<float> chip, float alpha = 1.0f);

/** The focus ring standing off `chip` (only while `comp` shows its ring), clear of the lit fill. */
void paintCardChipRing(juce::Graphics& g, const juce::Component& comp, juce::Rectangle<float> chip);

/** What a DrawableButton marked with kCardChipProperty paints: the chip surface and ring; its glyph is the button's
 *  own image. */
void paintCardChipButton(juce::Graphics& g, juce::DrawableButton& button, bool highlighted, bool down);

/** A DrawableButton with this property set is painted as a header chip (AppLookAndFeel::drawDrawableButton). */
inline const juce::Identifier kCardChipProperty{"cardHeaderChip"};

/** The icon as a copy whose drawn bounds are its SVG viewBox (`viewBox` square, from 0,0) instead of its ink, so an
 *  image-fitted button centres every glyph by its design box and not by what it happens to draw. */
std::unique_ptr<juce::Drawable> withViewBoxBounds(const juce::Drawable& icon, float viewBox = 24.0f);

/** Gives a chip DrawableButton its glyph in every state from `icon` (tinted `iconTint`): the viewBox-bounded copy inked
 *  muted at rest, primary on hover and press, the page colour while on and the disabled ink when disabled. A glyph that
 *  keeps its own colour (Delete's red) is the same in every state. */
void setCardChipImages(juce::DrawableButton& button, const juce::Drawable& icon, juce::Colour iconTint,
                       const synth::theme::Theme& theme, bool keepsOwnColour);

/** The bounds of the header chip component in slot `slot` (0 = rightmost) of a card `cardWidth` wide: slots step 24 px
 *  from the right edge less 10 (so the Delete chip clears the card's rounded corner by kFocusFillGap), the chip is
 * centred on the slot and on the header's 24 px band. */
juce::Rectangle<int> cardHeaderChipBounds(int cardWidth, int slot);

/** A chip component: clicks land only in its slot (kCardChipHitSide square), not in the ring room. Sets
 *  kCardChipProperty so a DrawableButton paints as the chip. */
template <typename ButtonBase>
class CardChipButton : public ButtonBase {
public:
    template <typename... Args>
    explicit CardChipButton(Args&&... args)
        : ButtonBase(std::forward<Args>(args)...) {
        this->getProperties().set(kCardChipProperty, true);
    }

    bool hitTest(int x, int y) override {
        return this->getLocalBounds().withSizeKeepingCentre(kCardChipHitSide, kCardChipHitSide).contains(x, y);
    }
};

} // namespace synth::ui
