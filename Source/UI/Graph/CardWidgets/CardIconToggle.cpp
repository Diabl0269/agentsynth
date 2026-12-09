// CardIconToggle.cpp -- see CardIconToggle.h.
#include "UI/Graph/CardWidgets/CardIconToggle.h"

#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Layout/ActionGlyphs.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

CardIconToggle::CardIconToggle(Glyph glyph, const juce::String& name, const juce::String& explanation,
                               Placement placement)
    : juce::ToggleButton()
    , glyph_(glyph)
    , placement_(placement) {
    setTitle(name);
    setWantsKeyboardFocus(true);
    setClickingTogglesState(true);
    setButtonTooltip(*this, explanation);
    if (placement == Placement::inHeader)
        getProperties().set(kCardChipProperty, true);
}

bool CardIconToggle::hitTest(int x, int y) {
    if (placement_ == Placement::onPicture)
        return juce::ToggleButton::hitTest(x, y);
    return getLocalBounds().withSizeKeepingCentre(kCardChipHitSide, kCardChipHitSide).contains(x, y);
}

void CardIconToggle::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    // The fill, edge and ink ease between unlit and lit (and hover) rather than snapping.
    const auto amounts = ButtonStateEase::update(*this, highlighted, down);
    const bool header = placement_ == Placement::inHeader;
    // On a picture the chip fills its bounds, so a lit chip is the accent to the edge, which would swallow the ring:
    // while the ring shows, it steps in from it (focusSteppedFill) and the glyph keeps its place. A header chip has
    // room around it and its ring stands off the chip, so the fill never changes size.
    const auto full = header ? cardChipIn(getLocalBounds()) : getLocalBounds().toFloat().reduced(1.0f);
    const auto area =
        (!header && amounts.on >= 1.0f) ? focusSteppedFill(*this, theme, full, getLocalBounds().toFloat()) : full;
    paintCardChipSurface(g, theme, amounts, area);
    const auto ink = cardChipInk(theme, amounts);
    const auto glyphArea = full.reduced(kCardChipGlyphInset);
    if (glyph_ == Glyph::response)
        paintResponseGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::spectrum)
        paintSpectrumGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::scope)
        paintScopeGlyph(g, glyphArea, ink);
    else
        paintWindowGlyph(g, glyphArea, ink);
    if (header)
        paintCardChipRing(g, *this, full);
    else
        paintFocusRing(g, getLocalBounds().toFloat(), *this, kCardChipCorner);
}

} // namespace synth::ui
