#include "IconButton.h"

#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
// The text colours of the pill, as far between off and on as its fill has eased.
juce::Colour pillGlyphColour(const juce::Button& button, float on) {
    const auto colour = ButtonStateEase::mix(button.findColour(juce::TextButton::textColourOffId),
                                             button.findColour(juce::TextButton::textColourOnId), on);
    return button.isEnabled() ? colour : colour.withMultipliedAlpha(0.5f);
}
} // namespace

void paintGlyphPill(juce::Graphics& g, juce::Button& button, synth::theme::Glyph glyph, bool highlighted, bool down) {
    const auto fill = button.findColour(button.getToggleState() ? juce::TextButton::buttonOnColourId
                                                                : juce::TextButton::buttonColourId);
    button.getLookAndFeel().drawButtonBackground(g, button, fill, highlighted, down);
    synth::theme::paintGlyph(g, glyph, button.getLocalBounds().toFloat().reduced(6.0f, 3.0f),
                             pillGlyphColour(button, ButtonStateEase::current(button).on));
}

IconButton::IconButton(const juce::String& name, synth::theme::Glyph glyph, Style style)
    : SpaceClaimingButton<juce::Button>(name)
    , glyph_(glyph)
    , style_(style) {}

void IconButton::setGlyph(synth::theme::Glyph glyph) {
    glyph_ = glyph;
    repaint();
}

void IconButton::setGlyphWhenOn(synth::theme::Glyph glyph) {
    glyphWhenOn_ = glyph;
    repaint();
}

void IconButton::setOnColour(std::optional<juce::Colour> colour) {
    onColour_ = colour;
    repaint();
}

void IconButton::setOnTone(OnTone tone) {
    onTone_ = tone;
    repaint();
}

// The waiting state is the shared button ease's ring, so it fades with the other states.
void IconButton::setWaiting(bool waiting) {
    if (waiting == isWaiting())
        return;
    getProperties().set(ButtonStateEase::kRingProperty, waiting);
    repaint();
}

bool IconButton::isWaiting() const { return (bool)getProperties()[ButtonStateEase::kRingProperty]; }

synth::theme::Glyph IconButton::currentGlyph() const noexcept {
    return (getToggleState() && !isWaiting() && glyphWhenOn_) ? *glyphWhenOn_ : glyph_;
}

juce::Colour IconButton::glyphColour(bool highlighted, bool down) const {
    if (style_ == Style::Pill)
        return pillGlyphColour(*this, getToggleState() ? 1.0f : 0.0f);
    return synth::theme::iconButtonGlyphColour(synth::theme::themeOf(*this), *this, highlighted, down);
}

void IconButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    if (style_ == Style::Pill) {
        paintGlyphPill(g, *this, currentGlyph(), highlighted, down);
        if (forceFocusRingForTest)
            paintFocusRingAlways(g, getLocalBounds().toFloat(), *this, synth::theme::themeOf(*this).metrics.pillRadius);
        return;
    }
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        lf->drawIconButton(g, *this, highlighted, down);
    else
        synth::theme::paintIconButton(g, *this, synth::theme::themeOf(*this), highlighted, down);
}

} // namespace synth::ui
