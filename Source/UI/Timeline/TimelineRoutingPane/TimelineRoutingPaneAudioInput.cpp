// Concern: TimelineRoutingPane's audio Input section (audio tracks) -- which input the track records from, its level,
// and whether the track plays it live (Monitor): what the controls say, the menu, and the one undoable edit a choice
// makes. The menu and the words are AudioInputMenu's pure functions. docs/timeline/tracks.md#the-input-row
#include "TimelineRoutingPane.h"

namespace synth::ui {

// The inputs on offer are asked for here, on a refresh, never from the meter tick (asking may probe the driver).
// Every other non-Automation track, with whether its sound reaches a mixer channel (the "Another track" rows).
std::vector<AudioInputTrackSource> TimelineRoutingPane::audioInputTrackSources() const {
    auto* inputs = host_ != nullptr ? host_->getAudioInputSurface() : nullptr;
    if (doc_ == nullptr || view_.isMidi)
        return {}; // a voice input is a device input: no other track, no whole mix
    return listAudioInputTrackSources(
        *doc_, track_, [inputs](synth::TrackId id) { return inputs != nullptr && inputs->trackHasMixerChannel(id); });
}

void TimelineRoutingPane::computeAudioInput(const synth::Track& track) {
    if (!view_.hasInputRow)
        return;
    auto* inputs = host_ != nullptr ? host_->getAudioInputSurface() : nullptr;
    const auto status = inputs != nullptr ? inputs->getAudioInputStatus() : synth::AudioInputStatus{};
    view_.audioInput = describeAudioInput(track.audioInput, status, audioInputTrackSources());
    view_.monitorIndex = static_cast<int>(track.monitorMode);
    view_.onlyBluetoothMic = status.onlyBluetoothInputs;
    const bool liveDevice = track.audioInput.kind == synth::AudioInputChoice::Kind::Device && !view_.audioInput.warning;
    const auto resolved = synth::resolveAudioInput(track.audioInput, status);
    view_.meterFirst = liveDevice ? resolved.firstChannel : 0;
    view_.meterCount = liveDevice && inputs != nullptr ? resolved.numChannels : 0;
}

// The screen-reader name carries the value, as on the MIDI row: a button's text is not read once it has a title.
void TimelineRoutingPane::applyAudioInputToChildren() {
    if (!view_.hasInputRow)
        return; // a section fading out keeps what it showed
    const auto& row = view_.audioInput;
    audioInput_.setButtonText(row.text);
    audioInput_.setWarning(row.warning);
    audioInput_.setMuted(row.muted);
    if (view_.isMidi) {
        applyVoiceInputToButton();
    } else {
        audioInput_.setTitle("Audio input, " + row.text);
        audioInput_.setTooltip(row.warning ? "Where this track records from. " + row.note
                                           : juce::String("Where this track records from. Click to choose an input."));
    }
    if (view_.meterCount > 0)
        inputMeter_.setChannelCount(view_.meterCount);
    monitorSwitch_.setSelectedIndex(view_.monitorIndex, juce::dontSendNotification);
}

void TimelineRoutingPane::openAudioInputMenu() {
    const auto* track = doc_ != nullptr ? doc_->getTrack(track_) : nullptr;
    auto* inputs = host_ != nullptr ? host_->getAudioInputSurface() : nullptr;
    if (track == nullptr || inputs == nullptr)
        return;
    const auto switches = audioInputSwitches();
    const auto status = inputs->getAudioInputStatus();
    auto menu = track->kind == synth::TrackKind::Midi
                    ? buildVoiceInputMenu(track->audioInput, status, &switches)
                    : buildAudioInputMenu(track->audioInput, status, audioInputTrackSources(), &switches);
    showInputMenu(menu, audioInput_, &TimelineRoutingPane::applyAudioInputChoice);
}

// The open menu's switch rows ask through the host each time, so a pane that is gone or rebound reads as no inputs. One
// read serves every row of a refresh tick, since asking may probe the driver.
AudioInputSwitches TimelineRoutingPane::audioInputSwitches() {
    struct Cache {
        synth::AudioInputStatus status;
        juce::uint32 readAt = 0;
        bool fresh = false;
    };
    auto cache = std::make_shared<Cache>();
    juce::Component::SafePointer<TimelineRoutingPane> safeThis(this);
    const auto surface = [safeThis]() -> TrackAudioInputSurface* {
        return safeThis != nullptr && safeThis->host_ != nullptr ? safeThis->host_->getAudioInputSurface() : nullptr;
    };
    AudioInputSwitches switches;
    switches.status = [surface, cache] {
        constexpr juce::uint32 kFreshMs = 50;
        const auto now = juce::Time::getMillisecondCounter();
        if (!cache->fresh || now - cache->readAt > kFreshMs) {
            auto* inputs = surface();
            cache->status = inputs != nullptr ? inputs->getAudioInputStatus() : synth::AudioInputStatus{};
            cache->readAt = now;
            cache->fresh = true;
        }
        return cache->status;
    };
    switches.set = [surface, cache](int firstJack, int numJacks, bool used) {
        cache->fresh = false;
        if (auto* inputs = surface())
            inputs->setDeviceInputsUsed(firstJack, numJacks, used);
    };
    return switches;
}

// The inputs are re-read at apply time, as the MIDI device menu re-reads its devices: a pick names the device open
// now. Turning inputs on lands later as a device change, which refreshes the pane.
void TimelineRoutingPane::applyAudioInputChoice(int menuId) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(track_) : nullptr;
    auto* inputs = host_ != nullptr ? host_->getAudioInputSurface() : nullptr;
    if (track == nullptr || inputs == nullptr || track->kind == synth::TrackKind::Automation)
        return;
    const bool voice = track->kind == synth::TrackKind::Midi;
    const auto action = resolveAudioInputMenuChoice(menuId, inputs->getAudioInputStatus(), audioInputTrackSources());
    switch (action.kind) {
    case AudioInputMenuAction::Kind::Nothing:
        return;
    case AudioInputMenuAction::Kind::TurnOnInputs:
        inputs->enableDeviceInputs();
        return;
    case AudioInputMenuAction::Kind::OpenAudioSettings:
        inputs->openAudioSettings();
        return;
    case AudioInputMenuAction::Kind::Pick:
        break;
    }
    using ChoiceKind = synth::AudioInputChoice::Kind;
    if (voice && action.choice.kind != ChoiceKind::Device && action.choice.kind != ChoiceKind::None)
        return; // a voice is a microphone: never the whole mix or another track
    auto* doc = doc_;
    const auto id = track_;
    const auto choice = action.choice;
    host_->performTrackEdit([doc, id, choice] { doc->setTrackAudioInput(id, choice); });
    refresh();
}

void TimelineRoutingPane::applyMonitorChoice(int index) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(track_) : nullptr;
    if (host_ == nullptr || track == nullptr || track->kind == synth::TrackKind::Automation || index < 0 || index > 2)
        return;
    auto* doc = doc_;
    const auto id = track_;
    const auto mode = static_cast<synth::MonitorMode>(index);
    host_->performTrackEdit([doc, id, mode] { doc->setTrackMonitorMode(id, mode); });
    refresh();
}

} // namespace synth::ui
