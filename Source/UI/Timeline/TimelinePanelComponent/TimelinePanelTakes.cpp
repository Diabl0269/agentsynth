// Concern: TimelinePanelComponent's take lanes (docs/timeline/take-comping.md) -- making them and wiring them to the
// panel. Their keys and menu are TimelinePanelTakeKeys.cpp, the lanes themselves TimelineTakeLanes, their clips
// TimelineClipLaneArea and the model Timeline/TakeComp.h.
#include "Timeline/ClipSourceTime.h"
#include "TimelinePanelComponent.h"
#include "TimelinePanelTakeKeyDefaults.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/ReorderDrag/ViewportDragScroll.h"
#include "UI/Timeline/AutomationLanes/LaneMenuHook.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include "UI/Timeline/TrackTakesButton.h"

namespace synth::ui {

TimelineTakeLanes& TimelinePanelComponent::takeLanes() {
    if (takeLanes_ != nullptr)
        return *takeLanes_;
    takeLanes_ = std::make_unique<TimelineTakeLanes>(trackHeaderList_);
    auto& lanes = *takeLanes_;
    lanes.setTimelineDoc(doc_);
    lanes.onLayoutChanged = [this] {
        pushAutomationGeometry();
        layoutAutomationRows();
    };
    // The Takes button lives in the track's header row; the lanes push its state, this finds it and wires its press.
    lanes.takesButtonFor = [this](synth::TrackId id) -> TrackTakesButton* {
        for (auto* header : trackHeaderList_.headers) {
            if (header->getTrackId() != id)
                continue;
            auto& button = header->getTakesButton();
            if (!button.onClick)
                button.onClick = [this, id, &button] {
                    takeLanes().toggle(id);
                    if (!button.hasKeyboardFocus(false)) // a mouse press: the lane keys go on with this track
                        returnToTrackHeader(id);
                };
            return &button;
        }
        return nullptr;
    };
    lanes.toggleShortcutText = [this] {
        return shortcutHintFor(shortcuts_, "timelineToggleTakeLanes", takekeys::toggleDefault());
    };
    lanes.soloShortcutText = [this] { return shortcutHintFor(shortcuts_, "timelineSoloTake", takekeys::kSolo); };
    lanes.onFocusLeaveUp = [this](synth::TrackId id) { returnToTrackHeader(id); };
    lanes.onLaneFocused = [this](synth::ClipRow row) {
        if (auto* header = takeLanes().headerFor(row); header != nullptr && keyboardStop_.getComponent() != header)
            focusKeyboardStop(*header);
    };
    lanes.onLaneKey = [this](synth::ClipRow row, const juce::KeyPress& key) { return handleTakeLaneKey(row, key); };
    lanes.onLaneMenu = [this](synth::ClipRow row) {
        const auto menu = buildTakeLaneMenu(row);
        if (auto& hook = test_hooks::laneMenuHookForTest())
            hook(menu, contextMenuOptionsAtPointer());
        else
            juce::PopupMenu(menu).showMenuAsync(contextMenuOptionsAtPointer());
    };
    // Nothing off screen stays selected, or the next Delete would take clips nobody sees.
    lanes.onLanesClosing = [this](synth::TrackId id) {
        for (const auto clip : clipSelection_.getSelected())
            if (const auto row = doc_->getRowForClip(clip); row.track == id && row.isLane())
                clipSelection_.remove(clip);
        clipLaneArea_.repaint();
    };
    lanes.performEdit = [this](const std::function<void()>& mutation) {
        if (trackHeaderHost_ != nullptr)
            trackHeaderHost_->performTrackEdit(mutation);
        else
            mutation();
    };
    lanes.refusesEdits = [this](synth::TrackId id) { return TrackFreezeUi::refuseEdit(&freezeUi(), *doc_, id); };
    lanes.secondsPerBeat = [this] { return clipLaneArea_.songTempo().secondsPerBeat; };
    lanes.tempoMap = [this] { return clipLaneArea_.songTempo().map; };
    lanes.followReorderDrag = [this](int screenY, int pressScreenY) {
        return followTrackPointer(screenY, /*dragging=*/true, pressScreenY);
    };
    lanes.reorderDragEnded = [this] { trackFollower_->stop(); };
    automationLanes_.takeBlockHeight = [this](synth::TrackId id) { return takeLanes().blockHeight(id); };
    return lanes;
}

// The lane whose header was the last row picked, even when the Record button has the keyboard by now. Picking the track
// itself puts the recording back on the track.
synth::TakeLaneId TimelinePanelComponent::recordLaneFor(synth::TrackId track) const {
    const auto row = takeLanes_ != nullptr ? takeLanes_->activeRow() : std::nullopt;
    if (!row || row->track != track || !takeLanes_->isExpanded(track))
        return {};
    const auto* header = takeLanes_->headerFor(*row);
    return header != nullptr && keyboardStop_.getComponent() == header ? row->lane : synth::TakeLaneId{};
}

// The row a paste lands on: the take lane or track whose header holds the keyboard.
synth::ClipRow TimelinePanelComponent::focusedClipRow() const {
    if (takeLanes_ != nullptr)
        if (const auto lane = takeLanes_->focusedRow())
            return *lane;
    for (auto* header : trackHeaderList_.headers)
        if (header->hasKeyboardFocus(true))
            return header->getTrackId();
    return {};
}

} // namespace synth::ui
