// The transport bar's metronome options: opening the popover, keeping the options (restored and persisted next to
// "timelineMetronomeEnabled") and handing them to the engine's Metronome.
// docs/timeline/transport.md#metronome-and-count-in.

#include "Transport/Metronome.h"
#include "Transport/MetronomeOptions.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Timeline/MetronomeOptionsPanel.h"
#include "UI/Timeline/TimelineTransportBar.h"

namespace synth::ui {

namespace {

constexpr const char* kVolumeKey = "timelineMetronomeVolume";
constexpr const char* kSoundKey = "timelineMetronomeSound";
constexpr const char* kAccentKey = "timelineMetronomeAccent";
constexpr const char* kOnlyRecordingKey = "timelineMetronomeOnlyWhileRecording";
constexpr const char* kHalfBeatKey = "timelineMetronomeHalfBeat";

} // namespace

void TimelineTransportBar::restoreMetronomeOptions(juce::PropertiesFile& settings) {
    const MetronomeOptions defaults;
    metronomeOptions_->volume =
        juce::jlimit(0.0f, MetronomeOptions::kMaxVolume, (float)settings.getDoubleValue(kVolumeKey, defaults.volume));
    metronomeOptions_->sound =
        (ClickSound)juce::jlimit(0, kClickSoundCount - 1, settings.getIntValue(kSoundKey, (int)defaults.sound));
    metronomeOptions_->accentFirstBeat = settings.getBoolValue(kAccentKey, defaults.accentFirstBeat);
    metronomeOptions_->onlyWhileRecording = settings.getBoolValue(kOnlyRecordingKey, defaults.onlyWhileRecording);
    metronomeOptions_->halfBeat = settings.getBoolValue(kHalfBeatKey, defaults.halfBeat);
}

void TimelineTransportBar::setMetronomeOptions(const MetronomeOptions& options) {
    *metronomeOptions_ = options;
    if (metronome_ != nullptr)
        metronome_->setOptions(*metronomeOptions_);
    if (appProperties_ == nullptr || appProperties_->getUserSettings() == nullptr)
        return;
    auto* settings = appProperties_->getUserSettings();
    settings->setValue(kVolumeKey, (double)metronomeOptions_->volume);
    settings->setValue(kSoundKey, (int)metronomeOptions_->sound);
    settings->setValue(kAccentKey, metronomeOptions_->accentFirstBeat);
    settings->setValue(kOnlyRecordingKey, metronomeOptions_->onlyWhileRecording);
    settings->setValue(kHalfBeatKey, metronomeOptions_->halfBeat);
}

// The popover grows out of the metronome button, which is its trigger: a press on it while the popover is open closes
// it (never re-opens, never toggles the click). A second request through the key or the menu closes it the same way.
// The release that ends a hold is not a press outside, so the popover the hold opened stays.
const MetronomeOptions& TimelineTransportBar::getMetronomeOptions() const noexcept { return *metronomeOptions_; }

void TimelineTransportBar::openMetronomeOptions(juce::Component* otherAnchor) {
    const auto make = [this]() -> std::unique_ptr<juce::Component> {
        auto panel = std::make_unique<MetronomeOptionsPanel>(*metronomeOptions_, countInBars_);
        panel->onChange = [safe = juce::Component::SafePointer<TimelineTransportBar>(this)](const MetronomeOptions& o) {
            if (safe != nullptr)
                safe->setMetronomeOptions(o);
        };
        panel->onCountInChange = [safe = juce::Component::SafePointer<TimelineTransportBar>(this)](int bars) {
            if (safe != nullptr)
                safe->setCountInBars(bars);
        };
        return panel;
    };
    if (optionsSlot_ == nullptr)
        optionsSlot_ = std::make_unique<PopoverSlot>();
    juce::Component::SafePointer<MetronomeButton> button(&metronomeButton_);
    // Folded away, the popover grows from the More button that offered it.
    juce::Component* anchor = otherAnchor != nullptr ? otherAnchor : static_cast<juce::Component*>(&metronomeButton_);
    if (otherAnchor == nullptr && isFolded && isFolded(metronomeButton_) && foldedAnchor)
        anchor = foldedAnchor();
    PopoverOptions options{.trigger = anchor};
    if (otherAnchor == nullptr)
        options.holdGestureDown = [button] { return button != nullptr && button->isHoldGestureDown(); };
    optionsSlot_->open(make, anchor->getScreenBounds(), anchor, options);
}

juce::Component* TimelineTransportBar::getOpenMetronomeOptions() const {
    return optionsSlot_ != nullptr ? optionsSlot_->content() : nullptr;
}

} // namespace synth::ui
