// Concern: the take lanes' keys and their right-click menu (docs/timeline/take-comping.md). The keys that work from
// anywhere on the track are in handleTakeKey, the ones a focused lane header owns in handleTakeLaneKey.
#include "TimelinePanelComponent.h"
#include "TimelinePanelTakeKeyDefaults.h"
#include "Transport/TransportService.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Layout/RenameKey.h"
#include "UI/Timeline/DeleteTrackKey.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderInternal.h"

namespace synth::ui {

namespace {
const juce::KeyPress kDuplicate('d', juce::ModifierKeys::commandModifier, 0);

juce::KeyPress altKey(int code) { return {code, juce::ModifierKeys::altModifier, 0}; }

bool isPlain(const juce::KeyPress& key, int code) { return key == juce::KeyPress(code, juce::ModifierKeys(), 0); }
} // namespace

// The row the take keys act on: the lane or track whose header holds the keyboard, or the row of the clip that does.
// Off screen nothing holds real focus, so the stored lane or track row stands in (handleFolderKey does the same).
static synth::ClipRow takeKeyRow(const synth::TimelineDoc& doc, synth::ClipRow focusedHeader,
                                 const TimelineClipLaneArea& clips, const TimelineTakeLanes& lanes,
                                 synth::TrackId storedTrack, bool showing) {
    if (focusedHeader.track.isValid())
        return focusedHeader;
    if (clips.hasKeyboardFocus(false) && clips.getKeyboardClip().isValid())
        return doc.getRowForClip(clips.getKeyboardClip());
    if (showing)
        return {};
    return lanes.activeRow().value_or(synth::ClipRow{storedTrack});
}

// Show or hide, add a lane, move between the lanes, swipe, solo, keep the composite. Each is a rebindable action.
bool TimelinePanelComponent::handleTakeKey(const juce::KeyPress& key) {
    if (doc_ == nullptr)
        return false;
    const bool toggle = matchesAction(key, "timelineToggleTakeLanes", takekeys::toggleDefault());
    const bool insert = matchesAction(key, "timelineInsertTakeLane", takekeys::kInsert);
    const bool up = matchesAction(key, "timelineTakeLaneUp", takekeys::kUp);
    const bool down = matchesAction(key, "timelineTakeLaneDown", takekeys::kDown);
    const bool comp = matchesAction(key, "timelineCompBar", takekeys::kComp);
    const bool keep = matchesAction(key, "timelineKeepComposite", takekeys::kKeep);
    const bool solo = matchesAction(key, "timelineSoloTake", takekeys::kSolo);
    const bool make = matchesAction(key, "timelineMakeSound", takekeys::kMakeSound);
    if (!toggle && !insert && !up && !down && !comp && !keep && !solo && !make)
        return false;
    auto& lanes = takeLanes();
    const auto stored = juce::isPositiveAndBelow(focusedTrackIndex_, trackHeaderList_.headers.size())
                            ? trackHeaderList_.headers.getUnchecked(focusedTrackIndex_)->getTrackId()
                            : synth::TrackId{};
    const auto row = takeKeyRow(*doc_, focusedClipRow(), clipLaneArea_, lanes, stored, isShowing());
    // "Make a sound" needs audio, not takes: it goes to the host with the track's header to grow out of.
    if (make) {
        for (auto* header : trackHeaderList_.headers) {
            if (header->getTrackId() != row.track || !lanes.canHaveLanes(row.track))
                continue;
            if (onMakeSoundRequested)
                onMakeSoundRequested(row.track, *header);
            return true;
        }
        return false;
    }
    if (comp)
        if (const auto changed = clipLaneArea_.compSelection())
            return true;
    if (!lanes.canHaveLanes(row.track))
        return false;
    if (toggle)
        return lanes.toggle(row.track);
    if (insert) {
        lanes.insertLaneBelow(row);
        return true;
    }
    if (up || down) {
        if (row.isLane() && lanes.focusedRow() != row) // from one of the lane's clips, or off screen
            lanes.focusLane(row);
        return lanes.moveFocus(row.track, up ? -1 : 1);
    }
    if (keep)
        return lanes.keepComposite(row.track);
    // Solo and the bar swipe go on with the lane the keys were last on when the track's own header has them now.
    const auto active = lanes.activeRow();
    const auto lane = row.isLane() ? row : active && active->track == row.track ? *active : synth::ClipRow{};
    if (!lane.isLane() || lane.isNewLane())
        return false;
    if (solo)
        return lanes.toggleSolo(lane);
    const double bar = std::max(0.25, beatsPerBarFor(transport_));
    const double from = std::floor((transport_ != nullptr ? transport_->getDisplaySnapshot().ppq : 0.0) / bar) * bar;
    clipLaneArea_.compTake(lane, from, from + bar);
    return true;
}

// A lane's header answers the keys a track's header does, for its lane. The header may be gone when this returns.
bool TimelinePanelComponent::handleTakeLaneKey(synth::ClipRow row, const juce::KeyPress& key) {
    auto& lanes = takeLanes();
    auto* header = lanes.headerFor(row);
    if (doc_ == nullptr || header == nullptr || isTextEditorFocused())
        return false;
    if (clipLaneArea_.handleLaneRangeKey(key, row))
        return true;
    if (isPlain(key, juce::KeyPress::upKey) || isPlain(key, juce::KeyPress::downKey)) {
        stepFocusFromLaneStop(*header, key.isKeyCode(juce::KeyPress::upKey) ? -1 : 1);
        return true;
    }
    const juce::KeyPress tab(juce::KeyPress::tabKey), right(juce::KeyPress::rightKey);
    const juce::KeyPress shiftTab(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0);
    if (key == juce::KeyPress(juce::KeyPress::escapeKey) || matchesAction(key, "focusPrevRegion", shiftTab)) {
        returnToTrackHeader(row.track);
        return true;
    }
    if (matchesAction(key, "timelineClipNext", right))
        return enterTrackClips(row) || true; // an empty lane has nowhere to go, and the key is still this row's
    if (matchesAction(key, "focusNextRegion", tab))
        return enterTrackClips(row);
    if (isPlain(key, juce::KeyPress::returnKey)) {
        lanes.onLaneMenu(row);
        return true;
    }
    if (isRenameKeyPress(shortcuts_, key))
        return lanes.beginRename(row) || true;
    if (matchesAction(key, "timelineMoveLaneUp", altKey(juce::KeyPress::upKey)))
        return lanes.moveLane(row, -1) || true;
    if (matchesAction(key, "timelineMoveLaneDown", altKey(juce::KeyPress::downKey)))
        return lanes.moveLane(row, 1) || true;
    if (matchesAction(key, "timelineIncreaseTrackHeight", detail::kIncreaseHeightKey))
        return lanes.stepHeight(row.track, 1) || true;
    if (matchesAction(key, "timelineDecreaseTrackHeight", detail::kDecreaseHeightKey))
        return lanes.stepHeight(row.track, -1) || true;
    if (matchesAction(key, "timelineResetTrackHeight", detail::kResetHeightKey))
        return lanes.stepHeight(row.track, 0) || true;
    if (matchesAction(key, "timelineDuplicateFocusedTrack", kDuplicate))
        return lanes.duplicateLane(row) || true;
    if (isDeleteTrackKey(shortcuts_, key))
        return lanes.removeLane(row) || true;
    return false;
}

// The items are looked up again when chosen: the lanes can change while the menu is open.
juce::PopupMenu TimelinePanelComponent::buildTakeLaneMenu(synth::ClipRow row) {
    juce::PopupMenu menu;
    auto& lanes = takeLanes();
    const auto* track = doc_ != nullptr ? doc_->getTrack(row.track) : nullptr;
    if (track == nullptr || lanes.headerFor(row) == nullptr)
        return menu;
    juce::Component::SafePointer<TimelinePanelComponent> safe(this);
    const auto add = [&](const juce::String& text, const char* action, const juce::KeyPress& fallback, bool enabled,
                         std::function<void(TimelineTakeLanes&)> run, bool ticked = false) {
        juce::PopupMenu::Item item(text);
        item.setEnabled(enabled).setTicked(ticked);
        item.shortcutKeyDescription = shortcutHintFor(shortcuts_, action, fallback);
        item.setAction([safe, run = std::move(run)] {
            if (safe != nullptr)
                run(safe->takeLanes());
        });
        if (text.startsWith("Delete"))
            synth::ui::addDestructiveItem(menu, std::move(item));
        else
            menu.addItem(std::move(item));
    };
    const bool real = !row.isNewLane() && !track->freeze.active();
    const bool open = !track->freeze.active();
    add("Insert lane", "timelineInsertTakeLane", takekeys::kInsert, open, [row](auto& l) { l.insertLaneBelow(row); });
    add("Rename", "renameSelectedModule", juce::KeyPress(juce::KeyPress::F2Key), real,
        [row](auto& l) { l.beginRename(row); });
    add("Duplicate lane", "timelineDuplicateFocusedTrack", kDuplicate, real, [row](auto& l) { l.duplicateLane(row); });
    add(
        "Solo", "timelineSoloTake", takekeys::kSolo, real, [row](auto& l) { l.toggleSolo(row); },
        real && track->soloLane == row.lane);
    menu.addSeparator();
    add("Taller lanes", "timelineIncreaseTrackHeight", detail::kIncreaseHeightKey, true,
        [row](auto& l) { l.stepHeight(row.track, 1); });
    add("Shorter lanes", "timelineDecreaseTrackHeight", detail::kDecreaseHeightKey, true,
        [row](auto& l) { l.stepHeight(row.track, -1); });
    menu.addSeparator();
    add("Keep composite", "timelineKeepComposite", takekeys::kKeep, open && !track->takeLanes.empty(),
        [row](auto& l) { l.keepComposite(row.track); });
    add("Delete lane", "timelineDeleteFocusedTrack", defaultDeleteTrackKey(), real,
        [row](auto& l) { l.removeLane(row); });
    return menu;
}

} // namespace synth::ui
