// Concern: the Patch section's headings -- which lanes sit under which, their rows and folds -- and the glide of a lane
// or heading whose home changed (to another track, another heading or another place in the order). A gliding block
// leaves an empty closing gap, grows into its new slot and is drawn whole on the way from where it stood.
// docs/timeline/lane-motion.md "Lanes that change home".
#include "UI/Timeline/AutomationLanes/TimelineAutomationLanes/TimelineAutomationLanes.h"

#include "AppUndoManager.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchHeadingRow.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchSection.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
bool holds(const PatchSection& section, synth::LaneId lane) {
    return std::find(section.lanes.begin(), section.lanes.end(), lane) != section.lanes.end();
}
} // namespace

juce::String TimelineAutomationLanes::headingMotionKey(const juce::String& sectionKey) { return "head:" + sectionKey; }

const std::vector<PatchSection>& TimelineAutomationLanes::sections() const {
    static const std::vector<PatchSection> none;
    return patchSections_ != nullptr ? *patchSections_ : none;
}

// Kept as they are through an undo or redo step: the graph and the timeline are restored one after the other, and the
// headings read both. settleRestore() derives them once the step is whole.
bool TimelineAutomationLanes::refreshPatchSections() {
    if (!patchSectionsSource || (undo_ != nullptr && undo_->isRestoring()))
        return false;
    auto derived = patchSectionsSource();
    if (derived == sections())
        return false;
    patchSections_ = std::make_unique<std::vector<PatchSection>>(std::move(derived));
    return true;
}

void TimelineAutomationLanes::settleRestore() {
    releaseHeldModulators();
    if (doc_ == nullptr || (undo_ != nullptr && undo_->isRestoring()))
        return;
    // Only a step that gave a lane or a heading a new place needs the rows again: each edit derives them once.
    if (!refreshPatchSections() && blockHomes() == blockHomes_ && blockOrder() == settledOrder_) {
        refreshSharedMarks();
        return;
    }
    sync();
    if (onLayoutChanged)
        onLayoutChanged();
}

const PatchSection* TimelineAutomationLanes::sectionOf(synth::LaneId lane) const {
    for (const auto& section : sections())
        if (holds(section, lane))
            return &section;
    return nullptr;
}

// Lanes no heading claims (a module that is gone) come first, so none reads as part of a voice.
std::vector<TimelineAutomationLanes::Entry> TimelineAutomationLanes::entriesOf(const synth::Track& track) const {
    std::vector<Entry> entries;
    const bool sectioned = track.kind == synth::TrackKind::Automation && !sections().empty();
    for (const auto& lane : track.lanes)
        if (!sectioned || sectionOf(lane.id) == nullptr)
            entries.push_back({&lane, nullptr});
    if (!sectioned)
        return entries;
    for (const auto& section : sections()) {
        const bool headed = std::any_of(track.lanes.begin(), track.lanes.end(), [&](const synth::AutomationLane& lane) {
            return holds(section, lane.id) && !isAmountLane(lane.id);
        });
        if (headed)
            entries.push_back({nullptr, &section});
        if (headed && isSectionCollapsed(section.key))
            continue;
        for (const auto& lane : track.lanes)
            if (holds(section, lane.id))
                entries.push_back({&lane, nullptr});
    }
    return entries;
}

std::vector<const synth::AutomationLane*> TimelineAutomationLanes::displayLanes(const synth::Track& track) const {
    std::vector<const synth::AutomationLane*> lanes;
    for (const auto& entry : entriesOf(track))
        if (entry.lane != nullptr)
            lanes.push_back(entry.lane);
    return lanes;
}

int TimelineAutomationLanes::voiceCountOf(synth::TrackId track) const {
    const auto* t = doc_ != nullptr ? doc_->getTrack(track) : nullptr;
    if (t == nullptr || t->kind != synth::TrackKind::Automation)
        return 0;
    const auto entries = entriesOf(*t);
    return static_cast<int>(std::count_if(entries.begin(), entries.end(), [](const Entry& entry) {
        return entry.heading != nullptr && entry.heading->kind == PatchSection::Kind::Voice;
    }));
}

void TimelineAutomationLanes::setSectionCollapsed(const juce::String& key, bool collapsed) {
    if (collapsed == isSectionCollapsed(key))
        return;
    if (collapsed)
        collapsedSections_.insert(key);
    else
        collapsedSections_.erase(key);
    sync();
    if (onLayoutChanged)
        onLayoutChanged();
}

void TimelineAutomationLanes::openSectionOf(synth::LaneId lane) {
    refreshPatchSections();
    if (const auto* section = sectionOf(lane))
        setSectionCollapsed(section->key, false);
}

PatchHeadingRow* TimelineAutomationLanes::headingRow(int index) const {
    for (const auto& section : sections())
        if (const auto row = headingRows_.find(section.key); row != headingRows_.end() && index-- == 0)
            return row->second.get();
    return nullptr;
}

// One row per heading on screen, pooled by its key so focus survives a rename or a re-sort.
void TimelineAutomationLanes::syncHeadingRows() {
    std::set<juce::String> wanted;
    for (const auto& track : doc_->getTracks()) {
        if (!isVisibleLane(track))
            continue;
        for (const auto& entry : entriesOf(track)) {
            if (entry.heading == nullptr)
                continue;
            const auto& section = *entry.heading;
            wanted.insert(section.key);
            auto& row = headingRows_[section.key];
            if (row == nullptr) {
                row = std::make_unique<PatchHeadingRow>();
                auto* raw = row.get();
                raw->onToggle = [this, key = section.key] { setSectionCollapsed(key, !isSectionCollapsed(key)); };
                raw->onFocusMoveRequested = [this, raw](int direction) {
                    if (onFocusMoveRequested)
                        onFocusMoveRequested(*raw, direction);
                };
                raw->onKeyboardFocused = [this, raw] {
                    if (onKeyboardStopFocused)
                        onKeyboardStopFocused(*raw);
                };
                headerParent_.addAndMakeVisible(*raw);
            }
            const auto lanes = std::count_if(track.lanes.begin(), track.lanes.end(), [&](const auto& lane) {
                return holds(section, lane.id) && !isAmountLane(lane.id);
            });
            row->setSection(section, static_cast<int>(lanes), !isSectionCollapsed(section.key));
        }
    }
    for (auto it = headingRows_.begin(); it != headingRows_.end();)
        it = wanted.count(it->first) == 0 ? headingRows_.erase(it) : std::next(it);
}

// A new heading opens like a track fold does: its row grows from nothing.
int TimelineAutomationLanes::headingHeight(const PatchSection& section) const {
    const auto arriving = arriving_.find(headingMotionKey(section.key));
    if (arriving == arriving_.end())
        return PatchHeadingRow::kHeight;
    return std::max(0, (int)std::lround((double)PatchHeadingRow::kHeight * (double)arriving->second.now));
}

int TimelineAutomationLanes::placeHeadingRow(const PatchSection& section, int y, int height, int width) {
    const auto row = headingRows_.find(section.key);
    if (row != headingRows_.end()) {
        const auto key = headingMotionKey(section.key);
        const bool travelling = travel_.count(key) > 0;
        row->second->setBounds(0, travelledY(key, y), width, travelling ? PatchHeadingRow::kHeight : height);
        if (travelling)
            row->second->toFront(false);
    }
    return height;
}

// Headings that came or went since the last look, called with the block order before shownOrder_ takes it.
void TimelineAutomationLanes::noteHeadingChanges(const std::map<synth::TrackId, std::vector<juce::String>>& order,
                                                 bool animate) {
    if (!animate)
        return;
    const auto has = [](const std::vector<juce::String>& keys, const juce::String& key) {
        return std::find(keys.begin(), keys.end(), key) != keys.end();
    };
    for (const auto& [track, before] : shownOrder_) {
        const auto now = order.find(track);
        if (now == order.end())
            continue;
        for (const auto& [sectionKey, row] : headingRows_) {
            const auto key = headingMotionKey(sectionKey);
            if (has(before, key) && !has(now->second, key))
                retireBlock(key, row.get(), nullptr, row->getHeight(), track, blockAfter(track, key, order));
        }
        for (const auto& key : now->second)
            if (key.startsWith("head:") && !has(before, key))
                growIn(key);
    }
}

// A block's home: its track and, under Patch, its heading.
std::map<juce::String, juce::String> TimelineAutomationLanes::blockHomes() const {
    std::map<juce::String, juce::String> homes;
    for (const auto& track : doc_->getTracks()) {
        const juce::String trackId((juce::int64)track.id.value);
        for (const auto& lane : track.lanes) {
            const auto* section = track.kind == synth::TrackKind::Automation ? sectionOf(lane.id) : nullptr;
            homes[laneMotionKey(lane.id)] = trackId + "|" + (section != nullptr ? section->key : juce::String());
        }
    }
    return homes;
}

std::map<synth::TrackId, std::vector<juce::String>> TimelineAutomationLanes::blockOrder() const {
    std::map<synth::TrackId, std::vector<juce::String>> order;
    for (const auto& track : doc_->getTracks())
        if (isVisibleLane(track))
            for (const auto& entry : entriesOf(track))
                order[track.id].push_back(entry.lane != nullptr ? laneMotionKey(entry.lane->id)
                                                                : headingMotionKey(entry.heading->key));
    return order;
}

void TimelineAutomationLanes::forgetPlacedBlocks() {
    shownBlocks_.clear();
    shownOrder_.clear();
    settledOrder_.clear();
    blockHomes_.clear();
    restY_.clear();
    travel_.clear();
    travelShift_.clear();
    placedColour_.clear();
}

// Before the pools are re-derived: which blocks on screen have a new place. A lane block moves when it changed track.
// Under Patch, a block also moves when the headings were reassigned or re-sorted and what stands above it changed; a
// plain reorder of lanes has its own glide. A project load moves nothing.
std::map<juce::String, bool> TimelineAutomationLanes::prepareTravel() {
    if (undo_ != nullptr && undo_->isRestoring())
        return {};
    const bool loaded = doc_->getReplaceCount() != replaceCountSeen_;
    const auto homes = blockHomes();
    std::set<juce::String> wasShown;
    for (const auto& [track, keys] : settledOrder_)
        wasShown.insert(keys.begin(), keys.end());
    std::set<juce::String> changedHome;
    for (const auto& [key, home] : homes)
        if (const auto was = blockHomes_.find(key); was != blockHomes_.end() && was->second != home)
            changedHome.insert(key);
    blockHomes_ = homes;
    const auto order = blockOrder();
    std::map<juce::String, bool> movers;
    for (const auto& [track, keys] : order) {
        const std::vector<juce::String> none;
        const auto before = settledOrder_.find(track);
        const auto& old = before != settledOrder_.end() ? before->second : none;
        const std::set<juce::String> kept(old.begin(), old.end());
        const std::set<juce::String> present(keys.begin(), keys.end());
        std::vector<juce::String> headingsBefore, headingsNow; // those in both orders
        for (const auto& key : old)
            if (key.startsWith("head:") && present.count(key) > 0)
                headingsBefore.push_back(key);
        for (const auto& key : keys)
            if (key.startsWith("head:") && kept.count(key) > 0)
                headingsNow.push_back(key);
        const bool reassigned = !changedHome.empty() || headingsBefore != headingsNow;
        std::set<juce::String> above; // the blocks of both orders that stand over this one now
        for (const auto& key : keys) {
            const bool placed = !loaded && restY_.count(key) > 0 && wasShown.count(key) > 0;
            if (kept.count(key) == 0) {
                if (placed)
                    movers[key] = true; // from another track
                continue;
            }
            std::set<juce::String> aboveBefore;
            for (auto it = old.begin(); it != old.end() && *it != key; ++it)
                if (present.count(*it) > 0)
                    aboveBefore.insert(*it);
            if (placed && reassigned && aboveBefore != above)
                movers[key] = changedHome.count(key) > 0;
            above.insert(key);
        }
    }
    settledOrder_ = order;
    // A block no longer listed has no place a later move could start from.
    std::set<juce::String> listed;
    for (const auto& [track, keys] : order)
        listed.insert(keys.begin(), keys.end());
    for (auto it = restY_.begin(); it != restY_.end();)
        it = listed.count(it->first) == 0 ? restY_.erase(it) : std::next(it);
    return movers;
}

// After the pools: a block from another track leaves an empty closing gap there and grows into its new slot; one that
// only changed place keeps its full height. Both glide from where they were drawn.
void TimelineAutomationLanes::startTravel(const std::map<juce::String, bool>& movers) {
    if (movers.empty() || !canAnimateBlocks())
        return;
    for (const auto& [key, rehomed] : movers) {
        const auto already = travel_.find(key); // still gliding from an earlier change: stays on top
        const bool onTop = rehomed || (already != travel_.end() && already->second.rehomed);
        // Mid-glide: what is on screen, so a second change never jumps. Otherwise the colour last placed, because an
        // undo re-reads the headers before the rows learn their new home.
        std::optional<juce::Colour> fromColour;
        for (const auto& [id, header] : headers_)
            if (laneMotionKey(id) == key)
                fromColour = already == travel_.end() && placedColour_.count(key) > 0 ? placedColour_[key]
                                                                                      : header->getDrawnColour();
        travel_[key] = {restY_[key], onTop, fromColour, {0.0f, 1.0f, 0.0f}};
        for (auto& leaving : leavingLanes_)
            if (leaving.key == key) {
                leaving.header.reset();
                leaving.body.reset();
            }
    }
    startBlockMotion();
}

// A block that changed home passes over the ones it only pushes aside, whichever track was laid out last.
void TimelineAutomationLanes::raiseRehomedBlocks() {
    for (auto& [id, header] : headers_) {
        const auto found = travel_.find(laneMotionKey(id));
        if (found == travel_.end() || !found->second.rehomed)
            continue;
        header->toFront(false);
        if (auto* editor = editorFor(id))
            editor->toFront(false);
        if (const auto entry = modulators_.find(id); entry != modulators_.end()) {
            for (auto& row : entry->second.rows)
                row->toFront(false);
            for (auto& band : entry->second.bands)
                band->toFront(false);
        }
    }
}

void TimelineAutomationLanes::followLaneColour(synth::LaneId lane, std::optional<juce::Colour> from, float progress) {
    const auto apply = [&](RestoredColourGlide& glide) {
        if (from.has_value())
            glide.follow(0, *from, progress);
        else
            glide.endFollow(0);
    };
    if (const auto header = headers_.find(lane); header != headers_.end())
        apply(header->second->colourGlide());
    if (auto* curve = editorFor(lane))
        apply(curve->curveColourGlide());
    if (const auto entry = modulators_.find(lane); entry != modulators_.end()) {
        for (auto& row : entry->second.rows)
            apply(row->colourGlide());
        for (auto& band : entry->second.bands)
            if (auto* curve = band->getEditor())
                apply(curve->curveColourGlide());
    }
}

void TimelineAutomationLanes::tintTravellingLanes() {
    for (const auto& [id, header] : headers_)
        if (const auto found = travel_.find(laneMotionKey(id)); found != travel_.end())
            followLaneColour(id, found->second.fromColour, found->second.tween.now);
}

void TimelineAutomationLanes::notePlacedColours() {
    if (undo_ != nullptr && undo_->isRestoring())
        return;
    for (const auto& [id, header] : headers_)
        placedColour_[laneMotionKey(id)] = header->getRestingColour();
}

// Where the block `key` is drawn when its slot is at `slotY`, remembered as the place a later move starts from.
int TimelineAutomationLanes::travelledY(const juce::String& key, int slotY) {
    int y = slotY;
    if (const auto it = travel_.find(key); it != travel_.end())
        y = static_cast<int>(
            std::lround(it->second.from + (slotY - it->second.from) * static_cast<double>(it->second.tween.now)));
    if (undo_ == nullptr || !undo_->isRestoring())
        restY_[key] = y;
    return y;
}

} // namespace synth::ui
