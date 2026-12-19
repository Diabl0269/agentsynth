#include "GrooveFeelPanel.h"
#include "UI/Controls/FineDrag/FineDragSlider.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kPad = 10;
constexpr int kRow = 22;
constexpr int kLabelW = 56;
} // namespace

GrooveFeelPanel::GrooveFeelPanel(std::vector<Source> sources, int selected, int amountPercent)
    : sources_(std::move(sources))
    , amountSlider_(std::make_unique<FineDragSlider>()) {
    setTitle("Feel of another clip");
    setComponentID("grooveFeelPanel");

    title_.setText("Feel of another clip", juce::dontSendNotification);
    title_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    title_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(title_);

    fromLabel_.setText("From", juce::dontSendNotification);
    fromLabel_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(fromLabel_);
    amountLabel_.setText("Amount", juce::dontSendNotification);
    amountLabel_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(amountLabel_);

    for (std::size_t i = 0; i < sources_.size(); ++i)
        sourceBox_.addItem(sources_[i].label, (int)i + 1);
    sourceBox_.setTitle("Copy the feel from");
    sourceBox_.setComponentID("grooveFeelSource");
    sourceBox_.setTooltip("The clip whose timing is copied. Its own grid is used, not the roll's Snap setting");
    sourceBox_.onChange = [this] { changed(); };
    addAndMakeVisible(sourceBox_);

    summary_.setJustificationType(juce::Justification::topLeft);
    summary_.setMinimumHorizontalScale(1.0f);
    summary_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(summary_);

    amountSlider_->setSliderStyle(juce::Slider::LinearHorizontal);
    amountSlider_->setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, kRow);
    amountSlider_->setRange(0.0, 100.0, 5.0);
    amountSlider_->setTextValueSuffix("%");
    amountSlider_->setTitle("Amount");
    amountSlider_->setComponentID("grooveFeelAmount");
    amountSlider_->setTooltip(
        "How far the notes move towards the copied feel. 0% moves nothing, 100% is the full feel");
    amountSlider_->onValueChange = [this] { changed(); };
    addAndMakeVisible(*amountSlider_);

    cancelButton_.setTitle("Cancel");
    cancelButton_.setComponentID("grooveFeelCancel");
    cancelButton_.setTooltip("Close without changing the notes (Esc)");
    cancelButton_.onClick = [this] { cancel(); };
    addAndMakeVisible(cancelButton_);
    applyButton_.setTitle("Apply");
    applyButton_.setComponentID("grooveFeelApply");
    applyButton_.setTooltip("Move the notes to the copied feel, as one undo step (Return)");
    applyButton_.onClick = [this] { apply(); };
    addAndMakeVisible(applyButton_);

    setWantsKeyboardFocus(true);
    setSize(kWidth, kHeight);

    sourceBox_.setSelectedId(juce::jlimit(0, juce::jmax(0, (int)sources_.size() - 1), selected) + 1,
                             juce::dontSendNotification);
    amountSlider_->setValue(juce::jlimit(0, 100, amountPercent), juce::dontSendNotification);
    settled_ = true;
    summary_.setText(sources_.empty() ? juce::String() : sources_[(std::size_t)selectedSource()].description,
                     juce::dontSendNotification);
}

GrooveFeelPanel::~GrooveFeelPanel() {
    if (onClosed)
        onClosed();
}

int GrooveFeelPanel::selectedSource() const { return juce::jmax(0, sourceBox_.getSelectedId() - 1); }
int GrooveFeelPanel::amountPercent() const { return (int)std::lround(amountSlider_->getValue()); }

void GrooveFeelPanel::setSelectedSource(int index) {
    sourceBox_.setSelectedId(index + 1, juce::dontSendNotification);
    changed();
}

void GrooveFeelPanel::setAmountPercent(int percent) {
    amountSlider_->setValue(percent, juce::dontSendNotification);
    changed();
}

void GrooveFeelPanel::changed() {
    if (!settled_ || sources_.empty())
        return;
    summary_.setText(sources_[(std::size_t)selectedSource()].description, juce::dontSendNotification);
    if (onChanged)
        onChanged(selectedSource(), amountPercent());
}

void GrooveFeelPanel::apply() {
    if (sources_.empty())
        return;
    if (onApply)
        onApply(selectedSource(), amountPercent());
    closeHostingWindow(*this);
}

void GrooveFeelPanel::cancel() { closeHostingWindow(*this); }

bool GrooveFeelPanel::keyPressed(const juce::KeyPress& key) {
    if (key.isKeyCode(juce::KeyPress::returnKey) && !key.getModifiers().isAnyModifierKeyDown()) {
        apply();
        return true;
    }
    return false;
}

void GrooveFeelPanel::paint(juce::Graphics& g) {
    juce::Colour bg = juce::Colours::darkgrey.darker(0.4f);
    juce::Colour border = juce::Colours::grey.darker();
    juce::Colour text = juce::Colours::white;
    juce::Colour muted = juce::Colours::grey;
    float radius = 6.0f;
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel())) {
        const auto& c = lf->getTheme().colors;
        bg = c.surface;
        border = c.border;
        text = c.textPrimary;
        muted = c.textMuted;
        radius = lf->getTheme().metrics.cornerRadius;
    }
    const auto b = getLocalBounds().toFloat();
    g.setColour(bg);
    g.fillRoundedRectangle(b, radius);
    g.setColour(border);
    g.drawRoundedRectangle(b.reduced(0.5f), radius, 1.0f);
    title_.setColour(juce::Label::textColourId, text);
    fromLabel_.setColour(juce::Label::textColourId, muted);
    amountLabel_.setColour(juce::Label::textColourId, muted);
    summary_.setColour(juce::Label::textColourId, muted);
}

void GrooveFeelPanel::resized() {
    auto area = getLocalBounds().reduced(kPad);
    title_.setBounds(area.removeFromTop(kRow));
    area.removeFromTop(4);
    auto from = area.removeFromTop(kRow);
    fromLabel_.setBounds(from.removeFromLeft(kLabelW));
    sourceBox_.setBounds(from);
    area.removeFromTop(4);
    summary_.setBounds(area.removeFromTop(32));
    auto amount = area.removeFromTop(kRow);
    amountLabel_.setBounds(amount.removeFromLeft(kLabelW));
    amountSlider_->setBounds(amount);
    area.removeFromTop(8);
    auto buttons = area.removeFromTop(24);
    applyButton_.setBounds(buttons.removeFromRight(72));
    buttons.removeFromRight(8);
    cancelButton_.setBounds(buttons.removeFromRight(72));
}

} // namespace synth::ui
