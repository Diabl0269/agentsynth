#include "NormalizeLevelPanel.h"

#include "Timeline/AudioClipProcess.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kWidth = 220;
constexpr int kRowHeight = 24;
constexpr int kGap = 6;
constexpr int kPad = 8;
constexpr int kCaptionWidth = 80;
constexpr int kUnitWidth = 28;
constexpr const char* kFieldTitle = "Peak level after Normalize, from -50 to 0 dB";
} // namespace

NormalizeLevelPanel::NormalizeLevelPanel(double levelDb) {
    caption_.setText("Peak level", juce::dontSendNotification);
    unit_.setText("dB", juce::dontSendNotification);
    field_.setTitle(kFieldTitle);
    field_.setTooltip(kFieldTitle);
    field_.setSelectAllWhenFocused(true);
    field_.setInputRestrictions(6, "-0123456789.");
    field_.setText(synth::normalizeLevelText(levelDb), false);
    field_.onReturnKey = [this] { apply(); };
    field_.onTextChange = [this] { showError(false); };
    applyButton_.setTitle("Normalize to this level");
    applyButton_.setTooltip("Normalize to this level (Return)");
    applyButton_.onClick = [this] { apply(); };
    error_.setJustificationType(juce::Justification::centredLeft);
    for (auto* child : std::initializer_list<juce::Component*>{&caption_, &field_, &unit_, &applyButton_})
        addAndMakeVisible(child);
    addChildComponent(error_); // takes the caption's place, so the panel never changes size
    setTitle("Normalize to a level");
    setSize(kWidth, 2 * kPad + 2 * kRowHeight + kGap);
}

bool NormalizeLevelPanel::apply() {
    const auto level = synth::parseNormalizeLevel(field_.getText());
    if (!level) {
        showError(true);
        return false;
    }
    if (onApply)
        onApply(*level);
    return true;
}

void NormalizeLevelPanel::showError(bool show) {
    error_.setText(show ? "-50 to 0" : "", juce::dontSendNotification);
    error_.setVisible(show);
    caption_.setVisible(!show);
}

void NormalizeLevelPanel::appUndoneOrRedone() {
    if (onDone)
        onDone();
}

// Typing starts in the field as soon as the popover is up.
void NormalizeLevelPanel::parentHierarchyChanged() {
    if (focusGiven_ || !isShowing())
        return;
    focusGiven_ = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<juce::TextEditor>(&field_)] {
        if (safe != nullptr && safe->isShowing())
            safe->grabKeyboardFocus();
    });
}

void NormalizeLevelPanel::resized() {
    auto area = getLocalBounds().reduced(kPad);
    auto row = area.removeFromTop(kRowHeight);
    caption_.setBounds(row.removeFromLeft(kCaptionWidth));
    error_.setBounds(caption_.getBounds());
    unit_.setBounds(row.removeFromRight(kUnitWidth));
    field_.setBounds(row);
    area.removeFromTop(kGap);
    applyButton_.setBounds(area.removeFromTop(kRowHeight));
}

void NormalizeLevelPanel::paint(juce::Graphics& g) {
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        error_.setColour(juce::Label::textColourId, lf->getTheme().colors.warning);
    juce::Component::paint(g);
}

} // namespace synth::ui
