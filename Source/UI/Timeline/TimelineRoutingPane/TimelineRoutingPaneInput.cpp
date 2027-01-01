// Concern: TimelineRoutingPane's Input row (MIDI tracks) -- which device or canvas module, and which MIDI channel,
// records into the track: what the two buttons say, what they open, and the one undoable edit a choice makes.
// docs/timeline/tracks.md#the-input-row
#include "TimelineRoutingPane.h"
#include "UI/Graph/CableColour.h"
#include "UI/Timeline/TimelineRoutingPane/MidiInputState.h"

namespace synth::ui {

namespace {
juce::String channelText(int channel) {
    return channel == 0 ? juce::String("Any channel") : "Channel " + juce::String(channel);
}
} // namespace

// An input that is gone now is named, in the warning colour, rather than shown as "All MIDI inputs": the take records
// nothing from it until it is back, and the row must say so.
void TimelineRoutingPane::computeMidiInput(const synth::Track& track) {
    if (!view_.isMidi)
        return;
    view_.inputChannelText = channelText(track.midiInputChannel);
    const auto state = midiInputState(track, track.midiInputId.isNotEmpty() && host_ != nullptr
                                                 ? host_->getMidiInputDevices()
                                                 : std::vector<TrackHeaderHost::MidiInputDevice>{});
    view_.inputText = state.text;
    view_.inputNote = state.note;
    view_.inputOnCanvas = state.onCanvas;
}

// The screen-reader name carries the value: a button's text is not read once it has a title.
void TimelineRoutingPane::applyMidiInputToChildren() {
    if (!view_.isMidi)
        return; // a row fading out keeps what it showed
    const bool missing = view_.inputNote.isNotEmpty();
    midiInputDevice_.setButtonText(view_.inputText);
    midiInputDevice_.setWarning(missing);
    midiInputDevice_.setFamilyIcon(view_.inputOnCanvas ? std::optional(ModuleCategory::Sequencing) : std::nullopt);
    midiInputDevice_.setTitle("MIDI input, " + view_.inputText);
    midiInputDevice_.setTooltip(missing ? view_.inputNote + " Click to choose an input."
                                        : "Records from " + view_.inputText + ". Click to choose a MIDI input.");
    if (missing)
        midiInputNote_ = view_.inputNote;
    midiInputNoteFade_.setShown(missing);
    midiInputChannel_.setButtonText(view_.inputChannelText);
    midiInputChannel_.setTitle("Input channel, " + view_.inputChannelText);
    midiInputChannel_.setTooltip("Records " + view_.inputChannelText.toLowerCase() +
                                 ". Click to choose a MIDI channel.");
}

void TimelineRoutingPane::openMidiInputChannelMenu() {
    const auto* track = doc_ != nullptr ? doc_->getTrack(track_) : nullptr;
    if (host_ == nullptr || track == nullptr)
        return;
    juce::PopupMenu menu;
    menu.addItem(kAnyChannelMenuId, "Any channel", true, track->midiInputChannel == 0);
    menu.addSeparator();
    for (int channel = 1; channel <= synth::Track::kMaxMidiInputChannel; ++channel)
        menu.addItem(kAnyChannelMenuId + channel, channelText(channel), true, track->midiInputChannel == channel);
    showInputMenu(menu, midiInputChannel_, &TimelineRoutingPane::applyMidiInputChannelChoice);
}

void TimelineRoutingPane::showInputMenu(juce::PopupMenu& menu, juce::Component& anchor,
                                        void (TimelineRoutingPane::*apply)(int)) {
    if (showInputMenuHook_) {
        showInputMenuHook_(menu);
        return;
    }
    juce::Component::SafePointer<TimelineRoutingPane> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor), [safeThis, apply](int result) {
        if (auto* self = safeThis.getComponent())
            (self->*apply)(result);
    });
}

void TimelineRoutingPane::applyMidiInput(const TrackHeaderHost::MidiInputDevice& input) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(track_) : nullptr;
    if (host_ == nullptr || track == nullptr || track->kind != synth::TrackKind::Midi)
        return;
    host_->performTrackEdit([doc = doc_, id = track_, input, channel = track->midiInputChannel] {
        doc->setTrackMidiInput(id, input.identifier, input.name, channel);
    });
    refresh();
}

void TimelineRoutingPane::applyMidiInputChannelChoice(int menuId) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(track_) : nullptr;
    const int channel = menuId - kAnyChannelMenuId;
    if (host_ == nullptr || track == nullptr || channel < 0 || channel > synth::Track::kMaxMidiInputChannel)
        return;
    auto* doc = doc_;
    const auto id = track_;
    const auto identifier = track->midiInputId;
    const auto name = track->midiInputName;
    host_->performTrackEdit(
        [doc, id, identifier, name, channel] { doc->setTrackMidiInput(id, identifier, name, channel); });
    refresh();
}

} // namespace synth::ui
