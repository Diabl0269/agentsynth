// CardIconToggle.cpp -- see CardIconToggle.h.
#include "UI/Graph/CardWidgets/CardIconToggle.h"

#include "UI/Layout/ActionGlyphs.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr float kCorner = 4.0f;
constexpr float kGlyphInset = 3.0f;
} // namespace

CardIconToggle::CardIconToggle(Glyph glyph, const juce::String& name, const juce::String& explanation)
    : juce::ToggleButton()
    , glyph_(glyph) {
    setTitle(name);
    setWantsKeyboardFocus(true);
    setClickingTogglesState(true);
    setButtonTooltip(*this, explanation);
}

void CardIconToggle::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    // The fill, edge and ink ease between unlit and lit (and hover) rather than snapping.
    const auto amounts = ButtonStateEase::update(*this, highlighted, down);
    const bool lit = amounts.on >= 1.0f;
    const auto blend = [&](auto colourFor) { return ButtonStateEase::blend(amounts, colourFor); };
    // A lit chip is the accent to its edge, which would swallow the ring: while the ring shows, the chip steps in from
    // it (focusSteppedFill) and the glyph keeps its place.
    const auto full = getLocalBounds().toFloat().reduced(1.0f);
    const auto area =
        lit ? focusSteppedFill(*this, synth::theme::themeOf(*this), full, getLocalBounds().toFloat()) : full;
    // A chip with its own surface, so the icon reads over the picture's curve and grid behind it.
    g.setColour(blend([&](bool on, bool hot, bool pressed) {
        return on ? colors.accent : colors.surface.withAlpha(0.92f).brighter(hot || pressed ? 0.12f : 0.0f);
    }));
    g.fillRoundedRectangle(area, kCorner);
    g.setColour(blend([&](bool on, bool, bool) { return on ? colors.accent : colors.border; }));
    g.drawRoundedRectangle(area, kCorner, 1.0f);
    const auto ink =
        blend([&](bool on, bool hot, bool) { return on ? colors.bg0 : (hot ? colors.textPrimary : colors.textMuted); });
    const auto glyphArea = full.reduced(kGlyphInset);
    if (glyph_ == Glyph::response)
        paintResponseGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::spectrum)
        paintSpectrumGlyph(g, glyphArea, ink);
    else if (glyph_ == Glyph::scope)
        paintScopeGlyph(g, glyphArea, ink);
    else
        paintWindowGlyph(g, glyphArea, ink);
    paintFocusRing(g, getLocalBounds().toFloat(), *this, kCorner);
}

} // namespace synth::ui
