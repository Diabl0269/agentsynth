// Concern: TimelineRoutingPane's Voice in row extras (MIDI tracks) -- the Notes switch (Exact pitch / Snap to key), the
// one-line "no song key" caption, the "Use <key>" suggestion and the test-mode probe of the live voice note.
// The row's input button, meter and Monitor switch are the Audio track's (TimelineRoutingPaneAudioInput.cpp).
// docs/timeline/tracks.md#voice-in
#include "TimelineRoutingPane.h"
#include "UI/Layout/LaneStateProbe.h"
#include "UI/Layout/TextLinkButton.h"
#include "UI/Timeline/TimelineRoutingPane/VoiceInputWords.h"

namespace synth::ui {

void TimelineRoutingPane::setupVoiceControls() {
    namespace words = voice_words;
    voiceNotes_.setComponentID("voiceNotesSwitch");
    voiceNotes_.setTooltip(words::notesTooltip());
    voiceNotes_.setDescription(words::notesDescription());
    voiceNotes_.onChange = [this](int index) { applyVoiceNotesChoice(index); };
    voiceKeyCaption_.setComponentID("voiceKeyCaption");
    voiceKeyCaption_.setText(words::noKeyCaption(), juce::dontSendNotification);
    voiceKeyCaption_.setTitle(words::noKeyCaption());
    voiceKeyCaption_.setTooltip(words::noKeyTooltip());
    voiceKeySuggestion_->setComponentID("voiceKeySuggestion");
    voiceKeySuggestion_->setDescription(words::useKeyDescription());
    voiceKeySuggestion_->onClick = [this] { useSuggestedVoiceKey(); };
    // The live voice note, read when asked: the engine's sounding pitch, the note-ons so far, the snap choice and the
    // key the humming suggests.
    voiceProbe_ = makeLaneStateProbe("voiceMonitorState", [this](juce::DynamicObject& into) {
        const auto* track = doc_ != nullptr ? doc_->getTrack(track_) : nullptr;
        auto* inputs = host_ != nullptr ? host_->getAudioInputSurface() : nullptr;
        const auto info =
            inputs != nullptr && track != nullptr ? inputs->getVoiceMonitorInfo(track_) : VoiceMonitorInfo{};
        into.setProperty("pitch", info.pitch);
        into.setProperty("noteOns", info.noteOns);
        into.setProperty("snap", track != nullptr && track->voiceSnapToKey);
        into.setProperty("suggestedKey",
                         info.suggestedKey ? synth::keyDisplayName(*info.suggestedKey) : juce::String());
    });
    addAndMakeVisible(*voiceProbe_);
}

// The song key is read with the track's choice: Snap to key with no song key plays at the exact pitch, and the pane
// says so.
void TimelineRoutingPane::computeVoice(const synth::Track& track) {
    view_.hasVoiceInput = track.hasVoiceInput();
    view_.voiceSnap = view_.hasVoiceInput && track.voiceSnapToKey;
    if (!view_.voiceSnap)
        return;
    auto* inputs = host_ != nullptr ? host_->getAudioInputSurface() : nullptr;
    view_.songKeyMissing = inputs == nullptr || !inputs->getSongKey().has_value();
    if (view_.songKeyMissing && inputs != nullptr)
        view_.suggestedKey = inputs->getVoiceMonitorInfo(track_).suggestedKey;
}

void TimelineRoutingPane::applyVoiceInputToButton() {
    namespace words = voice_words;
    audioInput_.setTitle(words::inputTitle(view_.audioInput.text));
    audioInput_.setTooltip(words::inputTooltip(view_.audioInput.warning, view_.audioInput.note));
    audioInput_.setDescription(words::inputDescription());
}

void TimelineRoutingPane::applyVoiceToChildren() {
    namespace words = voice_words;
    if (!view_.isMidi)
        return; // a row fading out keeps what it showed
    voiceNotes_.setSelectedIndex(view_.voiceSnap ? 1 : 0, juce::dontSendNotification);
    if (view_.suggestedKey) {
        voiceKeySuggestion_->setButtonText(words::useKeyText(*view_.suggestedKey));
        voiceKeySuggestion_->setTitle(words::useKeyText(*view_.suggestedKey));
        voiceKeySuggestion_->setTooltip(words::useKeyTooltip(*view_.suggestedKey));
    }
}

// The caption shows while snapping has no key to snap to; the link joins it once the humming suggests one.
void TimelineRoutingPane::showVoiceKeyControls() {
    voiceKeyCaptionFade_.setShown(view_.hasVoiceInput && view_.songKeyMissing);
    voiceKeySuggestionFade_.setShown(view_.hasVoiceInput && view_.songKeyMissing && view_.suggestedKey.has_value());
}

// The 15 Hz tick: re-reads the song key and the suggestion only for a voice track that snaps, and touches the view
// only when one of them changed.
bool TimelineRoutingPane::pollVoiceKey() {
    if (!view_.hasVoiceInput || !view_.voiceSnap || host_ == nullptr)
        return false;
    auto* inputs = host_->getAudioInputSurface();
    if (inputs == nullptr)
        return false;
    const bool missing = !inputs->getSongKey().has_value();
    const auto suggested = missing ? inputs->getVoiceMonitorInfo(track_).suggestedKey : std::nullopt;
    if (missing == view_.songKeyMissing && sameKey(suggested, view_.suggestedKey))
        return false;
    view_.songKeyMissing = missing;
    view_.suggestedKey = suggested;
    applyVoiceToChildren();
    showVoiceKeyControls();
    layoutSections();
    repaint();
    return true;
}

void TimelineRoutingPane::applyVoiceNotesChoice(int index) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(track_) : nullptr;
    if (host_ == nullptr || track == nullptr || !track->hasVoiceInput() || index < 0 || index > 1)
        return;
    auto* doc = doc_;
    const auto id = track_;
    const bool snap = index == 1;
    host_->performTrackEdit([doc, id, snap] { doc->setTrackVoiceSnap(id, snap); });
    refresh();
}

void TimelineRoutingPane::useSuggestedVoiceKey() {
    auto* inputs = host_ != nullptr ? host_->getAudioInputSurface() : nullptr;
    if (inputs == nullptr || !view_.suggestedKey)
        return;
    inputs->setSongKey(view_.suggestedKey);
    inputs->clearVoiceKeyWeights(track_);
    refresh();
}

} // namespace synth::ui
