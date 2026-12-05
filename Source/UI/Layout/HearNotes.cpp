#include "HearNotes.h"

#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/IconButton.h"

namespace synth::ui {

namespace {
constexpr int kHearNotesReleaseMs = 300; // the step sequencer's preview length
} // namespace

bool hearNotesEnabledIn(juce::PropertiesFile* settings) {
    return settings == nullptr || settings->getBoolValue(kHearNotesSettingsKey, true);
}

void setHearNotesEnabledIn(juce::PropertiesFile* settings, bool enabled) {
    if (settings == nullptr)
        return;
    settings->setValue(kHearNotesSettingsKey, enabled ? "1" : "0");
    settings->saveIfNeeded();
}

HearNotes::HearNotes(const juce::String& componentId)
    : button_(
          std::make_unique<IconButton>(actiontext::kHearNotes, synth::theme::Glyph::Speaker, IconButton::Style::Pill)) {
    button_->setComponentID(componentId);
    button_->setTitle(actiontext::kHearNotes);
    button_->setTooltip(actiontext::kHearNotesTip);
    button_->setClickingTogglesState(true);
    button_->setToggleState(true, juce::dontSendNotification);
    button_->setWantsKeyboardFocus(true);
    button_->setMouseClickGrabsKeyboardFocus(false); // the editor keeps its keys after a click
    button_->onClick = [this] { setHearNotesEnabledIn(file(), button_->getToggleState()); };
}

HearNotes::~HearNotes() {
    if (listened_ != nullptr)
        listened_->removeChangeListener(this);
}

juce::PropertiesFile* HearNotes::file() const { return settings_ != nullptr ? settings_->getUserSettings() : nullptr; }

void HearNotes::setSettings(juce::ApplicationProperties* settings) {
    if (listened_ != nullptr)
        listened_->removeChangeListener(this);
    settings_ = settings;
    listened_ = file();
    if (listened_ != nullptr)
        listened_->addChangeListener(this);
    sync();
}

bool HearNotes::isOn() const { return file() != nullptr ? hearNotesEnabledIn(file()) : button_->getToggleState(); }

bool HearNotes::shouldHear() {
    if (!isOn())
        return false;
    ++heard_;
    return true;
}

void HearNotes::sync() {
    if (file() != nullptr)
        button_->setToggleState(hearNotesEnabledIn(file()), juce::dontSendNotification);
}

void HearNotes::releaseLater(std::function<void()> release) {
    release_ = std::move(release);
    startTimer(kHearNotesReleaseMs);
}

void HearNotes::cancelRelease() {
    stopTimer();
    release_ = nullptr;
}

void HearNotes::timerCallback() {
    const auto release = std::move(release_);
    cancelRelease();
    if (release)
        release();
}

} // namespace synth::ui
