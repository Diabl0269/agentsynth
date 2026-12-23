// DrumIdeasSliderRow: the name, count and slider of one side of the drum Ideas popover (see DrumIdeasSliderRow.h).

#include "DrumIdeasSliderRow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kLabelHeight = 16;
constexpr int kSliderHeight = 22;
constexpr int kFewWidth = 32;
constexpr int kManyWidth = 40;
constexpr float kNameFont = 11.5f;
constexpr float kSmallFont = 10.5f;
} // namespace

DrumIdeasSliderRow::DrumIdeasSliderRow(const juce::String& name, const juce::String& tooltip)
    : name_({}, name) {
    for (auto* label : {&name_, &count_}) {
        label->setInterceptsMouseClicks(false, false);
        label->setBorderSize({});
        label->setMinimumHorizontalScale(1.0f);
        label->setFont(theme::AppLookAndFeel::uiSemiBoldFont(kNameFont));
        addAndMakeVisible(*label);
    }
    slider_.setRange(0.0, 100.0, 1.0);
    slider_.setValue(40.0, juce::dontSendNotification);
    slider_.setTitle(name);
    slider_.setTooltip(tooltip);
    slider_.setWantsKeyboardFocus(true); // a slider without a text box is not a Tab stop by default
    slider_.textFromValueFunction = [this](double) { return count_.getText() + " hits"; };
    addAndMakeVisible(slider_);
    applyColours();
}

void DrumIdeasSliderRow::setCount(int hits) {
    if (hits >= 0)
        count_.setText("about " + juce::String(hits), juce::dontSendNotification);
}

void DrumIdeasSliderRow::applyColours() {
    const auto& c = theme::themeOf(*this).colors;
    name_.setColour(juce::Label::textColourId, c.textPrimary);
    count_.setColour(juce::Label::textColourId, c.accent);
}

void DrumIdeasSliderRow::resized() {
    auto area = getLocalBounds();
    auto top = area.removeFromTop(kLabelHeight);
    name_.setBounds(top.removeFromLeft(theme::AppLookAndFeel::uiTextWidth(name_.getText(), kNameFont) + 12));
    count_.setBounds(top);
    auto row = area.removeFromTop(kSliderHeight);
    row.removeFromLeft(kFewWidth);
    row.removeFromRight(kManyWidth);
    slider_.setBounds(row);
}

void DrumIdeasSliderRow::paint(juce::Graphics& g) {
    const auto& c = theme::themeOf(*this).colors;
    g.setColour(c.textMuted);
    g.setFont(theme::AppLookAndFeel::uiFont(kSmallFont));
    auto row = getLocalBounds().withTrimmedTop(kLabelHeight).withHeight(kSliderHeight);
    g.drawText("Few", row.removeFromLeft(kFewWidth), juce::Justification::centredLeft, false);
    g.drawText("Many", row.removeFromRight(kManyWidth), juce::Justification::centredRight, false);
}

} // namespace synth::ui
