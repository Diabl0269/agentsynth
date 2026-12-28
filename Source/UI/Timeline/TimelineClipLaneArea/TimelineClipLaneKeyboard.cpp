// TimelineClipLaneKeyboard.cpp
//
// Keyboard clip mode for TimelineClipLaneArea: stepping between clips, opening and moving the
// keyboard clip, its accent ring, and its screen-reader description. TimelineClipLaneArea is
// declared in TimelineClipLaneArea.h; sibling TimelineClipLane*.cpp files hold the rest of the
// class.
//
// The keyboard clip is not a second piece of selection state: it is remembered only as the id that
// must still be the ONE selected clip. Anything that changes the selection (a marquee, a click on
// another clip, Delete, undo) therefore ends keyboard mode without this file being told, and every
// existing selection-based verb (copy, split, mute, loop the selection) acts on it unchanged.

#include "ClipFadeGainHandles.h"
#include "Timeline/TimelineDoc/SectionVariationLetter.h"
#include "TimelineClipLaneArea.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include "UI/Timeline/TimelineZoomDepth.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Timeline/ClipAccessibilityText.h"
#include "UI/Timeline/ClipKeyboardNav.h"
#include "UI/Timeline/ScrollIntoView.h"
#include "UI/Timeline/SectionCapMessages.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {

// Exposes the keyboard clip's description as the lane area's value, so a screen reader reads the
// clip the arrow keys landed on rather than just "Clips".
class KeyboardClipValueInterface : public juce::AccessibilityTextValueInterface {
public:
    explicit KeyboardClipValueInterface(const TimelineClipLaneArea& lane)
        : lane_(lane) {}

    bool isReadOnly() const override { return true; }
    juce::String getCurrentValueAsString() const override { return lane_.getKeyboardClipAccessibilityText(); }
    void setValueAsString(const juce::String&) override {}

private:
    const TimelineClipLaneArea& lane_;
};

// The grid step when the snap division is Off.
constexpr double kFallbackStepBeats = 1.0;

} // namespace

//==============================================================================
std::unique_ptr<juce::AccessibilityHandler> TimelineClipLaneArea::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::group, juce::AccessibilityActions{},
        juce::AccessibilityHandler::Interfaces{std::make_unique<KeyboardClipValueInterface>(*this)});
}

synth::ClipId TimelineClipLaneArea::getKeyboardClip() const {
    if (doc_ == nullptr || !keyboardClip_.isValid() || selection_.size() != 1 || !selection_.contains(keyboardClip_) ||
        doc_->getClip(keyboardClip_) == nullptr)
        return {};
    return keyboardClip_;
}

juce::String TimelineClipLaneArea::getKeyboardClipAccessibilityText() const {
    const auto id = getKeyboardClip();
    if (!id.isValid())
        return {};
    const auto* clip = doc_->getClip(id);
    const auto* track = doc_->getTrackForClip(id);
    if (clip == nullptr || track == nullptr)
        return {};
    const auto follow = sectionFollowOf(*clip);
    const auto belongsTo = follow.own ? follow.name + " " + synth::variationLetter(follow.letter) : juce::String();
    return describeClipForAccessibility(*clip, *track, currentBeatsPerBar(), doc_->countLinkedClips(id),
                                        follow.own ? juce::String() : follow.name, belongsTo);
}

void TimelineClipLaneArea::setKeyboardClip(synth::ClipId id) {
    if (doc_ == nullptr || doc_->getClip(id) == nullptr) {
        keyboardClip_ = {};
        repaint();
        return;
    }
    keyboardClip_ = id;
    lostKeyboardClip_ = {};
    selection_.setSelection({id});
    publishKeyboardClip();
}

// After a restore: selects the clips it returned; an undo that returns the clip a delete took from keyboard mode puts
// the keyboard cursor back on it, so Left/Right and Return act on it at once.
void TimelineClipLaneArea::selectReturnedClips(const std::vector<synth::ClipId>& returned) {
    if (returned.empty())
        return;
    const auto stood = std::find(returned.begin(), returned.end(), lostKeyboardClip_);
    if (stood != returned.end()) {
        setKeyboardClip(*stood);
        selection_.setSelection(returned);
        return;
    }
    selection_.setSelection(returned);
    if (const auto* clip = doc_ != nullptr ? doc_->getClip(returned.front()) : nullptr)
        scrollClipIntoView(*clip);
    repaint();
}

// A description is announced only when it differs from the last one handed out, so an unrelated
// doc change (which calls this through refreshFromDoc) never re-reads the same clip.
void TimelineClipLaneArea::refreshKeyboardClip() {
    if (!keyboardClip_.isValid())
        return;
    if (!getKeyboardClip().isValid()) {
        lostKeyboardClip_ = keyboardClip_;
        keyboardClip_ = {};
        announcedKeyboardText_ = {};
        return;
    }
    const auto text = getKeyboardClipAccessibilityText();
    if (text == announcedKeyboardText_)
        return;
    announcedKeyboardText_ = text;
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

void TimelineClipLaneArea::publishKeyboardClip() {
    if (const auto* clip = doc_ != nullptr ? doc_->getClip(keyboardClip_) : nullptr)
        scrollClipIntoView(*clip);
    repaint();
    refreshKeyboardClip();
    if (onKeyboardClipChanged)
        onKeyboardClipChanged(keyboardClip_);
}

// Brings the clip fully on screen when it fits, else its start. A clip coming in from the left is
// placed a little in from the edge so the clip before it stays partly visible, and symmetrically
// from the right.
void TimelineClipLaneArea::scrollClipIntoView(const synth::Clip& clip) {
    if (getWidth() <= 0 || viewState_.pixelsPerBeat <= 0.0)
        return;
    const double visibleBeats = (double)getWidth() / viewState_.pixelsPerBeat;
    const double first = viewState_.firstVisibleBeat;
    const double newFirst = firstBeatShowing(first, visibleBeats, clip.startBeat, clip.startBeat + clip.lengthBeats);
    if (std::abs(newFirst - first) < 1e-9)
        return;

    viewState_.firstVisibleBeat = newFirst;
    if (onViewScrolledByDrag)
        onViewScrolledByDrag();
    repaint();
}

//==============================================================================
bool TimelineClipLaneArea::matchesClipAction(const juce::KeyPress& key, const juce::String& actionId,
                                             const juce::KeyPress& fallback) const {
    if (shortcuts_ == nullptr)
        return key == fallback;
    return ShortcutManager::keyPressMatches(shortcuts_->getBinding(actionId), key);
}

synth::ClipId TimelineClipLaneArea::keyboardVerbTarget() const {
    if (const auto id = getKeyboardClip(); id.isValid())
        return id;
    if (doc_ == nullptr || selection_.size() != 1)
        return {};
    const auto id = selection_.getSelected().front();
    return doc_->getClip(id) != nullptr ? id : synth::ClipId{};
}

bool TimelineClipLaneArea::returnToTrackHeader(synth::ClipId id) {
    const auto row = id.isValid() ? doc_->getRowForClip(id) : synth::ClipRow{};
    if (!row.track.isValid())
        return false;
    keyboardClip_ = {};
    announcedKeyboardText_ = {};
    repaint();
    if (onReturnToTrackHeaderRequested)
        onReturnToTrackHeaderRequested(row);
    return true;
}

// Escape is a fixed platform key (like Delete) and so is not in the shortcut table; Shift+Tab is the region cycle's
// key; every other verb resolves through a Timeline-category action. Nothing here runs mid-drag or while the inline
// rename editor owns the keyboard.
bool TimelineClipLaneArea::handleKeyboardClipKey(const juce::KeyPress& key) {
    if (doc_ == nullptr || renameEditor_ != nullptr || dragMode_ != DragMode::None)
        return false;

    // Shift+Tab (the region cycle's backward key) walks back from the clip to its track's row, as Escape does; Tab goes
    // on to the next region.
    const juce::KeyPress shiftTab(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0);
    if (key == juce::KeyPress::escapeKey || matchesClipAction(key, "focusPrevRegion", shiftTab))
        return returnToTrackHeader(getKeyboardClip());

    // Acts on the whole selection, so it is resolved before the single keyboard-verb target.
    const juce::KeyPress linkedKey('d', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    if (matchesClipAction(key, "timelineClipDuplicateLinked", linkedKey))
        return duplicateLinkedSelection();

    const auto id = keyboardVerbTarget();
    if (handleLaneRangeKey(key, range_.isOnLane() ? synth::ClipRow{range_.getAnchorTrack(), range_.getLane()}
                                                  : doc_->getRowForClip(id)))
        return true;
    if (!id.isValid())
        return false;
    const auto* row = doc_->getRowClips(doc_->getRowForClip(id));
    if (row == nullptr)
        return false;

    const auto plain = [](int code) { return juce::KeyPress(code, juce::ModifierKeys::noModifiers, 0); };
    const auto withAlt = [](int code) { return juce::KeyPress(code, juce::ModifierKeys::altModifier, 0); };

    synth::ClipId target;
    if (matchesClipAction(key, "timelineClipPrevious", plain(juce::KeyPress::leftKey))) {
        // Right on the track row came in here, so Left off the first clip goes back to it.
        target = clipnav::adjacentInRow(*row, id, -1);
        if (!target.isValid())
            return returnToTrackHeader(id);
    } else if (matchesClipAction(key, "timelineClipNext", plain(juce::KeyPress::rightKey)))
        target = clipnav::adjacentInRow(*row, id, 1);
    else if (matchesClipAction(key, "timelineClipAbove", plain(juce::KeyPress::upKey)))
        target = clipnav::nearestInAdjacentRow(openRows(), id, -1);
    else if (matchesClipAction(key, "timelineClipBelow", plain(juce::KeyPress::downKey)))
        target = clipnav::nearestInAdjacentRow(openRows(), id, 1);
    else if (matchesClipAction(key, "timelineClipOpen", plain(juce::KeyPress::returnKey))) {
        // The same hook a double-click on the clip fires.
        if (TrackFreezeUi::refuseClipEdit(freezeUi_, *doc_, id))
            return true;
        if (onClipDoubleClicked)
            onClipDoubleClicked(id);
        return true;
    } else if (matchesClipAction(key, "timelineClipMoveEarlier", withAlt(juce::KeyPress::leftKey))) {
        moveKeyboardClipByStep(id, -1);
        return true;
    } else if (matchesClipAction(key, "timelineClipMoveLater", withAlt(juce::KeyPress::rightKey))) {
        moveKeyboardClipByStep(id, 1);
        return true;
    } else if (matchesClipAction(key, "timelineMoveLaneUp", withAlt(juce::KeyPress::upKey))) {
        moveSelectionByRow(-1);
        return true;
    } else if (matchesClipAction(key, "timelineMoveLaneDown", withAlt(juce::KeyPress::downKey))) {
        moveSelectionByRow(1);
        return true;
    } else
        return handles_->handleKey(key);

    // A step with nowhere to go (the last clip, no clipped track above) is consumed but
    // changes nothing, like the track header's clamped Up/Down. A clip picked with the mouse still
    // becomes the keyboard clip, so the ring and description follow the first key press.
    setKeyboardClip(target.isValid() ? target : id);
    return true;
}

//==============================================================================
double TimelineClipLaneArea::keyboardGridStepBeats() const {
    // The chosen division even when the snap switch is off: the keys step a known musical amount.
    const double step = viewState_.divisionBeatsRaw(currentBeatsPerBar());
    return step > 0.0 ? step : kFallbackStepBeats;
}

// Every clip row on screen, top to bottom: closed take lanes and folded tracks are not walked.
std::vector<const std::vector<synth::Clip>*> TimelineClipLaneArea::openRows() const {
    std::vector<const std::vector<synth::Clip>*> rows;
    const auto layout = getRowLayout();
    for (const auto& row : clipRows(layout))
        if (row.clips != nullptr && layout.rowHeight(row.ref) > 0)
            rows.push_back(row.clips);
    return rows;
}

// One recordTimelineChange around the same synth::TimelineDoc::moveClip a pointer move commits
// with. The clip keeps its id, so it stays the keyboard clip; it is clamped at beat 0.
void TimelineClipLaneArea::moveKeyboardClipByStep(synth::ClipId id, int direction) {
    const auto* clip = doc_->getClip(id);
    if (clip == nullptr || TrackFreezeUi::refuseClipEdit(freezeUi_, *doc_, id))
        return;
    const double newStart = std::max(0.0, clip->startBeat + (double)direction * keyboardGridStepBeats());
    if (std::abs(newStart - clip->startBeat) < 1e-9)
        return;

    bool trimmed = false;
    auto mutate = [this, id, newStart, &trimmed] {
        doc_->moveClip(id, newStart);
        trimmed = doc_->capClipToPlacement(id); // the clip never runs past the section it now starts in
    };
    if (undoManager_ != nullptr)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    if (trimmed && onClipCappedBySection)
        onClipCappedBySection(kClipEndTrimmedBySectionToast);

    keyboardClip_ = id;
    selection_.setSelection({id});
    publishKeyboardClip();
}

// The selected clips go one row up or down together, as a vertical drag of them would: nothing moves unless every one
// has a row there that takes it. Down from the last take lane lands on the empty row, which becomes a lane.
void TimelineClipLaneArea::moveSelectionByRow(int step) {
    if (doc_ == nullptr)
        return;
    const auto ids = selection_.getSelected();
    const auto layout = getRowLayout();
    std::vector<synth::ClipRow> rows;
    for (const auto id : ids) {
        const auto* clip = doc_->getClip(id);
        if (clip == nullptr || TrackFreezeUi::refuseClipEdit(freezeUi_, *doc_, id))
            return;
        const auto from = rowRefOf(*doc_, doc_->getRowForClip(id));
        const auto to = steppedRow(layout, from, step);
        const auto view = clipRowAt(*doc_, to);
        const bool audio = clip->assetRef.isNotEmpty();
        if (to == from || !view || view->track->kind != (audio ? synth::TrackKind::Audio : synth::TrackKind::Midi) ||
            TrackFreezeUi::refuseEdit(freezeUi_, *doc_, view->track->id))
            return;
        rows.push_back(view->docRow());
    }
    if (rows.empty())
        return;
    auto mutate = [this, ids, rows]() mutable {
        settleRows(*doc_, rows);
        for (std::size_t i = 0; i < ids.size(); ++i)
            doc_->moveClipToTrack(ids[i], rows[i], doc_->getClip(ids[i])->startBeat);
    };
    if (undoManager_ != nullptr)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    if (ids.size() == 1)
        keyboardClip_ = ids.front();
    selection_.setSelection(ids);
    publishKeyboardClip();
}

//==============================================================================
// The keyboard clip's ring: the shared small-control focus ring, around the clip, drawn only while
// the lane holds keyboard focus (paintFocusRing checks that itself).
void TimelineClipLaneArea::paintKeyboardClipRing(juce::Graphics& g) {
    const auto id = getKeyboardClip();
    if (!id.isValid())
        return;
    const auto rect = getClipRect(id);
    if (rect.isEmpty())
        return;
    synth::ui::paintFocusRing(g, paintableRect(rect, g.getClipBounds()).toFloat().expanded(1.5f), *this, 4.0f);
}

void TimelineClipLaneArea::focusGained(juce::Component::FocusChangeType) {
    if (keyboardClip_.isValid())
        repaint();
}

void TimelineClipLaneArea::focusLost(juce::Component::FocusChangeType) {
    if (keyboardClip_.isValid())
        repaint();
}

} // namespace synth::ui
