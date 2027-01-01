// CardIconToggle.cpp -- see CardIconToggle.h.
#include "UI/Graph/CardWidgets/CardIconToggle.h"

#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Layout/ActionGlyphs.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/IconGlyphs.h"

namespace synth::ui {

static_assert(CardIconToggle::kSize == kCardChipSide, "the chip is the shared chip");

CardIconToggle::CardIconToggle(Glyph glyph, const juce::String& name, const juce::String& explanation)
    : juce::ToggleButton()
    , glyph_(glyph) {
    setTitle(name);
    setWantsKeyboardFocus(true);
    setClickingTogglesState(true);
    setButtonTooltip(*this, explanation);
    getProperties().set(kCardChipProperty, true);
}

bool CardIconToggle::hitTest(int x, int y) {
    return getLocalBounds().withSizeKeepingCentre(kCardChipHitSide, kCardChipHitSide).contains(x, y);
}

// juce::Button acts on either button. Taking the focus already draws it pressed (Button::focusGained reads the mouse),
// so a right press puts the state back instead of only staying out of the way: its release would click it otherwise.
void CardIconToggle::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu())
        setState(buttonNormal);
    else
        ToggleButton::mouseDown(e);
}

void CardIconToggle::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu())
        setState(isMouseOver() ? buttonOver : buttonNormal);
    else
        ToggleButton::mouseUp(e);
}

void CardIconToggle::setGlyphFilled(bool filled) {
    if (std::exchange(glyphFilled_, filled) != filled)
        repaint();
}

void CardIconToggle::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    // The fill, edge and ink ease between unlit and lit (and hover) rather than snapping. While the
    // ring (the chip's own edge) shows, a lit fill steps in from it.
    const bool enabled = isEnabled();
    const auto amounts = ButtonStateEase::update(*this, enabled && highlighted, enabled && down);
    const auto chip = cardChipIn(getLocalBounds());
    // Off, it looks as the header's drawable chips do, eased.
    paintCardChipSurface(g, *this, amounts, chip, 1.0f - 0.5f * amounts.off);
    const auto ink = ButtonStateEase::mix(cardChipInk(theme, amounts), theme.colors.textDisabled, amounts.off);
    // No larger than the header's drawable glyphs: on a thick-ringed theme that is the stepped fill's side.
    auto glyphArea = chip.reduced(juce::jmax(kCardChipGlyphInset, focusRingThickness(theme) + kCardChipFillGap));
    if (showsFocusFillStep(*this)) {
        // The ring and a lit fill's step-in take room from the chip: the glyph keeps clear of both, centred.
        const float ring = focusRingThickness(theme);
        const float clear = juce::jmax(ring + 1.0f, (ring + kCardChipFillGap) * amounts.on + 1.0f);
        glyphArea = glyphArea.getIntersection(chip.reduced(clear));
    }
    if (glyph_ == Glyph::response)
        paintResponseGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::spectrum)
        paintSpectrumGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::scope)
        paintScopeGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::envelope)
        paintEnvelopeGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::moves)
        paintMovesGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::edit)
        paintPencilGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::snapshots)
        paintSnapshotsGlyph(g, glyphArea, ink, glyphFilled_);
    else if (glyph_ == Glyph::fold)
        synth::theme::paintDisclosureChevron(
            g, chip.withSizeKeepingCentre(kCardFoldArrowSide, kCardFoldArrowSide).getIntersection(glyphArea), 0.0f,
            ink);
    else
        synth::theme::paintGlyph(g, synth::theme::Glyph::Detach, glyphArea,
                                 ink); // the pop-out mark every surface shares
    paintCardChipRing(g, *this, chip);
}

} // namespace synth::ui
