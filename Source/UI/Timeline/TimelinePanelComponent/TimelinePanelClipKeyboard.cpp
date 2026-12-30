// TimelinePanelClipKeyboard.cpp
//
// The panel's half of clip keyboard mode: carrying keyboard focus from a track header into that
// track's clips and back, and keeping the track rows scrolled to the keyboard clip.
// TimelinePanelComponent is declared in TimelinePanelComponent.h; sibling TimelinePanel*.cpp files
// in this directory hold the rest of the class. The key handling itself lives in
// TimelineClipLaneArea (TimelineClipLaneKeyboard.cpp).

#include "ClipEditorReach.h"
#include "TimelinePanelComponent.h"
#include "UI/Layout/KeyRing.h"

#include "Transport/TransportService.h"
#include "UI/Timeline/ClipKeyboardNav.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneFixes.h"
#include "UI/Timeline/TimelineSectionStrip/TimelineSectionStrip.h"

namespace synth::ui {

// Double-click (and the Open Clip key) open the clip editor; the keyboard-clip callbacks keep the
// track rows and focused-track index following the clip the arrow keys are on.
void TimelinePanelComponent::wireClipLaneCallbacks() {
    clipLaneArea_.onClipDoubleClicked = [this](synth::ClipId id) { openClipEditor(id); };
    auto& fixes = clipLaneArea_.clipFixes();
    fixes.isDrumClip = [this](synth::ClipId id) { return isDrumKitClip(id); };
    fixes.onFixClip = [this](synth::ClipId id) {
        openClipEditor(id);
        offerFixes(*this, id, false, true);
    };
    fixes.onMessage = [this](const juce::String& message) {
        if (onShowMessage)
            onShowMessage(message);
    };
    clipLaneArea_.onKeyboardClipChanged = [this](synth::ClipId id) { followKeyboardClip(id); };
    clipLaneArea_.onReturnToTrackHeaderRequested = [this](synth::ClipRow row) { returnToTrackHeader(row); };
}

// Keys for the panel root holding focus. Tab walks the root, the Sections strip, the track column's width handle and
// the focused track's row, in reading order; a stop that is not showing is skipped. Down enters the track-header column
// at its top, "Add Track" (the first stop, with or without tracks), and Down again reaches the first track; the Next
// Clip key enters the clips of the focused track, else of the first track that has any.
bool TimelinePanelComponent::handleRootFocusKey(const juce::KeyPress& key) {
    const auto tab = juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::noModifiers, 0);
    const bool tabKey = matchesAction(key, "focusNextRegion", tab);
    auto& strip = getSectionStrip();
    auto& handle = trackHeaderWidthHandle_;
    // The Sections strip and the width handle sit between the root and the track rows. Escape returns to the root; Tab
    // goes on (strip, handle, the focused row, then the next region when there are no tracks); Shift+Tab from the
    // handle returns to the strip. Their Left, Right and Return are their own.
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused == &strip || focused == &handle) {
        const auto shiftTab = juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0);
        if (key == juce::KeyPress(juce::KeyPress::escapeKey, juce::ModifierKeys::noModifiers, 0)) {
            grabKeyboardFocus();
            return true;
        }
        if (focused == &handle && strip.isShowing() && matchesAction(key, "focusPrevRegion", shiftTab)) {
            strip.grabKeyboardFocus();
            return true;
        }
        if (!tabKey)
            return false;
        if (focused == &strip && handle.isShowing()) {
            handle.grabKeyboardFocus();
            return true;
        }
        if (trackHeaderList_.headers.isEmpty())
            return false;
        moveFocusedTrack(0);
        return true;
    }
    // A press on the ruler leaves the keys on the root while the clips stay selected: Delete still removes them (or the
    // Range tool's stretch), as Copy and Paste still act on them there.
    if (!clipEditorOpen() && (key.isKeyCode(juce::KeyPress::deleteKey) || key.isKeyCode(juce::KeyPress::backspaceKey)))
        return clipLaneArea_.keyPressed(key);
    // Up from the panel root climbs to the top bar (tools, snap, follow, transport); Down from the bar comes back.
    if (key == juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::noModifiers, 0))
        return topBarKeys_->enter();
    if (key == juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::noModifiers, 0)) {
        topBarKeys_->onDown();
        return true;
    }
    // Tab from the root lands on the first stop showing (the Sections strip, else the width handle); with neither it
    // enters the track column on the focused row (else the first): the next stop after a row is its clips. With no
    // tracks it goes on to the next region.
    if (tabKey) {
        if (strip.isShowing() || handle.isShowing()) {
            (strip.isShowing() ? static_cast<juce::Component&>(strip) : handle).grabKeyboardFocus();
            return true;
        }
        if (trackHeaderList_.headers.isEmpty())
            return false;
        moveFocusedTrack(0);
        return true;
    }
    if (doc_ == nullptr || !matchesAction(key, "timelineClipNext",
                                          juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::noModifiers, 0)))
        return false;
    const auto& tracks = doc_->getTracks();
    if (juce::isPositiveAndBelow(focusedTrackIndex_, (int)tracks.size()))
        return enterTrackClips(tracks[(std::size_t)focusedTrackIndex_].id);
    for (const auto& track : tracks) {
        if (!track.clips.empty())
            return enterTrackClips(track.id);
    }
    return false;
}

// Right on a track or take lane header. False, doing nothing, for a row with no clips.
// The playhead is the anchor, so entering a track lands where the user is listening; with no
// transport it is beat 0 and the track's first clip is chosen.
bool TimelinePanelComponent::enterTrackClips(synth::ClipRow row) {
    if (doc_ == nullptr || clipEditorOpen())
        return false;
    const auto* clips = doc_->getRowClips(row);
    if (clips == nullptr)
        return false;

    const double playheadBeat = transport_ != nullptr ? transport_->getPositionSnapshot().ppq : 0.0;
    const auto clipId = clipnav::firstClipFrom(*clips, playheadBeat);
    if (!clipId.isValid())
        return false;

    clipLaneArea_.setKeyboardClip(clipId);
    // A best-effort no-op without a native peer, like every grabKeyboardFocus() in this panel.
    clipLaneArea_.grabKeyboardFocus();
    return true;
}

// The reveal the clip keyboard already does for a clip it lands on: select it, bring it on screen in time and in track
// row. No keyboard focus moves, so the caller keeps it.
bool TimelinePanelComponent::revealClip(synth::ClipId id) {
    if (doc_ == nullptr || doc_->getClip(id) == nullptr)
        return false;
    if (const auto row = doc_->getRowForClip(id); row.isLane())
        takeLanes().setExpanded(row.track, true);
    clipLaneArea_.setKeyboardClip(id);
    return true;
}

// Keeps the focused-track index on the keyboard clip's row, so Escape and a later Up/Down from the
// header continue from where the clips left off.
void TimelinePanelComponent::followKeyboardClip(synth::ClipId id) {
    if (doc_ == nullptr)
        return;
    const auto* track = doc_->getTrackForClip(id);
    if (track == nullptr)
        return;
    for (int i = 0; i < trackHeaderList_.headers.size(); ++i) {
        if (trackHeaderList_.headers.getUnchecked(i)->getTrackId() != track->id)
            continue;
        if (focusedTrackIndex_ != i) {
            focusedTrackIndex_ = i;
            refreshRoutingPane();
        }
        ensureTrackVisible(i);
        return;
    }
}

void TimelinePanelComponent::returnToTrackHeader(synth::ClipRow row) {
    if (row.isLane() && takeLanes().focusLane(row))
        return;
    const auto trackId = row.track;
    for (int i = 0; i < trackHeaderList_.headers.size(); ++i) {
        auto* header = trackHeaderList_.headers.getUnchecked(i);
        if (header->getTrackId() != trackId)
            continue;
        focusedTrackIndex_ = i;
        header->grabKeyboardFocus();
        ensureTrackVisible(i);
        refreshRoutingPane();
        return;
    }
}

} // namespace synth::ui
