// Concern: TimelineTakeLanes (TimelineTakeLanes.h): the header cells, how high each lane is while lanes fold, come and
// go, and where the keyboard stands. The edits of whole lanes and the reorder drag are TimelineTakeLanesEdits.cpp.
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"

#include "Timeline/TakeComp.h"
#include "UI/Timeline/DrawnMuted.h"
#include "UI/Timeline/TrackColour.h"
#include "UI/Timeline/TrackTakesButton.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace synth::ui {

TimelineTakeLanes::TimelineTakeLanes(juce::Component& headerParent)
    : headerParent_(headerParent)
    , fold_(headerParent)
    , laneFold_(headerParent)
    , drag_(headerParent, [this] { relayout(); })
    , glideUpdater_(&headerParent) {
    fold_.onFrame = [this] { relayout(); };
    laneFold_.onFrame = [this] { relayout(); };
    laneFold_.onSettled = [this] { leaving_.clear(); };
}

TimelineTakeLanes::~TimelineTakeLanes() = default;

void TimelineTakeLanes::relayout() {
    if (onLayoutChanged)
        onLayoutChanged();
}

bool TimelineTakeLanes::canHaveLanes(synth::TrackId track) const {
    const auto* t = doc_ != nullptr ? doc_->getTrack(track) : nullptr;
    return t != nullptr && t->kind == synth::TrackKind::Audio;
}

int TimelineTakeLanes::laneCount(synth::TrackId track) const {
    const auto* t = doc_ != nullptr ? doc_->getTrack(track) : nullptr;
    return t != nullptr ? (int)t->takeLanes.size() : 0;
}

std::vector<synth::ClipRow> TimelineTakeLanes::rowsOf(const synth::Track& track) const {
    std::vector<synth::ClipRow> rows;
    for (const auto& lane : track.takeLanes)
        rows.emplace_back(track.id, lane.id);
    rows.push_back(synth::ClipRow::newLaneOf(track.id));
    return rows;
}

// ---------------------------------------------------------------------------------------------- heights and motion --

double TimelineTakeLanes::heightScaleOf(const synth::Track& track) const {
    return heightDrag_ && heightDrag_->track == track.id ? heightDrag_->scale : track.takeLaneHeightScale;
}

float TimelineTakeLanes::presenceOf(synth::ClipRow row) const {
    return laneFold_.openness(synth::TrackId{row.isNewLane() ? -row.track.value : row.lane.value});
}

std::vector<LaneSlot> TimelineTakeLanes::slotsOf(const synth::Track& track) const {
    std::vector<LaneSlot> slots;
    const float open = fold_.openness(track.id);
    if (track.kind != synth::TrackKind::Audio || (open <= 0.0f && !isExpanded(track.id)))
        return slots;
    const double full = kRowHeight * heightScaleOf(track) * (double)open;
    const auto px = [full](float presence) { return (int)std::lround(full * (double)presence); };
    const auto rows = rowsOf(track);
    for (int i = 0; i < (int)rows.size(); ++i) {
        LaneSlot slot{px(presenceOf(rows[(size_t)i])), 0, drawnOffsetOf(track, i)};
        for (const auto& gone : leaving_)
            if (gone.track == track.id.value && std::min(gone.index, (int)rows.size() - 1) == i)
                slot.gapAbove += px(laneFold_.openness(synth::TrackId{gone.lane}));
        slots.push_back(slot);
    }
    return slots;
}

std::vector<std::vector<LaneSlot>> TimelineTakeLanes::laneSlots() const {
    std::vector<std::vector<LaneSlot>> all;
    if (doc_ != nullptr)
        for (const auto& track : doc_->getTracks())
            all.push_back(slotsOf(track));
    return all;
}

int TimelineTakeLanes::blockHeight(synth::TrackId track) const {
    const auto* t = doc_ != nullptr ? doc_->getTrack(track) : nullptr;
    int height = 0;
    if (t != nullptr)
        for (const auto& slot : slotsOf(*t))
            height += slot.total();
    return height;
}

std::vector<int> TimelineTakeLanes::extraHeights() const {
    std::vector<int> extras;
    if (doc_ != nullptr)
        for (const auto& t : doc_->getTracks())
            extras.push_back(blockHeight(t.id));
    return extras;
}

// What came and went since the last sync. A new lane at the bottom took the empty lane's place, so it stands at full
// height and the next empty lane grows under it; any other new lane grows where it was put. A lane that is gone leaves
// its room behind, which shrinks.
void TimelineTakeLanes::noteLaneChanges(const synth::Track& track,
                                        std::map<std::int64_t, TrackFolderFold::Pose>& start) {
    std::vector<std::int64_t> now;
    for (const auto& lane : track.takeLanes)
        now.push_back(lane.id.value);
    const auto known = knownLanes_.find(track.id.value);
    if (known == knownLanes_.end()) {
        knownLanes_[track.id.value] = now;
        return;
    }
    const auto before = std::exchange(known->second, now);
    const auto has = [](const std::vector<std::int64_t>& ids, std::int64_t id) {
        return std::find(ids.begin(), ids.end(), id) != ids.end();
    };
    for (size_t i = 0; i < now.size(); ++i)
        if (!has(before, now[i]))
            start[i + 1 == now.size() ? -track.id.value : now[i]].openness = 0.0f;
    for (size_t i = 0; i < before.size(); ++i)
        if (!has(now, before[i]))
            leaving_.push_back({track.id.value, before[i], (int)i});
    leaving_.erase(std::remove_if(leaving_.begin(), leaving_.end(),
                                  [&](const Leaving& gone) {
                                      return gone.track == track.id.value && has(now, gone.lane); // an undo mid-way
                                  }),
                   leaving_.end());
    if (!committingDrag_ && before != now && before.size() == now.size() &&
        std::is_permutation(before.begin(), before.end(), now.begin()))
        startGlide(track, before);
}

// Every lane's target is full height, a leaving one's is none. A lane that should grow is first shown at nothing: the
// fold starts a row it has not seen at its target.
void TimelineTakeLanes::retargetMotion(bool animate) {
    std::map<std::int64_t, TrackFolderFold::Pose> open, start, target;
    if (doc_ != nullptr)
        for (const auto& track : doc_->getTracks()) {
            if (track.kind != synth::TrackKind::Audio)
                continue;
            open[track.id.value].openness = isExpanded(track.id) ? 1.0f : 0.0f;
            noteLaneChanges(track, start);
            for (const auto& row : rowsOf(track))
                target[row.isNewLane() ? -track.id.value : row.lane.value] = {};
        }
    for (auto it = knownLanes_.begin(); it != knownLanes_.end();)
        it = open.count(it->first) == 0 ? knownLanes_.erase(it) : std::next(it);
    leaving_.erase(std::remove_if(leaving_.begin(), leaving_.end(),
                                  [&](const Leaving& gone) { return open.count(gone.track) == 0; }),
                   leaving_.end());
    for (const auto& gone : leaving_)
        target[gone.lane].openness = 0.0f;
    if (!start.empty()) {
        // The empty lane is known already, so it is forgotten first to start from nothing.
        auto without = target;
        for (const auto& [id, pose] : start)
            without.erase(id);
        laneFold_.retarget(std::move(without), animate);
        auto first = target;
        for (const auto& [id, pose] : start)
            first[id] = pose;
        laneFold_.retarget(std::move(first), animate);
    }
    laneFold_.retarget(std::move(target), animate);
    fold_.retarget(std::move(open), animate);
}

// A key or an undo changed the order: each lane is drawn from where it stood and eases to its place.
void TimelineTakeLanes::startGlide(const synth::Track& track, const std::vector<std::int64_t>& before) {
    glide_.stop(glideUpdater_);
    glideFrom_.clear();
    glideLeft_ = 0.0f;
    if (!isExpanded(track.id) || !FadeVisibility::canAnimateIn(&headerParent_) || prefersReducedMotion())
        return;
    const double height = kRowHeight * heightScaleOf(track);
    for (size_t i = 0; i < track.takeLanes.size(); ++i) {
        const auto id = track.takeLanes[i].id.value;
        const auto was = std::find(before.begin(), before.end(), id) - before.begin();
        glideFrom_[id] = (float)((double)(was - (std::ptrdiff_t)i) * height);
    }
    glideLeft_ = 1.0f;
    glide_.start(
        glideUpdater_, TrackFolderFold::kFoldMs, easeOutCubic,
        [this](float t) {
            glideLeft_ = 1.0f - t;
            relayout();
        },
        [this] {
            glideLeft_ = 0.0f;
            glideFrom_.clear();
            relayout();
        });
}

std::vector<float> TimelineTakeLanes::laneStarts(const synth::Track& track) const {
    const auto origin = firstY_.find(track.id.value);
    const float first = origin != firstY_.end() ? (float)origin->second : 0.0f;
    const float height = (float)std::lround(kRowHeight * heightScaleOf(track));
    std::vector<float> starts;
    for (size_t i = 0; i < track.takeLanes.size(); ++i)
        starts.push_back(first + (float)i * height);
    return starts;
}

int TimelineTakeLanes::drawnOffsetOf(const synth::Track& track, int lane) const {
    if (lane >= (int)track.takeLanes.size())
        return 0;
    const auto id = track.takeLanes[(size_t)lane].id.value;
    if (drag_.isReordering() && dragTrack_ == track.id.value) {
        const auto at = std::find(dragLanes_.begin(), dragLanes_.end(), id);
        if (at == dragLanes_.end())
            return 0;
        const int key = (int)(at - dragLanes_.begin());
        const auto& animator = drag_.animator();
        const float drawn = key == animator.getDraggedKey() ? animator.getDraggedStart() : animator.getLayoutStart(key);
        return (int)std::lround(drawn - laneStarts(track)[(size_t)lane]);
    }
    const auto from = glideFrom_.find(id);
    return from == glideFrom_.end() ? 0 : (int)std::lround(from->second * glideLeft_);
}

void TimelineTakeLanes::landMotionForTest() {
    fold_.landForTest();
    laneFold_.landForTest();
    glide_.stop(glideUpdater_);
    glideFrom_.clear();
    glideLeft_ = 0.0f;
    relayout();
}

// ----------------------------------------------------------------------------------------------------- the cells --

void TimelineTakeLanes::makeHeader(synth::ClipRow row) {
    auto header = std::make_unique<TakeHeader>();
    header->onFocused = [this, row] {
        active_ = row;
        if (onLaneFocused)
            onLaneFocused(row);
    };
    header->soloButton().onFocused = header->onFocused;
    header->onSolo = [this, row] { toggleSolo(row); };
    header->onRenamed = [this, row](const juce::String& name) { renameLane(row, name); };
    header->onKey = [this, row](const juce::KeyPress& key) { return onLaneKey && onLaneKey(row, key); };
    header->onMenu = [this, row] {
        if (onLaneMenu)
            onLaneMenu(row);
    };
    header->onDragPress = [this, row](int screenY) { beginDrag(row, screenY); };
    header->onDragMove = [this](int screenY) { dragTo(screenY); };
    header->onDragRelease = [this] { endDrag(); };
    auto& handle = header->heightHandle();
    handle.onDragStarted = [this, row] { beginHeightDrag(row); };
    handle.onDragged = [this](int deltaPx) { dragHeight(deltaPx); };
    handle.onDragEnded = [this] { endHeightDrag(); };
    handle.onResetRequested = [this, row] { stepHeight(row.track, 0); };
    headerParent_.addChildComponent(*header);
    headers_[keyOf(row)] = std::move(header);
}

void TimelineTakeLanes::refreshHeader(synth::ClipRow row, const synth::Track& track, int trackIndex) {
    auto& header = *headers_[keyOf(row)];
    TakeHeader::Content content;
    content.trackColour =
        drawnTrackColour(track, trackIndex, DrawnMuteStates::read(*doc_, nullptr).trackMuted(track.id));
    if (row.isNewLane()) {
        content.label = "Empty lane";
        content.title = "Empty lane of " + track.name;
        content.tooltip = "Empty lane: drop a file or clip here, or record";
        content.empty = true;
        header.setContent(content);
        return;
    }
    const auto& lane = *doc_->getTakeLane(row.lane);
    const synth::TakeTime time{secondsPerBeat ? secondsPerBeat() : 0.5, tempoMap ? tempoMap() : nullptr};
    double played = 0.0, length = 0.0;
    for (const auto& clip : lane.clips) {
        length += clip.lengthBeats;
        for (const auto& span : synth::litSpansOf(track, lane, clip, time))
            played += span.endBeat - span.startBeat;
    }
    const auto beats = juce::String(played, 1) + " of its " + juce::String(length, 1) + " beats";
    content.label = lane.name;
    content.title = lane.name + " of " + track.name + (lane.clips.empty() ? ", empty" : ", plays " + beats);
    content.tooltip = (lane.clips.empty() ? lane.name + ": nothing in it yet." : lane.name + ": plays " + beats + ".") +
                      " Drag across it with the Range tool to play that stretch. Drag here to reorder, double-click to "
                      "rename, right-click for more";
    content.playing = played > 0.0;
    header.setContent(content);
    auto shortcut = soloShortcutText ? soloShortcutText() : juce::String();
    if (shortcut.length() == 1)
        shortcut = juce::String::charToString(
            juce::CharacterFunctions::toUpperCase(shortcut[0])); // not-ui-text: one key cap letter, "T"
    header.setSolo(track.soloLane == lane.id, "Solo " + lane.name + " of " + track.name,
                   "Solo this take" + (shortcut.isNotEmpty() ? " (" + shortcut + ")" : juce::String()));
}

// The pool follows the doc: a cell per lane of every audio track and one for its empty lane.
void TimelineTakeLanes::sync(bool animate) {
    std::set<Key> wanted;
    std::set<std::int64_t> audioTracks;
    if (doc_ != nullptr) {
        const auto& tracks = doc_->getTracks();
        for (int i = 0; i < (int)tracks.size(); ++i) {
            const auto& track = tracks[(size_t)i];
            if (track.kind != synth::TrackKind::Audio)
                continue;
            audioTracks.insert(track.id.value);
            for (const auto& row : rowsOf(track)) {
                wanted.insert(keyOf(row));
                if (headers_.count(keyOf(row)) == 0)
                    makeHeader(row);
                refreshHeader(row, track, i);
            }
        }
    }
    for (auto it = headers_.begin(); it != headers_.end();) {
        if (wanted.count(it->first) > 0) {
            ++it;
            continue;
        }
        if (active_ && keyOf(*active_) == it->first)
            active_.reset();
        it = headers_.erase(it);
    }
    for (auto it = expanded_.begin(); it != expanded_.end();)
        it = audioTracks.count(*it) == 0 ? expanded_.erase(it) : std::next(it);
    if (dragTrack_ != 0 && !committingDrag_ && drag_.isReordering()) {
        const auto known = knownLanes_.find(dragTrack_);
        const auto* track = doc_ != nullptr ? doc_->getTrack(synth::TrackId{dragTrack_}) : nullptr;
        if (track == nullptr || known == knownLanes_.end() || known->second.size() != track->takeLanes.size())
            drag_.discard(); // the lanes changed under the drag
    }
    retargetMotion(animate);
    for (const auto id : audioTracks)
        syncTakesButton(synth::TrackId{id});
}

void TimelineTakeLanes::setExpanded(synth::TrackId track, bool expanded) {
    if (!canHaveLanes(track) || isExpanded(track) == expanded)
        return;
    if (expanded) {
        expanded_.insert(track.value);
    } else {
        if (const auto row = focusedRow(); row && row->track == track && onFocusLeaveUp)
            onFocusLeaveUp(track);
        expanded_.erase(track.value);
        if (onLanesClosing)
            onLanesClosing(track);
    }
    sync(true);
    relayout();
}

bool TimelineTakeLanes::toggle(synth::TrackId track) {
    if (!canHaveLanes(track))
        return false;
    setExpanded(track, !isExpanded(track));
    return true;
}

// The track's Takes button follows the doc and the fold: its count and words from the doc, lit as open as the lanes.
void TimelineTakeLanes::syncTakesButton(synth::TrackId track) {
    auto* button = takesButtonFor && canHaveLanes(track) ? takesButtonFor(track) : nullptr;
    if (button == nullptr)
        return;
    button->setShown(true);
    button->setTakes(laneCount(track), isExpanded(track), doc_->getTrack(track)->name,
                     toggleShortcutText ? toggleShortcutText() : juce::String());
    button->setLit(fold_.openness(track));
}

void TimelineTakeLanes::placeHeadersFor(synth::TrackId trackId, int firstY, juce::Range<int> across, bool shown,
                                        float alpha) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(trackId) : nullptr;
    if (track == nullptr || track->kind != synth::TrackKind::Audio)
        return;
    syncTakesButton(trackId);
    firstY_[trackId.value] = firstY;
    const float open = fold_.openness(trackId);
    const auto slots = slotsOf(*track);
    const auto rows = rowsOf(*track);
    int y = firstY;
    for (size_t i = 0; i < rows.size(); ++i) {
        auto* header = headerFor(rows[i]);
        if (header == nullptr)
            continue; // the doc is ahead of the pool for a moment
        const LaneSlot slot = i < slots.size() ? slots[i] : LaneSlot{};
        header->setVisible(shown && i < slots.size());
        header->setAlpha(alpha * open * presenceOf(rows[i]));
        header->setBounds(across.getStart(), y + slot.gapAbove + slot.offset, across.getLength(), slot.height);
        y += slot.total();
    }
    if (drag_.isReordering() && dragTrack_ == trackId.value) {
        const auto lifted = dragLanes_[(size_t)drag_.animator().getDraggedKey()];
        if (auto* header = headerFor({trackId, synth::TakeLaneId{lifted}}))
            header->toFront(false);
    }
}

TakeHeader* TimelineTakeLanes::headerFor(synth::ClipRow row) const {
    const auto it = headers_.find(keyOf(row));
    return it == headers_.end() ? nullptr : it->second.get();
}

// -------------------------------------------------------------------------------------------------- the keyboard --

std::optional<synth::ClipRow> TimelineTakeLanes::focusedRow() const {
    for (const auto& [key, header] : headers_)
        if (header->holdsFocus())
            return synth::ClipRow{synth::TrackId{key.first}, synth::TakeLaneId{key.second}};
    return std::nullopt;
}

bool TimelineTakeLanes::focusLane(synth::ClipRow row) {
    if (row.isLane())
        setExpanded(row.track, true);
    auto* header = headerFor(row);
    if (header == nullptr)
        return false;
    header->grabKeyboardFocus();
    if (header->onFocused)
        header->onFocused(); // off screen nothing takes real focus, and the lane is still the active one
    return true;
}

std::vector<juce::Component*> TimelineTakeLanes::keyboardStopsFor(synth::TrackId track) const {
    std::vector<juce::Component*> stops;
    if (isExpanded(track) && canHaveLanes(track))
        for (const auto& row : rowsOf(*doc_->getTrack(track)))
            if (auto* header = headerFor(row))
                stops.push_back(header);
    return stops;
}

// Every lane is a stop, top to bottom, the empty one last; the bottom end stays put.
bool TimelineTakeLanes::moveFocus(synth::TrackId trackId, int direction) {
    if (!canHaveLanes(trackId))
        return false;
    const auto rows = rowsOf(*doc_->getTrack(trackId));
    const auto focused = focusedRow();
    const auto at = focused ? std::find(rows.begin(), rows.end(), *focused) : rows.end();
    if (at == rows.end())
        return direction > 0 ? focusLane(rows.front()) : true;
    const auto next = (at - rows.begin()) + direction;
    if (next < 0) {
        if (onFocusLeaveUp)
            onFocusLeaveUp(trackId);
        return true;
    }
    return next >= (std::ptrdiff_t)rows.size() || focusLane(rows[(size_t)next]);
}

} // namespace synth::ui
