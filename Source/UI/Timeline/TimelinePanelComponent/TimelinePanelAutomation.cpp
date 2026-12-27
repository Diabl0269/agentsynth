// TimelinePanelAutomation.cpp
//
// The panel's side of the automation lanes that fold out under their tracks: wiring the
// TimelineAutomationLanes collaborator in, feeding its rows into the shared row layout, the fold
// arrow, showAutomationLane() and the lane choices the mixer's "Automate" entries use.
// TimelinePanelComponent is declared in TimelinePanelComponent.h; sibling TimelinePanel*.cpp files
// in this directory hold the rest of the class.

#include "TimelinePanelComponent.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"

#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/ReorderDrag/ViewportDragScroll.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TimelineSectionStrip/TimelineSectionStrip.h"
#include "UI/Timeline/TrackSelectionModel.h"

namespace synth::ui {

// The editors' container goes in above the clip lanes and the piano roll and below the playhead,
// so the line still runs through the lanes. A fold toggle relayouts like a doc change does.
void TimelinePanelComponent::initAutomationLanes() {
    addChildComponent(automationLanes_.getBodies()); // shown by setBodiesOpen() once it holds an editor
    automationLanes_.setOverlayParent(this);         // the "+" row of a lane header floats over the lanes
    automationLanes_.onLayoutChanged = [this] {
        pushAutomationGeometry();
        layoutAutomationRows();
    };
    automationLanes_.onBlockFrame = [this](float progress) {
        scrollTrackRows(automationLanes_.getRevealScroll().step(progress, viewState_.trackScrollY));
    };
    automationLanes_.onLaneFocused = [this](synth::LaneId lane) { selectedAutomationLane_ = lane; };
    wireLaneKeyboard();
    automationLanes_.onAddAutomationRequested = [this](synth::TrackId track, juce::Component& row) {
        openAddAutomationPicker(track, row);
    };
    // A lane drag that scrolled the shared view took it by hand, as a sideways wheel does: follow-playhead stops,
    // and the ruler and the section strip learn their beats moved.
    // A lane header or modulator row held at the top or bottom of the track list scrolls it, as a track row does.
    automationLanes_.followReorderDrag = [this](int screenY, int pressScreenY) {
        return followTrackPointer(screenY, /*dragging=*/true, pressScreenY);
    };
    automationLanes_.reorderDragEnded = [this] { trackFollower_->stop(); };
    automationLanes_.onViewScrolledByDrag = [this] {
        if (follow_.enabled)
            setFollowPlayheadEnabled(false);
        ruler_.repaint();
        sectionStrip_->repaint();
        tempoLane_->viewChanged();
        repaint();
    };
}

void TimelinePanelComponent::syncAutomationLanes() {
    automationLanes_.sync();
    pushAutomationGeometry();
    layoutAutomationRows();
}

// The clip lanes own THE row layout every other surface reads, so the lanes' rows enter it there.
void TimelinePanelComponent::pushAutomationGeometry() {
    auto extras = automationLanes_.extraHeights();
    const auto takes = takeLanes().extraHeights();
    for (size_t i = 0; i < extras.size() && i < takes.size(); ++i)
        extras[i] += takes[i];
    clipLaneArea_.setTrackExtraHeights(std::move(extras));
    clipLaneArea_.setTakeLaneHeights(takeLanes().laneSlots());
    clipLaneArea_.setTrackRowHeightOverrides(automationLanes_.rowHeightOverrides());
}

// Folding a long track shrinks the content, so the scroll is clamped back into range here rather
// than leaving the view parked past the end.
void TimelinePanelComponent::layoutAutomationRows() {
    for (auto* header : trackHeaderList_.headers) {
        header->setHiddenLaneCount(automationLanes_.hiddenLaneCount(header->getTrackId()),
                                   automationLanes_.voiceCountOf(header->getTrackId()));
        header->setAutomationExpanded(automationLanes_.isExpanded(header->getTrackId()));
    }
    layoutTrackHeaders();
    viewState_.scrollTracksPx(0.0, maxTrackScrollPx());
    syncTrackScroll();
}

void TimelinePanelComponent::placeLaneBodies() { automationLanes_.placeBodies(rowLayout()); }

void TimelinePanelComponent::toggleAutomationForTrack(synth::TrackId trackId) {
    if (const auto* t = doc_ != nullptr ? doc_->getTrack(trackId) : nullptr;
        t != nullptr && t->kind == synth::TrackKind::Folder) {
        toggleFolderCollapsed(trackId); // a folder row's chevron folds its tracks, not lanes
        return;
    }
    setTrackAutomationExpanded(trackId, !automationLanes_.isExpanded(trackId));
}

// Bare A on a row that is one of several selected tracks: the focused row's state decides for all of them (open ->
// every selected track closes, else every one opens), applied as one layout change so the lanes animate together.
void TimelinePanelComponent::toggleAutomationForSelection(synth::TrackId trackId) {
    if (const auto* t = doc_ != nullptr ? doc_->getTrack(trackId) : nullptr;
        t != nullptr && t->kind == synth::TrackKind::Folder) {
        toggleFolderCollapsed(trackId);
        return;
    }
    std::vector<synth::TrackId> targets;
    if (trackSelection_->contains(trackId) && trackSelection_->size() > 1)
        targets = selectedTracks();
    else
        targets = {trackId};
    automationLanes_.setExpanded(targets, !automationLanes_.isExpanded(trackId));
}

void TimelinePanelComponent::setTrackAutomationExpanded(synth::TrackId track, bool expanded) {
    automationLanes_.setExpanded(track, expanded);
}

// Every way of automating a parameter ends here (the knob's "Automate", the mixer's lane choices),
// so the lane the user just asked for is always on screen and ready for the keyboard: its track
// opens, the view scrolls to the row, and its editor takes focus. An open clip editor replaces the lanes in the
// panel, so it closes first: the lane must be showing to be shown.
void TimelinePanelComponent::showAutomationLane(synth::LaneId id) {
    const auto* track = doc_ != nullptr ? doc_->getTrackForLane(id) : nullptr;
    if (track == nullptr)
        return;
    closeClipEditor();
    selectedAutomationLane_ = id;
    automationLanes_.setExpanded(track->id, true);
    automationLanes_.openSectionOf(id);
    syncAutomationLanes();
    automationLanes_.revealLane(id);
    if (automationLanes_.isAmountLane(id))
        return; // shown as its modulator's amount band: the track is open, and there is no lane row to scroll to
    scrollToRevealedLane(id);

    if (auto* editor = automationLanes_.editorFor(id))
        editor->grabKeyboardFocus(); // best-effort: a no-op without a native window
}

// Brings the lane's row into view. Its place and the content's height may both still be moving, so the target is
// measured on the layout as it will be; then it glides with the rows while they grow, on a tween of its own when
// nothing grows, and at once when it cannot animate.
void TimelinePanelComponent::scrollToRevealedLane(synth::LaneId lane) {
    automationLanes_.getRevealScroll().cancel();
    automationLanes_.setMeasuringAtRest(true);
    pushAutomationGeometry();
    const auto row = automationLanes_.laneRowContentBounds(lane, rowLayout());
    const double maxScroll = maxTrackScrollPx();
    automationLanes_.setMeasuringAtRest(false);
    pushAutomationGeometry();

    const int viewTop = (int)std::llround(viewState_.trackScrollY);
    const int viewHeight = gridLanesBounds_.getHeight();
    double target = viewState_.trackScrollY;
    if (row.getY() < viewTop)
        target += (double)(row.getY() - viewTop);
    else if (row.getBottom() > viewTop + viewHeight)
        target += (double)(row.getBottom() - (viewTop + viewHeight));
    target = std::clamp(target, 0.0, maxScroll);
    if (target == viewState_.trackScrollY)
        return;
    if (automationLanes_.isBlockMotionAnimating()) {
        automationLanes_.getRevealScroll().start(target);
        return;
    }
    const auto read = [this](int axis) { return axis == 1 ? viewState_.trackScrollY : 0.0; };
    const auto scroll = [this](int, double d) { scrollTrackRows(d); };
    if (canAnimateTrackGlide() && !prefersReducedMotion() &&
        wheel_.tween().flyBy(*this, 0.0, target - viewState_.trackScrollY, ScrollTweenRunner::kDurationMs, read,
                             scroll))
        return;
    scrollTrackRows(target - viewState_.trackScrollY);
}

// Existing lanes first (in track order then lane order), then "Add lane..." entries -- index i is
// choice i + 1, the same convention TimelineTrackHeaderComponent::collectBindingOptions() uses.
// Re-run at click time on purpose: lanes are document data mutated only on the message thread.
std::vector<TimelinePanelComponent::AutomationLaneOption> TimelinePanelComponent::collectAutomationLaneOptions() const {
    std::vector<AutomationLaneOption> options;
    if (doc_ == nullptr)
        return options;

    for (const auto& track : doc_->getTracks()) {
        for (const auto& lane : track.lanes) {
            if (automationLanes_.isAmountLane(lane.id))
                continue; // a modulator's amount lane is not a lane row to pick
            const auto labels = laneLabelsFor(lane, trackHeaderHost_);
            options.push_back(
                {lane.id, labels.module + juce::String::fromUTF8(" \xC2\xB7 ") + labels.parameter, false, {}});
        }
    }

    if (trackHeaderHost_ != nullptr) {
        for (auto& addOption : trackHeaderHost_->getAvailablePluginLaneOptions()) {
            AutomationLaneOption option;
            option.label = "Add: " + addOption.label;
            option.isAddEntry = true;
            option.addOption = addOption;
            options.push_back(std::move(option));
        }
    }
    return options;
}

void TimelinePanelComponent::applyAutomationLaneMenuChoice(int selectedId) {
    const auto options = collectAutomationLaneOptions();
    if (selectedId < 1 || selectedId > (int)options.size())
        return;
    const auto& chosen = options[(size_t)(selectedId - 1)];
    if (!chosen.isAddEntry) {
        showAutomationLane(chosen.id);
        return;
    }
    // Find-or-create through the host (it owns the graph that says which track the lane belongs
    // on), then shown exactly like an existing lane.
    if (trackHeaderHost_ == nullptr)
        return;
    const auto laneId = trackHeaderHost_->addPluginAutomationLane(chosen.addOption);
    if (laneId.isValid())
        showAutomationLane(laneId);
}

bool TimelinePanelComponent::isTrackAutomationExpandedForTest(synth::TrackId track) const {
    return automationLanes_.isExpanded(track);
}

juce::Rectangle<int> TimelinePanelComponent::laneRowBoundsForTest(synth::LaneId lane) const {
    const auto row = automationLanes_.laneRowContentBounds(lane, rowLayout());
    if (row.isEmpty())
        return {};
    return row.translated(gridLanesBounds_.getX(),
                          gridLanesBounds_.getY() - (int)std::llround(viewState_.trackScrollY));
}

AutomationLaneEditor* TimelinePanelComponent::laneEditorForTest(synth::LaneId lane) const {
    return automationLanes_.editorFor(lane);
}

AutomationLaneHeaderComponent* TimelinePanelComponent::laneHeaderForTest(synth::LaneId lane) const {
    return automationLanes_.headerFor(lane);
}

// The panel has no graph: the host calls this after every graph change, and the lanes ask it back for
// each open lane's routings. A changed set of rows relayouts through onLayoutChanged.
void TimelinePanelComponent::refreshModulators() { automationLanes_.refreshModulators(); }

ModulatorRow* TimelinePanelComponent::modulatorRowForTest(synth::LaneId lane, int index) const {
    return automationLanes_.modulatorRowFor(lane, index);
}

ModulatorBand* TimelinePanelComponent::modulatorBandForTest(synth::LaneId lane, int index) const {
    return automationLanes_.modulatorBandFor(lane, index);
}

juce::Rectangle<int> TimelinePanelComponent::modulatorRowBoundsForTest(synth::LaneId lane, int index) const {
    const auto row = automationLanes_.modulatorRowContentBounds(lane, index, rowLayout());
    if (row.isEmpty())
        return {};
    return row.translated(gridLanesBounds_.getX(),
                          gridLanesBounds_.getY() - (int)std::llround(viewState_.trackScrollY));
}

} // namespace synth::ui
