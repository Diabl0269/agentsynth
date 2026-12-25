// Concern: TimelinePanelComponent's frozen tracks (docs/timeline/freeze.md) -- the shared TrackFreezeUi it owns, the
// look it pushes into every header's chip and the clip lane, and the sync that follows the doc. The freeze itself is
// MainComponentRenderToAudio; the chip is TrackFreezeButton; the lane's lock is in TimelineClipLaneFrozen.cpp.
#include "ClipEditorReach.h"
#include "TimelinePanelComponent.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorComponent.h"
#include "UI/Timeline/TrackFreezeButton.h"
#include "UI/Timeline/TrackFreezeUi.h"

namespace synth::ui {

TrackFreezeUi& TimelinePanelComponent::freezeUi() {
    if (freezeUi_ != nullptr)
        return *freezeUi_;
    freezeUi_ = std::make_unique<TrackFreezeUi>(*this);
    // One tween drives the chips and the clips, so they ease over the same time.
    freezeUi_->onFrame = [this] {
        for (auto* header : trackHeaderList_.headers)
            header->getFreezeButton().setLit(freezeUi_->amount(header->getTrackId()));
        clipLaneArea_.repaint();
    };
    freezeUi_->onMessage = [this](const juce::String& message) {
        if (onShowMessage)
            onShowMessage(message);
    };
    clipLaneArea_.setFreezeUi(freezeUi_.get());
    return *freezeUi_;
}

void closeEditorOnFrozenTrack(TimelinePanelComponent& panel, const synth::TimelineDoc& doc) {
    synth::ClipId open;
    if (panel.getPianoRoll().isOpen())
        open = panel.getPianoRoll().getClipId();
    else if (panel.getDrumMachine().isOpen())
        open = panel.getDrumMachine().getClipId();
    else if (panel.getAudioClipEditor().isOpen())
        open = panel.getAudioClipEditor().getClipId();
    if (open.isValid() && TrackFreezeUi::isClipFrozenForUi(doc, open))
        panel.closeClipEditor();
}

} // namespace synth::ui
