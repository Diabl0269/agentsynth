// TimelinePanelComponent: the audio clip editor as the third clip editor. A double-click (or the Open Clip key) on an
// audio clip opens it in the piano roll's rect with the roll's cross-fade; Escape or the back chip closes it and the
// lanes come back with the keyboard on them, as for the other two editors.

#include "TimelinePanelComponent.h"
#include "Transport/TransportService.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/DrumMachine/DrumMachineHost.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorHost.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorViewport.h"

namespace synth::ui {

AudioClipEditorComponent& TimelinePanelComponent::getAudioClipEditor() const noexcept { return audioEditor_->editor; }

// Kept clear for as long as the editor is open, not only while the strip shows: a toast already up is not moved when
// a part is selected under it.
juce::Rectangle<int> TimelinePanelComponent::toastArea() const {
    auto area = getLocalBounds();
    const auto& editor = audioEditor_->editor;
    if (!editor.isOpen())
        return area;
    const int stripTop = getLocalArea(&editor, editor.getLocalBounds()).getBottom() - editor.stripFootRoom();
    const int bottom = stripTop - ToastComponent::kSlidePx + ToastComponent::kBottomMargin;
    return area.withBottom(std::min(area.getBottom(), bottom));
}

// Called from wireDrumMachine(), so the constructor's order (added after the roll and drum machine, before the leaving
// picture and the playhead) holds without a line in the constructor.
void TimelinePanelComponent::wireAudioClipEditor() {
    audioEditor_ = std::make_unique<AudioClipEditorHost>(clipLaneArea_, viewState_);
    auto& editor = audioEditor_->editor;
    addChildComponent(editor);
    editor.setComponentID("timelineAudioClipEditor");
    editor.onAboutToClose = [this] { rollLeaving_.capture(audioEditor_->editor); };
    editor.onCloseRequested = [this] { closeAudioClipEditor(); };
    editor.onHorizontalViewChanged = [this] {
        if (audioEditor_->editor.isOpen())
            ruler_.setMappingOverride(&audioEditor_->editor.getViewState(), audioEditor_->editor.leftGutterWidth());
        ruler_.viewChanged();
    };
    editor.onSplitAtPlayhead = [this] { splitAtPlayhead(); };
    editor.onShowMessage = [this](const juce::String& text) {
        if (onShowMessage)
            onShowMessage(text);
    };
}

void TimelinePanelComponent::openAudioClipEditor(synth::ClipId id) {
    if (pianoRoll_.isOpen())
        closePianoRoll();
    if (drum_->grid.isOpen())
        closeDrumMachine();
    auto& editor = audioEditor_->editor;
    editor.setTransport(transport_);
    editor.viewport().setFollow(follow_.enabled, follow_.mode, follow_.pointPercent);
    editor.viewport().setScrollInverted(scrollInverted_);
    editor.viewport().setZoomScrollInverted(zoomScrollInverted_);
    editor.setActiveTool(activeTool_);
    editor.openClip(id);
    if (!editor.isOpen())
        return;
    clipLaneFade_.setShown(false);
    audioEditor_->fade.setShown(true);
    playhead_.setLocalPlayheadClient(&editor);
    editor.grabKeyboardFocus();
    resized(); // the toolbar row above the ruler appears, as for the piano roll
    ruler_.setMappingOverride(&editor.getViewState(), editor.leftGutterWidth());
    playhead_.repaint();
}

// Leaving cross-fades a picture of the editor over the lanes, as closePianoRoll does for the roll; the keyboard goes
// back to the clip lanes, where the clip is still selected.
void TimelinePanelComponent::closeAudioClipEditor() {
    auto& editor = audioEditor_->editor;
    if (editor.isOpen())
        rollLeaving_.capture(editor);
    editor.closeEditor();
    if (rollLeaving_.play())
        audioEditor_->fade.snapTo(false);
    else
        audioEditor_->fade.setShown(false);
    clipLaneFade_.setShown(true);
    clipLaneArea_.grabKeyboardFocus();
    resized();
    ruler_.setMappingOverride(nullptr, 0);
    playhead_.repaint();
}

} // namespace synth::ui
