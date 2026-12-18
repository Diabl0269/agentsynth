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

void CardIconToggle::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    // The fill, edge and ink ease between unlit and lit (and hover) rather than snapping. The component is larger than
    // the chip, so the ring stands off the chip in its own room and a lit fill never changes size with focus.
    const auto amounts = ButtonStateEase::update(*this, highlighted, down);
    const auto chip = cardChipIn(getLocalBounds());
    paintCardChipSurface(g, *this, amounts, chip);
    const auto ink = cardChipInk(theme, amounts);
    auto glyphArea = chip.reduced(kCardChipGlyphInset);
    if (showsFocusFillStep(*this)) {
        // The ring and a lit fill's step-in take room from the chip: the glyph keeps clear of both, centred.
        const float ring = focusRingThickness(theme);
        const float clear = juce::jmax(ring + 1.0f, (ring + kFocusFillGap) * amounts.on + 1.0f);
        glyphArea = glyphArea.getIntersection(chip.reduced(clear));
    }
    if (glyph_ == Glyph::response)
        paintResponseGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::spectrum)
        paintSpectrumGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::scope)
        paintScopeGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::edit)
        paintPencilGlyph(g, glyphArea, ink);
    else
        synth::theme::paintGlyph(g, synth::theme::Glyph::Detach, glyphArea,
                                 ink); // the pop-out mark every surface shares
    paintCardChipRing(g, *this, chip);
}

} // namespace synth::ui
