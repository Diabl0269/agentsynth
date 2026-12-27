#include "QuantiseAmountPanel.h"
#include "UI/Controls/FineDrag/FineDragSlider.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

namespace {
constexpr int kPad = 10;
constexpr int kRow = 22;
constexpr int kGridW = 36;
} // namespace

QuantiseAmountPanel::QuantiseAmountPanel(const juce::String& grid, int amountPercent)
    : amountSlider_(std::make_unique<FineDragSlider>()) {
    setTitle("Quantise amount");
    setComponentID("quantiseAmountPanel");

    title_.setText("Quantise amount", juce::dontSendNotification);
    title_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    title_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(title_);
    gridLabel_.setText(grid, juce::dontSendNotification);
    gridLabel_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(gridLabel_);

    amountSlider_->setSliderStyle(juce::Slider::LinearHorizontal);
    amountSlider_->setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, kRow);
    amountSlider_->setRange(0.0, 100.0, 5.0);
    amountSlider_->setTextValueSuffix("%");
    amountSlider_->setTitle("Quantise amount, " + grid + " grid");
    amountSlider_->setComponentID("quantiseAmountSlider");
    amountSlider_->setTooltip("How far the notes move to the " + grid +
                              " grid, the one that suits this clip. 100% is right on it");
    amountSlider_->setValue(juce::jlimit(0, 100, amountPercent), juce::dontSendNotification);
    amountSlider_->onValueChange = [this] {
        if (onChanged)
            onChanged(this->amountPercent());
    };
    addAndMakeVisible(*amountSlider_);

    cancelButton_.setTitle("Cancel");
    cancelButton_.setComponentID("quantiseAmountCancel");
    cancelButton_.setTooltip("Close without changing the notes (Esc)");
    cancelButton_.onClick = [this] { cancel(); };
    addAndMakeVisible(cancelButton_);
    applyButton_.setTitle("Apply");
    applyButton_.setComponentID("quantiseAmountApply");
    applyButton_.setTooltip("Move the notes, as one undo step (Return)");
    applyButton_.onClick = [this] { apply(); };
    addAndMakeVisible(applyButton_);

    setWantsKeyboardFocus(true);
    setSize(kWidth, kHeight);
}

QuantiseAmountPanel::~QuantiseAmountPanel() {
    if (onClosed)
        onClosed();
}

int QuantiseAmountPanel::amountPercent() const { return (int)std::lround(amountSlider_->getValue()); }

void QuantiseAmountPanel::setAmountPercent(int percent) {
    amountSlider_->setValue(percent, juce::sendNotificationSync);
}

void QuantiseAmountPanel::apply() {
    if (onApply)
        onApply(amountPercent());
    closeHostingWindow(*this);
}

void QuantiseAmountPanel::cancel() { closeHostingWindow(*this); }

bool QuantiseAmountPanel::keyPressed(const juce::KeyPress& key) {
    if (key.isKeyCode(juce::KeyPress::returnKey) && !key.getModifiers().isAnyModifierKeyDown()) {
        apply();
        return true;
    }
    return false;
}

void QuantiseAmountPanel::paint(juce::Graphics& g) {
    synth::theme::fillPopoverContent(g, *this);
    const auto& c = synth::theme::themeOf(*this).colors;
    title_.setColour(juce::Label::textColourId, c.textPrimary);
    gridLabel_.setColour(juce::Label::textColourId, c.textMuted);
}

void QuantiseAmountPanel::resized() {
    auto area = getLocalBounds().reduced(kPad);
    title_.setBounds(area.removeFromTop(kRow));
    area.removeFromTop(2);
    auto amount = area.removeFromTop(kRow);
    gridLabel_.setBounds(amount.removeFromLeft(kGridW));
    amountSlider_->setBounds(amount);
    area.removeFromTop(4);
    auto buttons = area.removeFromTop(24);
    applyButton_.setBounds(buttons.removeFromRight(72));
    buttons.removeFromRight(8);
    cancelButton_.setBounds(buttons.removeFromRight(72));
}

} // namespace synth::ui
