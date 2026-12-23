#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

// Padding either side of the link text: the focus ring spans the text grown by this and the control's full height
// (size a link to getIdealWidth so the ring is flush with its bounds), and the text of a left- or right-justified link
// sits kTextLinkPadX in from its edge so the ring never cuts a glyph.
constexpr int kTextLinkPadX = 4;
constexpr float kTextLinkFontHeight = 11.0f;

// What the button is for ("pills by role"): a Link leaves the app (a coloured word, underlined
// on hover); a Secondary action is the quiet card pill (the Drum Kit "Show all" look); the Primary action of a card is
// the filled accent pill, one per card.
enum class TextLinkRole : int { Link, Secondary, Primary };

// A pill's text sits kTextLinkPillPadX in from its edge; a Secondary pill is up to kTextLinkPillHeight high (less in a
// shorter row) and a Primary one up to kTextLinkPrimaryHeight, both centred in the control's bounds.
constexpr int kTextLinkPillPadX = 8;
constexpr int kTextLinkPillHeight = 20;
constexpr int kTextLinkPrimaryHeight = 28;
constexpr float kTextLinkPrimaryFontHeight = 13.0f;

// The one font every text link paints and measures with (the Primary pill's is larger and bold).
inline juce::Font textLinkFont(TextLinkRole role = TextLinkRole::Link) {
    return role == TextLinkRole::Primary ? juce::Font{juce::FontOptions(kTextLinkPrimaryFontHeight).withStyle("Bold")}
                                         : juce::Font{juce::FontOptions(kTextLinkFontHeight)};
}

// The one text button of the app that is a word or two ("Show all", "Show on canvas >", "Get Pro"): a juce::Button
// whose look follows its role. A Link paints its text in the accent colour, brighter and underlined while hovered,
// dimmed while disabled; the pills ease hover and press (ButtonStateEase). Looks are defined once, in
// AppLookAndFeel::drawTextLink. The text is also the accessible title; description, tooltip and focus
// policy stay with the call site.
class TextLinkButton : public juce::Button {
public:
    explicit TextLinkButton(const juce::String& text,
                            juce::Justification justification = juce::Justification::centredLeft,
                            TextLinkRole role = TextLinkRole::Link);

    TextLinkRole getRole() const noexcept { return role_; }

    /** A Link that offers the paid plan: the theme's violet, underlined at rest too, instead of the accent. */
    void useUpgradeHue() { upgradeHue_ = true; }
    bool isUpgradeHue() const noexcept { return upgradeHue_; }

    void setJustification(juce::Justification justification);
    juce::Justification getJustification() const noexcept { return justification_; }

    // Narrowest width that shows the whole text with its ring pad on both sides.
    int getIdealWidth() const;

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    juce::Justification justification_;
    TextLinkRole role_;
    bool upgradeHue_ = false;
};

} // namespace synth::ui
