#include "ClipSequencerLink.h"
#include "TimelineClipLaneArea.h"
#include "TimelineClipLaneInternal.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <utility>

namespace synth::ui {

using namespace detail;

void ClipSequencerLink::addMenuItem(juce::PopupMenu& menu, synth::ClipId clip) {
    if (!targets || !copyTo)
        return;
    const auto found = targets(clip);
    if (found.cards.empty()) {
        juce::PopupMenu::Item none("Copy to sequencer (" + found.whyNone + ")");
        none.setEnabled(false);
        menu.addItem(none);
        return;
    }
    juce::PopupMenu cards;
    bool anyCard = false;
    for (const auto& target : found.cards) {
        if (target.node == 0 && std::exchange(anyCard, false))
            cards.addSeparator(); // the new ones under the cards that are there
        anyCard = anyCard || target.node != 0;
        cards.addItem(target.name,
                      [this, lane = juce::Component::SafePointer<TimelineClipLaneArea>(&lane_), clip, target] {
                          if (lane != nullptr && copyTo)
                              copyTo(clip, target);
                      });
    }
    menu.addSubMenu("Copy to sequencer", cards);
}

// Only outside the lanes: over them the clip is being moved, whatever a card in another window has behind the pointer.
bool ClipSequencerLink::dragOver(synth::ClipId clip, juce::Point<int> screen) {
    const bool outside = !lane_.getLocalBounds().contains(lane_.getLocalPoint(nullptr, screen));
    if (!outside || !clipOver) {
        dragEnded();
        return false;
    }
    overCard_ = clipOver(clip, screen);
    return overCard_;
}

void ClipSequencerLink::dragEnded() {
    if (std::exchange(overCard_, false) && clipOver)
        clipOver({}, std::nullopt);
}

juce::Rectangle<int> ClipSequencerLink::restingRect(synth::ClipId id) const {
    if (lane_.doc_ == nullptr)
        return {};
    const auto layout = lane_.getRowLayout();
    for (const auto& row : lane_.clipRows(layout))
        for (const auto& clip : *row.clips)
            if (clip.id == id && layout.rowHeight(row.ref) > 0)
                return TimelineClipLaneArea::computeClipRect(lane_.viewState_, layout, row.ref, clip.startBeat,
                                                             clip.lengthBeats);
    return {};
}

void ClipSequencerLink::growFrom(synth::ClipId id, juce::Component& button) {
    const auto origin = [&lane = lane_, from = juce::Component::SafePointer<juce::Component>(&button)] {
        return from != nullptr && from->isShowing()
                   ? std::optional(lane.getLocalArea(from.getComponent(), from->getLocalBounds()).toFloat())
                   : std::nullopt;
    };
    lane_.enterExit_->setGrowOrigin(id.value, origin);
    const auto to = restingRect(id);
    if (const auto from = origin(); from.has_value() && !to.isEmpty())
        lane_.clipGlide_->retarget(id.value, *from, to.toFloat(), true, KeyedRectTween::kMs);
}

// A MIDI track lights its own row, whichever of its take lanes the pointer is on: the clip lands on the track.
void ClipSequencerLink::patternDragMove(std::optional<juce::Point<int>> at) {
    const auto row = at && patternDroppedAt ? lane_.rowAt(*at) : std::nullopt;
    const bool takes = row && row->track->kind == synth::TrackKind::Midi && !row->track->freeze.active();
    lane_.setFileDropRows(takes ? RowRef(row->ref.track) : RowRef(), {});
    lane_.setBelowTracksHint(at && patternDroppedAt && lane_.isBelowTracks(*at), /*midi*/ true);
}

void ClipSequencerLink::patternDropped(juce::uint32 sequencer, juce::Point<int> at) {
    if (lane_.doc_ == nullptr || !patternDroppedAt)
        return;
    const double startBeat = lane_.floorSnappedBeatAt(lane_.viewState_.xToBeat((double)at.x));
    if (lane_.isBelowTracks(at)) {
        patternDroppedAt(sequencer, std::nullopt, startBeat);
        return;
    }
    const auto row = lane_.rowAt(at);
    if (!row || row->track->kind != synth::TrackKind::Midi)
        return;
    if (!TrackFreezeUi::refuseEdit(lane_.freezeUi_, *lane_.doc_, row->track->id)) // says why it ignores the drop
        patternDroppedAt(sequencer, row->track->id, startBeat);
}

} // namespace synth::ui
