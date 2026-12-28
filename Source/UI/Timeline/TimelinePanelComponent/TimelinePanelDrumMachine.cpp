// TimelinePanelComponent: the drum machine as the second clip editor. It takes the piano roll's rect and cross-fade,
// and the panel's one predicate, clipEditorOpen(), answers "is an editor covering the clip lanes" for every branch that
// used to ask the roll alone.

#include "AppUndoManager.h"
#include "ClipEditorReach.h"
#include "TimelinePanelComponent.h"
#include "Transport/TransportService.h"
#include "UI/DrumMachine/DrumMachineHost.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollFixes.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorHost.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneFixes.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <cmath>
#include <limits>

namespace synth::ui {

bool TimelinePanelComponent::clipEditorOpen() const noexcept {
    return pianoRoll_.isOpen() || (drum_ != nullptr && drum_->grid.isOpen()) ||
           (audioEditor_ != nullptr && audioEditor_->editor.isOpen());
}

juce::Component* openClipEditorGrid(TimelinePanelComponent& panel) noexcept {
    if (panel.getPianoRoll().isOpen())
        return &panel.getPianoRoll();
    if (panel.getAudioClipEditor().isOpen())
        return &panel.getAudioClipEditor();
    return panel.clipEditorOpen() ? &panel.getDrumMachine() : nullptr;
}

// A best-effort grab like every other in this panel: without a native peer it is a no-op.
bool focusOpenClipEditor(TimelinePanelComponent& panel) {
    auto* grid = openClipEditorGrid(panel);
    if (grid == nullptr)
        return false;
    grid->grabKeyboardFocus();
    return true;
}

DrumMachineComponent& TimelinePanelComponent::getDrumMachine() const noexcept { return drum_->grid; }

bool TimelinePanelComponent::isDrumKitClip(synth::ClipId id) const {
    const auto* track = doc_ != nullptr ? doc_->getTrackForClip(id) : nullptr;
    return track != nullptr && trackHeaderHost_ != nullptr && trackHeaderHost_->isDrumKitTrack(track->id);
}

void TimelinePanelComponent::wireDrumMachine() {
    drum_ = std::make_unique<DrumMachineHost>();
    auto& grid = drum_->grid;
    addChildComponent(grid);
    grid.setComponentID("timelineDrumMachine");
    grid.onAboutToClose = [this] { rollLeaving_.capture(drum_->grid); };
    grid.onCloseRequested = [this] { closeDrumMachine(); };
    grid.onHorizontalViewChanged = [this] {
        if (drum_->grid.isOpen())
            ruler_.setMappingOverride(&drum_->grid.getViewState(), drum_->grid.leftGutterWidth());
        ruler_.repaint();
    };
    grid.onPianoRollRequested = [this](synth::ClipId id) {
        // Focus stays on the view switch: closing and opening would hand it to the clips, then to the notes.
        const bool onSwitch = drum_->grid.getTabWalk().focusedStop() == &drum_->grid.getViewSwitch();
        closeDrumMachine();
        openPianoRoll(id);
        if (auto* lit = dynamic_cast<CardSegmentedSwitch*>(pianoRoll_.findChildWithID("pianoRollViewSwitch")))
            lit->slideFrom(0);
        if (auto* other = pianoRoll_.findChildWithID("pianoRollViewSwitch"); onSwitch && other != nullptr)
            pianoRoll_.getTabWalk().focusStop(*other);
    };
    grid.onAuditionNote = [this](int pitch, float velocity01, bool on) {
        auditionClipNote(drum_->grid.getClipId(), pitch, velocity01, on);
    };
    wireClipPreview();
    wireAudioClipEditor();
    // A clip on a Drum Kit track takes its rows from the kit's pads; the panel's timer keeps them current.
    grid.kitRowsProvider = [this](KitRows& rows) {
        const auto* track = doc_ != nullptr ? doc_->getTrackForClip(drum_->grid.getClipId()) : nullptr;
        return track != nullptr && trackHeaderHost_ != nullptr && trackHeaderHost_->drumKitRows(track->id, &rows);
    };
    // Show all and the row menu's Hide pad / Show pad reach the kit through the host, the same undo steps as the card.
    grid.onToggleShowAllKitPads = [this] {
        const auto* track = doc_ != nullptr ? doc_->getTrackForClip(drum_->grid.getClipId()) : nullptr;
        if (track != nullptr && trackHeaderHost_ != nullptr)
            trackHeaderHost_->toggleShowAllDrumKitPads(track->id);
        drum_->grid.refreshKitRows();
    };
    grid.onSetKitPadsShown = [this](const std::vector<int>& pads, bool shown) {
        const auto* track = doc_ != nullptr ? doc_->getTrackForClip(drum_->grid.getClipId()) : nullptr;
        if (track != nullptr && trackHeaderHost_ != nullptr)
            trackHeaderHost_->setDrumKitPadsShown(track->id, pads, shown);
    };
    pianoRoll_.onDrumMachineRequested = [this](synth::ClipId id) {
        const auto* from = pianoRoll_.findChildWithID("pianoRollViewSwitch");
        const bool onSwitch = from != nullptr && pianoRoll_.getTabWalk().focusedStop() == from;
        closePianoRoll();
        openDrumMachine(id);
        if (drum_->grid.isOpen())
            drum_->grid.getViewSwitch().slideFrom(1);
        if (onSwitch && drum_->grid.isOpen())
            drum_->grid.getTabWalk().focusStop(drum_->grid.getViewSwitch());
    };
}

// Both views of a drum clip show the same switch in the same place. The drum toolbar is the reference, so its rect is
// handed to the roll rather than worked out twice.
void TimelinePanelComponent::placeRollViewSwitch() {
    if (!pianoRoll_.isOpen() || !isDrumKitClip(pianoRoll_.getClipId()))
        return;
    const auto slot = drum_->grid.viewSwitchBoundsFor(pianoRoll_.getClipId()); // lays the drum toolbar out first
    pianoRoll_.setViewSwitchSlot(slot, drum_->grid.getBackButtonBounds());
}

// What Play / Stop (Space, its command, a controller) does first: end a clip editor's loop instead of starting the
// song. A loop still waiting for the song to stop is cancelled; the song was already told to stop.
bool TimelinePanelComponent::stopClipLoopIfRunning() {
    const bool songPlaying = transport_ != nullptr && transport_->getPositionSnapshot().playing;
    bool stopped = false;
    for (auto* loop : {&pianoRoll_.getClipLoop(), &drum_->grid.getClipLoop()}) {
        if (loop->isWaitingForSongStop())
            stopped = true;
        else if (loop->isPlaying())
            stopped = stopped || (!songPlaying && loop->isLoopRunning());
        else
            continue;
        loop->stop();
    }
    return stopped;
}

// Play clip, for both clip editors: the editor asks, the app's host starts the loop on the clip's Track In. The track
// is latched at the start because the clip may already be gone when the loop stops (a delete, an undo). Only one editor
// shows at a time, so they share the latched track.
void TimelinePanelComponent::wireClipPreview() {
    const auto wire = [this](ClipLoopHooks& editor, std::function<synth::ClipId()> openClip) {
        editor.onStartClipPreview = [this, openClip](double startBeat, double endBeat) {
            const auto* track = doc_ != nullptr ? doc_->getTrackForClip(openClip()) : nullptr;
            if (track == nullptr || trackHeaderHost_ == nullptr)
                return false;
            const auto id = track->id;
            if (drum_->previewTrack.isValid() && !(drum_->previewTrack == id))
                trackHeaderHost_->stopClipPreview(drum_->previewTrack);
            if (!trackHeaderHost_->startClipPreview(id, startBeat, endBeat))
                return false;
            drum_->previewTrack = id;
            return true;
        };
        editor.onStopClipPreview = [this] {
            if (trackHeaderHost_ != nullptr && drum_->previewTrack.isValid())
                trackHeaderHost_->stopClipPreview(drum_->previewTrack);
            drum_->previewTrack = {};
        };
        editor.clipPreviewBeat = [this] {
            return trackHeaderHost_ != nullptr && drum_->previewTrack.isValid()
                       ? trackHeaderHost_->clipPreviewBeat(drum_->previewTrack)
                       : std::numeric_limits<double>::quiet_NaN();
        };
        editor.onClipPreviewChanged = [this](bool playing) { playhead_.setClipPreviewActive(playing); };
        // Play clip with the song playing switches to the clip: the song stops here, and the editor starts its loop
        // from updateFromTransport once the transport reads stopped.
        editor.onStopSongForClipPreview = [this] {
            return transport_ != nullptr && transport_->getPositionSnapshot().playing && transport_->stop();
        };
    };
    wire(drum_->grid, [this] { return drum_->grid.getClipId(); });
    wire(pianoRoll_, [this] { return pianoRoll_.getClipId(); });
}

// The clip under the playhead on `trackId`, else a new one-bar "Beat N" starting at the bar the playhead is in. The
// position is the transport's own, not the drawn (latency-shifted) one, so the bar is the one the user is looking at.
bool TimelinePanelComponent::openDrumMachineOnTrack(synth::TrackId trackId) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(trackId) : nullptr;
    if (track == nullptr || track->kind != synth::TrackKind::Midi ||
        TrackFreezeUi::refuseEdit(&freezeUi(), *doc_, trackId))
        return false;
    const double playhead = transport_ != nullptr ? transport_->getPositionSnapshot().ppq : 0.0;
    synth::ClipId target;
    for (const auto& clip : track->clips)
        if (!target.isValid() && playhead >= clip.startBeat && playhead < clip.startBeat + clip.lengthBeats)
            target = clip.id;

    if (!target.isValid()) {
        const auto meter = transport_ != nullptr ? transport_->getTempoMap() : synth::TempoMapData();
        const auto barIndex = meter.barAtBeat(std::max(0.0, playhead));
        const double start = meter.beatOfBar(barIndex);
        const double bar = meter.segmentAtBar(barIndex).beatsPerBar();
        const auto nameTaken = [track](const juce::String& name) {
            return std::any_of(track->clips.begin(), track->clips.end(),
                               [&name](const synth::Clip& clip) { return clip.name == name; });
        };
        int number = 1;
        while (nameTaken("Beat " + juce::String(number)))
            ++number;
        const auto name = "Beat " + juce::String(number);
        const auto mutate = [&] { target = doc_->addClip(trackId, start, bar, name); };
        if (undoManager_ != nullptr)
            undoManager_->recordTimelineChange(*doc_, mutate);
        else
            mutate();
        if (!target.isValid())
            return false; // the track is full
        clipSelection_.setSelection({target});
    }
    openDrumMachine(target);
    return drum_->grid.isOpen();
}

// An audio clip (one with an asset) opens the audio editor; a MIDI clip the drum machine on a Drum Kit track, else the
// piano roll.
void TimelinePanelComponent::openClipEditor(synth::ClipId id) {
    if (doc_ != nullptr && TrackFreezeUi::refuseClipEdit(&freezeUi(), *doc_, id))
        return; // a frozen track's notes and audio are read-only: unfreeze it first
    if (const auto* clip = doc_ != nullptr ? doc_->getClip(id) : nullptr; clip != nullptr && !clip->assetRef.isEmpty())
        openAudioClipEditor(id);
    else if (isDrumKitClip(id))
        openDrumMachine(id);
    else
        openPianoRoll(id);
    // A converted melody opened later than it was made still gets its lights.
    if (const auto functionsOnly = clipLaneArea_.clipFixes().takeWaiting(id))
        offerFixes(*this, id, *functionsOnly, false);
}

// After the editor of clip `id` opened: lights the fixes that would help it, the keys on the first of them when the
// user got here with the keyboard.
void offerFixes(TimelinePanelComponent& panel, synth::ClipId id, bool functionsOnly, bool sayIfNothing) {
    auto& roll = panel.getPianoRoll();
    if (roll.isOpen() && roll.getClipId() == id)
        roll.getFixes().offer({functionsOnly, sayIfNothing, focusMarksShown()});
}

void TimelinePanelComponent::closeClipEditor() {
    if (pianoRoll_.isOpen())
        closePianoRoll();
    if (drum_->grid.isOpen())
        closeDrumMachine();
    if (audioEditor_->editor.isOpen())
        closeAudioClipEditor();
}

void TimelinePanelComponent::openDrumMachine(synth::ClipId id) {
    if (pianoRoll_.isOpen())
        closePianoRoll();
    if (audioEditor_->editor.isOpen())
        closeAudioClipEditor();
    auto& grid = drum_->grid;
    grid.openClip(id);
    if (!grid.isOpen())
        return;
    clipLaneFade_.setShown(false);
    drum_->fade.setShown(true);
    playhead_.setLocalPlayheadClient(&grid);
    grid.grabKeyboardFocus();
    resized(); // the toolbar row above the ruler appears, exactly as for the piano roll
    ruler_.setMappingOverride(&grid.getViewState(), grid.leftGutterWidth());
    playhead_.repaint();
}

void TimelinePanelComponent::timeSignatureChanged() {
    if (drum_ != nullptr)
        drum_->grid.followTimeSignature();
}

// Leaving cross-fades a picture of the grid as it was over the lanes, as closePianoRoll does for the roll.
void TimelinePanelComponent::closeDrumMachine() {
    auto& grid = drum_->grid;
    if (grid.isOpen())
        rollLeaving_.capture(grid);
    grid.closeGrid();
    if (rollLeaving_.play())
        drum_->fade.snapTo(false);
    else
        drum_->fade.setShown(false);
    clipLaneFade_.setShown(true);
    clipLaneArea_.grabKeyboardFocus();
    resized();
    ruler_.setMappingOverride(nullptr, 0);
    playhead_.repaint();
}

} // namespace synth::ui
