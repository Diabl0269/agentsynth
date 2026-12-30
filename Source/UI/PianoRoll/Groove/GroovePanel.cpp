#include "GroovePanel.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/KeyGlide/SliderValueGlide.h"
#include "UI/PianoRoll/AmountSlider.h"
#include "UI/PianoRoll/PreviewSoundRow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

namespace {
constexpr int kPad = 10;
constexpr int kGap = 6;
constexpr int kRow = 22;
constexpr int kTabsHeight = 26;
constexpr int kSummaryHeight = 32;
constexpr int kButtonsHeight = 24;
constexpr int kLabelWidth = 56;

int heightFor(const PreviewSoundRow& sound) {
    return 2 * kPad + 3 * kRow + kTabsHeight + kSummaryHeight + sound.preferredHeight() + kButtonsHeight + 6 * kGap;
}
} // namespace

GroovePanel::GroovePanel(GrooveOffer offer, GrooveChoice choice)
    : offer_(std::move(offer))
    , choice_(choice)
    , amountSlider_(makeAmountSlider(kRow))
    , soundRow_(std::make_unique<PreviewSoundRow>("groove", offer_.sound, offer_.silentReason)) {
    setTitle("Groove");
    setComponentID("groovePanel");
    choice_.source = juce::jlimit(0, juce::jmax(0, (int)offer_.sources.size() - 1), choice_.source);
    if (choice_.mode == GrooveMode::Feel && offer_.sources.empty())
        choice_.mode = GrooveMode::Swing;

    initTabs();
    initRows();
    initButtons();
    int order = 0; // the panel opens with the keyboard on its first control: the tabs
    for (juce::Component* stop : std::initializer_list<juce::Component*>{
             modes_.get(), &sourceBox_, amountSlider_.get(), soundRow_.get(), &cancelButton_, &applyButton_})
        stop->setExplicitFocusOrder(++order);
    setSize(kWidth, heightFor(*soundRow_));
}

GroovePanel::~GroovePanel() { leave(); }

void GroovePanel::initTabs() {
    title_.setText("Groove", juce::dontSendNotification);
    title_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    title_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(title_);

    modes_ =
        std::make_unique<CardSegmentedSwitch>("Groove mode", juce::StringArray{"Swing", "Timing drift", "Clip feel"});
    modes_->setComponentID("grooveMode");
    modes_->setTooltip("Swing: off-beats land later. Timing drift: each note a little early or late. Clip feel: the "
                       "timing of another clip");
    modes_->setSegmentEnabled((int)GrooveMode::Feel, !offer_.sources.empty());
    modes_->setDisabledSegmentTooltip("Clip feel: there is no other clip with notes to copy from");
    modes_->setSelectedIndex((int)choice_.mode, juce::dontSendNotification);
    modes_->setGlidesSelection(true);
    modes_->onChange = [this](int index) { setMode((GrooveMode)index); };
    addAndMakeVisible(*modes_);
}

void GroovePanel::initRows() {
    const auto addLabel = [this](juce::Label& label, const juce::String& text) {
        label.setText(text, juce::dontSendNotification);
        label.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(label);
    };
    addLabel(gridLabel_, "Grid");
    addLabel(gridValue_, offer_.grid + ", follows Snap");
    addLabel(fromLabel_, "From");
    addLabel(amountLabel_, "Amount");
    for (auto& label : summaries_) {
        addLabel(label, {});
        label.setFont(juce::FontOptions(12.0f));
        label.setJustificationType(juce::Justification::topLeft);
        label.setMinimumHorizontalScale(1.0f);
    }

    for (std::size_t i = 0; i < offer_.sources.size(); ++i)
        sourceBox_.addItem(offer_.sources[i].label, (int)i + 1);
    sourceBox_.setTitle("Copy the feel from");
    sourceBox_.setComponentID("grooveSource");
    sourceBox_.setTooltip("The clip whose timing is copied. Its own grid is used, not the roll's Snap setting");
    sourceBox_.setSelectedId(choice_.source + 1, juce::dontSendNotification);
    sourceBox_.onChange = [this] {
        choice_.source = juce::jmax(0, sourceBox_.getSelectedId() - 1);
        changed();
    };
    addAndMakeVisible(sourceBox_);

    amountSlider_->setTitle("Amount");
    amountSlider_->setComponentID("grooveAmount");
    glideOnRestore(*amountSlider_, {});
    amountSlider_->onValueChange = [this] {
        choice_.amounts[(std::size_t)choice_.mode] = (int)std::lround(amountSlider_->getValue());
        changed();
    };
    addAndMakeVisible(*amountSlider_);

    soundRow_->onChange = [this](bool on) {
        if (!left_ && onSoundChanged)
            onSoundChanged(on);
    };
    addAndMakeVisible(*soundRow_);

    gridFade_ = std::make_unique<FadeVisibility>(std::vector<juce::Component*>{&gridLabel_, &gridValue_});
    fromFade_ = std::make_unique<FadeVisibility>(std::vector<juce::Component*>{&fromLabel_, &sourceBox_});
    const bool feel = choice_.mode == GrooveMode::Feel;
    gridFade_->snapTo(!feel);
    fromFade_->snapTo(feel);
    for (std::size_t i = 0; i < summaries_.size(); ++i) {
        summaryFades_[i] = std::make_unique<FadeVisibility>(std::vector<juce::Component*>{&summaries_[i]});
        summaryFades_[i]->snapTo(i == shownSummary_);
    }
    summaries_[shownSummary_].setText(summary(), juce::dontSendNotification);
    amountSlider_->setValue(choice_.amount(), juce::dontSendNotification);
    amountSlider_->setTooltip(amountTooltip());
}

void GroovePanel::initButtons() {
    cancelButton_.setTitle("Cancel");
    cancelButton_.setComponentID("grooveCancel");
    cancelButton_.setTooltip("Close without changing the notes (Esc)");
    cancelButton_.onClick = [this] { cancel(); };
    addAndMakeVisible(cancelButton_);
    applyButton_.setTitle("Apply");
    applyButton_.setComponentID("grooveApply");
    applyButton_.setTooltip("Move the notes to the dashed outlines, as one undo step (Return)");
    applyButton_.onClick = [this] { apply(); };
    addAndMakeVisible(applyButton_);
}

juce::String GroovePanel::summary() const {
    switch (choice_.mode) {
    case GrooveMode::Swing:
        return "Off-beats land later";
    case GrooveMode::Drift:
        return "Each note lands a little early or late";
    case GrooveMode::Feel:
        break;
    }
    return offer_.sources.empty() ? juce::String() : offer_.sources[(std::size_t)choice_.source].description;
}

juce::String GroovePanel::amountTooltip() const {
    switch (choice_.mode) {
    case GrooveMode::Swing:
        return "How late the off-beats land. 0% is straight on the grid";
    case GrooveMode::Drift:
        return "How far notes may land from the grid. 0% is straight on it";
    case GrooveMode::Feel:
        break;
    }
    return "How far the notes move towards the copied feel. 0% moves nothing, 100% is the full feel";
}

void GroovePanel::setMode(GrooveMode mode) {
    if (mode == choice_.mode || (mode == GrooveMode::Feel && offer_.sources.empty()))
        return;
    const double drawnAt = drawnProportionOf(*amountSlider_);
    choice_.mode = mode;
    modes_->setSelectedIndex((int)mode, juce::dontSendNotification);
    showMode(drawnAt);
    changed();
}

// The rows of the two kinds of mode share one place and cross-fade there, and the slider travels to the mode's own
// amount.
void GroovePanel::showMode(double amountDrawnAt) {
    const bool feel = choice_.mode == GrooveMode::Feel;
    gridFade_->setShown(!feel);
    fromFade_->setShown(feel);
    amountSlider_->setValue(choice_.amount(), juce::dontSendNotification);
    amountSlider_->setTooltip(amountTooltip());
    if (auto* glide = valueGlideOf(*amountSlider_); glide != nullptr && isShowing())
        glide->glideFrom(amountDrawnAt);
}

void GroovePanel::setSource(int index) { sourceBox_.setSelectedId(index + 1, juce::sendNotificationSync); }
void GroovePanel::setAmountPercent(int percent) { amountSlider_->setValue(percent, juce::sendNotificationSync); }

void GroovePanel::changed() {
    if (const auto text = summary(); text != summaries_[shownSummary_].getText()) {
        summaryFades_[shownSummary_]->setShown(false);
        shownSummary_ = 1 - shownSummary_;
        summaries_[shownSummary_].setText(text, juce::dontSendNotification);
        summaryFades_[shownSummary_]->setShown(true);
    }
    if (!left_ && onChanged)
        onChanged(choice_);
}

void GroovePanel::apply() {
    if (left_)
        return;
    if (onApply)
        onApply();
    cancel();
}

void GroovePanel::cancel() {
    leave();
    if (onClose)
        onClose();
    else
        closeHostingWindow(*this);
}

void GroovePanel::leave() {
    if (!std::exchange(left_, true) && onLeaving)
        onLeaving();
}

bool GroovePanel::keyPressed(const juce::KeyPress& key) {
    if (key.isKeyCode(juce::KeyPress::returnKey) && !key.getModifiers().isAnyModifierKeyDown()) {
        apply();
        return true;
    }
    return false;
}

void GroovePanel::paint(juce::Graphics& g) {
    synth::theme::fillPopoverContent(g, *this);
    const auto& c = synth::theme::themeOf(*this).colors;
    title_.setColour(juce::Label::textColourId, c.textPrimary);
    for (auto* label : {&gridLabel_, &gridValue_, &fromLabel_, &amountLabel_, &summaries_[0], &summaries_[1]})
        label->setColour(juce::Label::textColourId, c.textMuted);
}

void GroovePanel::resized() {
    auto area = getLocalBounds().reduced(kPad);
    const auto take = [&area](int height) {
        const auto row = area.removeFromTop(height);
        area.removeFromTop(kGap);
        return row;
    };
    title_.setBounds(take(kRow));
    modes_->setBounds(take(kTabsHeight));
    auto by = take(kRow);
    const auto label = by.removeFromLeft(kLabelWidth);
    gridLabel_.setBounds(label);
    fromLabel_.setBounds(label);
    gridValue_.setBounds(by);
    sourceBox_.setBounds(by);
    const auto summaryArea = take(kSummaryHeight);
    for (auto& text : summaries_)
        text.setBounds(summaryArea);
    auto amount = take(kRow);
    amountLabel_.setBounds(amount.removeFromLeft(kLabelWidth));
    amountSlider_->setBounds(amount);
    soundRow_->setBounds(take(soundRow_->preferredHeight()));
    auto buttons = area.removeFromTop(kButtonsHeight);
    applyButton_.setBounds(buttons.removeFromRight(72));
    buttons.removeFromRight(8);
    cancelButton_.setBounds(buttons.removeFromRight(72));
}

} // namespace synth::ui
