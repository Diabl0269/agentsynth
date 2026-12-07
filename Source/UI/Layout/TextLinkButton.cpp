#include "TextLinkButton.h"

#include <cmath>

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

TextLinkButton::TextLinkButton(const juce::String& text, juce::Justification justification, TextLinkRole role)
    : juce::Button(text)
    , justification_(justification)
    , role_(role) {
    setTitle(text);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void TextLinkButton::setJustification(juce::Justification justification) {
    justification_ = justification;
    repaint();
}

void TextLinkButton::setRole(TextLinkRole role) {
    if (role_ == role)
        return;
    role_ = role;
    repaint();
}

int TextLinkButton::getIdealWidth() const {
    const int pad = role_ == TextLinkRole::Link ? kTextLinkPadX : kTextLinkPillPadX;
    return (int)std::ceil(juce::GlyphArrangement::getStringWidth(textLinkFont(role_), getButtonText())) + 2 * pad;
}

void TextLinkButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        lf->drawTextLink(g, *this, justification_, highlighted, down, role_);
    else
        synth::theme::paintTextLink(g, *this, synth::theme::themeOf(*this), justification_, highlighted, down, role_);
}

} // namespace synth::ui
