#include "UI/Assistant/KnowledgeCard/KnowledgeSwitch.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr float kLabelFontSize = 12.0f;
constexpr int kLabelGap = 8;
constexpr int kRingPad = 4; // room between the focus ring and the pill or the words

juce::Font labelFont() { return synth::theme::AppLookAndFeel::uiFont(kLabelFontSize); }
} // namespace

KnowledgeSwitch::KnowledgeSwitch()
    : glide_(*this) {
    setClickingTogglesState(true);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
}

void KnowledgeSwitch::setIsTabStop(bool stop) { setWantsKeyboardFocus(stop); }

void KnowledgeSwitch::setLabel(const juce::String& text, LabelSide side) {
    label_ = text;
    side_ = side;
    repaint();
}

void KnowledgeSwitch::setOn(bool on, bool animate) {
    setToggleState(on, juce::dontSendNotification);
    glide_.retarget(on, animate);
    repaint();
}

int KnowledgeSwitch::idealWidth() const {
    if (side_ == LabelSide::None || label_.isEmpty())
        return SwitchGlide::kWidth + 2 * kRingPad;
    return SwitchGlide::kWidth + kLabelGap + juce::GlyphArrangement::getStringWidthInt(labelFont(), label_) + 2 +
           2 * kRingPad;
}

bool KnowledgeSwitch::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey) {
        if (isEnabled())
            triggerClick();
        return true;
    }
    return juce::ToggleButton::keyPressed(key);
}

void KnowledgeSwitch::paintButton(juce::Graphics& g, bool highlighted, bool) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    const float fade = isEnabled() ? 1.0f : 0.5f;
    auto area = getLocalBounds().reduced(kRingPad, 0);
    juce::Rectangle<int> pill;
    juce::Rectangle<int> text;
    if (side_ == LabelSide::Left) {
        pill =
            area.removeFromRight(SwitchGlide::kWidth).withSizeKeepingCentre(SwitchGlide::kWidth, SwitchGlide::kHeight);
        area.removeFromRight(kLabelGap);
        text = area;
    } else {
        pill =
            area.removeFromLeft(SwitchGlide::kWidth).withSizeKeepingCentre(SwitchGlide::kWidth, SwitchGlide::kHeight);
        area.removeFromLeft(kLabelGap);
        text = area;
    }
    glide_.paint(
        g, pill.toFloat(),
        {colours.accent.withMultipliedAlpha(fade), colours.textMuted.withMultipliedAlpha(fade), colours.surface});
    if (side_ != LabelSide::None && label_.isNotEmpty()) {
        g.setFont(labelFont());
        g.setColour((highlighted ? colours.textPrimary : colours.textPrimary.withMultipliedAlpha(0.92f))
                        .withMultipliedAlpha(fade));
        g.drawText(label_, text,
                   side_ == LabelSide::Left ? juce::Justification::centredRight : juce::Justification::centredLeft,
                   true);
    }
    paintFocusRing(g, getLocalBounds().toFloat().reduced(1.0f), *this, 3.0f);
}

} // namespace synth::ui
