// Concern: TimelineAutomationLanes' geometry -- what the lane rows add to the track layout, where
// each lane header and editor sits, and the value readouts (the playhead's, and the selected point's).
#include "UI/Timeline/AutomationLanes/TimelineAutomationLanes/TimelineAutomationLanes.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include "UI/Timeline/AutomationLanes/LaneHand/LaneHandMark.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchSection.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kDefaultLaneRowHeight = 40; // headless fallback for Metrics::timelineAutomationLaneRowHeight
constexpr int kMinLaneRowHeight = 12;
} // namespace

// Scaled by the same vertical zoom as the clip rows, so a lane keeps its proportion to its track, and by the lane's
// own height scale (AutomationLane::heightScale, or the drag preview).
int TimelineAutomationLanes::laneRowHeight(synth::LaneId lane) const {
    int base = kDefaultLaneRowHeight;
    if (auto* lf = dynamic_cast<const synth::theme::AppLookAndFeel*>(&headerParent_.getLookAndFeel()))
        base = lf->getTheme().metrics.timelineAutomationLaneRowHeight;
    return std::max(kMinLaneRowHeight,
                    (int)std::llround((double)base * viewState_.rowHeightScale * laneHeightScale(lane)));
}

int TimelineAutomationLanes::addRowHeight() const {
    return std::max(kMinLaneRowHeight,
                    (int)std::llround((double)AddAutomationRow::kBaseHeight * viewState_.rowHeightScale));
}

// A lane's block is its own row plus its modulator rows directly under it. Every geometry function
// below walks lanes through this one helper, so the header column, the lanes region and the layout's
// extra height can never disagree about where a row is.
// A modulator's amount lane has no block of its own: it is the band of that modulator's row. A block that is growing in
// counts only its share so far (TimelineAutomationLanesBlockMotion.cpp).
int TimelineAutomationLanes::laneBlockHeight(const synth::AutomationLane& lane) const {
    if (isAmountLane(lane.id))
        return 0;
    const int full = laneRowHeight(lane.id) + modulatorOffset(lane.id, modulatorCount(lane.id));
    const float presence = arrivingPresence(laneMotionKey(lane.id));
    return std::max(0, (int)std::lround((double)full * (double)presence));
}

// A track with lanes gets its "+" in the gutter of its last lane header; only a track with none needs a whole row.
bool TimelineAutomationLanes::addRowIsCompact(const synth::Track& track) const {
    for (const auto* lane : displayLanes(track))
        if (!isAmountLane(lane->id))
            return true;
    return false;
}

// The whole row goes as the track's first lane grows in, and comes back as its last one leaves, on the lane's clock.
int TimelineAutomationLanes::addRowHeightFor(const synth::Track& track) const {
    float lanesThere = 0.0f; // 1 once any lane of the track stands at full height
    int laneHeight = 0;      // that lane's full block, to round the hand-over as one sum
    if (addRowIsCompact(track)) {
        for (const auto* lane : displayLanes(track)) {
            if (isAmountLane(lane->id))
                continue;
            const float presence = arrivingPresence(laneMotionKey(lane->id));
            if (presence >= lanesThere) {
                lanesThere = presence;
                laneHeight = laneRowHeight(lane->id) + modulatorOffset(lane->id, modulatorCount(lane->id));
            }
        }
    } else {
        for (const auto& leaving : leavingLanes_)
            if (leaving.track == track.id)
                lanesThere = std::max(lanesThere, leaving.presence.now);
    }
    const double p = std::clamp((double)lanesThere, 0.0, 1.0);
    // The row plus the growing lane, rounded once, less the lane's own rounding: the two never dip by a pixel.
    const int both = (int)std::lround((double)addRowHeight() * (1.0 - p) + (double)laneHeight * p);
    return std::max(0, both - (int)std::lround((double)laneHeight * p));
}

std::vector<int> TimelineAutomationLanes::extraHeights() const {
    std::vector<int> extras;
    if (doc_ == nullptr)
        return extras;
    for (const auto& track : doc_->getTracks()) {
        extras.push_back(isVisibleLane(track) ? foldoutHeight(track) : 0);
    }
    return extras;
}

// The Automation track is drawn as a short section header, not a clip row: it holds no clips.
std::vector<int> TimelineAutomationLanes::rowHeightOverrides() const {
    std::vector<int> overrides;
    if (doc_ == nullptr)
        return overrides;
    for (const auto& track : doc_->getTracks())
        overrides.push_back(track.kind == synth::TrackKind::Automation ? kSectionRowHeight
                            : track.kind == synth::TrackKind::Folder   ? kFolderRowHeight
                                                                       : 0);
    return overrides;
}

// Called by the panel for every track header it places -- including one mid reorder-drag -- so a
// track's lane headers travel with it rather than with the static layout. While a lane of THIS track is
// being reordered its blocks take their y from the animator (matched by lane id, so the placement survives the
// doc change a drop makes); `staticY` keeps the static layout, which is what the compact "+" and the add row follow.
void TimelineAutomationLanes::placeHeadersFor(synth::TrackId track, int firstRowY, juce::Range<int> across) {
    const auto* t = doc_ != nullptr ? doc_->getTrack(track) : nullptr;
    if (t == nullptr || !isVisibleLane(*t))
        return;
    rowOrigin_[track] = firstRowY;
    rowWidth_ = across.getEnd();
    rowLeft_[track] = placingLeft_ = across.getStart();
    const int width = across.getLength();
    const bool reordering = laneDrag_.isReordering() && track == dragTrack_;
    int staticY = firstRowY;
    int lastLaneY = -1;
    int lastRowHeight = 0;
    // The track's own resize strip sits on the bottom edge of its last lane block (the Automation track has none).
    synth::LaneId lastShown;
    if (t->kind != synth::TrackKind::Automation)
        for (const auto& lane : t->lanes)
            if (!isAmountLane(lane.id))
                lastShown = lane.id;
    for (const auto& block : blocksOf(*t)) {
        if (block.leaving != nullptr) {
            placeLeavingLaneHeader(*block.leaving, staticY, width);
            staticY += block.height;
            continue;
        }
        if (block.heading != nullptr) {
            staticY += placeHeadingRow(*block.heading, staticY, block.height, width);
            continue;
        }
        const auto& lane = *block.lane;
        const int rowHeight = laneRowHeight(lane.id);
        const auto motionKey = laneMotionKey(lane.id);
        int y = staticY;
        float lift = 0.0f;
        const auto found = std::find(dragLaneIds_.begin(), dragLaneIds_.end(), lane.id);
        const int key = reordering && found != dragLaneIds_.end() ? static_cast<int>(found - dragLaneIds_.begin()) : -1;
        if (key >= 0) {
            const auto& animator = laneDrag_.animator();
            const bool dragged = key == animator.getDraggedKey();
            y = static_cast<int>(std::lround(dragged ? animator.getDraggedStart() : animator.getLayoutStart(key)));
            lift = dragged ? animator.getLift() : 0.0f;
        }
        const bool travelling = travel_.count(motionKey) > 0;
        y = travelledY(motionKey, y);
        if (travelling)
            travelShift_[lane.id] = y - staticY;
        else
            travelShift_.erase(lane.id);
        // A block growing in shows what fits so far: everything in it is cut at its bottom edge. A gliding one is
        // whole.
        const bool growing = !travelling && isGrowing(motionKey);
        const int blockBottom = y + block.height;
        const auto fit = [growing, blockBottom](int top, int height) {
            return growing ? std::clamp(blockBottom - top, 0, height) : height;
        };
        if (auto* header = headerFor(lane.id)) {
            header->setBounds(placingLeft_, y, width, fit(y, rowHeight));
            header->setLift(lift);
            lastLaneY = staticY;
            lastRowHeight = rowHeight;
            placedBlockHeights_[lane.id] = block.height;
        }
        int modY = y + rowHeight + trayExtentOf(lane.id);
        for (int i = 0; i < modulatorCount(lane.id); ++i) {
            modY += dragGapAt(lane.id, i);
            modY += placeLeavingRows(lane.id, i, modY, width);
            auto* row = modulatorRowFor(lane.id, i);
            const int height = modulatorRowHeightFor(lane.id, i);
            row->setFullHeight(modulatorRowHeight(lane.id, i));
            const auto& key = row->getInfo().key();
            if (lane.id == dragModLane_ && key == dragModInfo_.key())
                draggedRowRestY_ = modY;
            const auto pose = modulatorDragPose(lane.id, i, modY);
            const int rowY = modY + modulatorGlideOffset(key) + pose.shift;
            const bool travelling = travellingRows_.count(key) > 0;
            row->setBounds(placingLeft_, rowY, width,
                           travelling ? modulatorRowDrawHeight(lane.id, i) : fit(rowY, height));
            row->setLift(pose.lift);
            if (pose.lift > 0.0f || travelling)
                row->toFront(false);
            modY += height + trayExtentOf(lane.id, i);
        }
        modY += dragGapAt(lane.id, modulatorCount(lane.id));
        placeLeavingRows(lane.id, modulatorCount(lane.id), modY, width);
        if (headerFor(lane.id) != nullptr)
            placeLaneHeightHandles(lane, y, lane.id == lastShown,
                                   !laneDrag_.isReordering() && !growing && !modDrag_.isReordering() &&
                                       openTweens_.count(track) == 0,
                                   width);
        if (lift > 0.0f || travelling) {
            if (auto* header = headerFor(lane.id))
                header->toFront(false);
            for (int i = 0; i < modulatorCount(lane.id); ++i)
                modulatorRowFor(lane.id, i)->toFront(false);
        }
        staticY += block.height;
    }
    if (auto* row = addRowFor(track)) {
        const bool compact = addRowIsCompact(*t) && lastLaneY >= 0;
        if (compact) {
            // The empty gutter left of the last lane's colour stripe, centred on that lane's own row.
            const int size = std::min(AddAutomationRow::kCompactSize, lastRowHeight);
            row->placeAs(true, {placingLeft_ + AutomationLaneHeaderComponent::kIndent - size - 1,
                                lastLaneY + (lastRowHeight - size) / 2, size, size});
            row->toFront(false);
        } else {
            row->placeAs(false, {placingLeft_, staticY, width, addRowHeightFor(*t)}); // cut while a last lane leaves
        }
    }
    clipFoldout(*t, firstRowY + foldoutHeight(*t));
}

juce::Rectangle<int> TimelineAutomationLanes::laneRowContentBounds(synth::LaneId lane,
                                                                   const TimelineRowLayout& layout) const {
    if (doc_ == nullptr)
        return {};
    const auto& tracks = doc_->getTracks();
    for (int i = 0; i < (int)tracks.size(); ++i) {
        const auto& track = tracks[(size_t)i];
        if (!isVisibleLane(track))
            continue;
        int y = layout.trackTop(i) + layout.trackRowHeight(i) + takeBlockOf(track.id);
        const int bottom = y + foldoutHeight(track);
        for (const auto& block : blocksOf(track)) {
            if (block.lane != nullptr && block.lane->id == lane) {
                if (isAmountLane(lane))
                    return {};
                const int rowHeight = laneRowHeight(lane);
                const auto key = laneMotionKey(lane);
                const bool growing = isGrowing(key) && travel_.count(key) == 0;
                const int height = growing ? std::min(rowHeight, block.height) : rowHeight;
                return {0, y, bodies_->getWidth(), std::clamp(bottom - y, 0, height)};
            }
            y += block.height;
        }
    }
    return {};
}

juce::Rectangle<int> TimelineAutomationLanes::modulatorRowContentBounds(synth::LaneId lane, int index,
                                                                        const TimelineRowLayout& layout) const {
    if (index < 0 || index >= modulatorCount(lane))
        return {};
    const auto row = laneRowContentBounds(lane, layout);
    if (row.isEmpty())
        return {};
    const int top = row.getY() + laneRowHeight(lane) + modulatorOffset(lane, index);
    int height = modulatorRowHeightFor(lane, index);
    if (isGrowing(laneMotionKey(lane))) // a block growing in: cut at its bottom edge
        if (const auto* l = doc_->getLane(lane))
            height = std::clamp(row.getY() + laneBlockHeight(*l) - top, 0, height);
    if (const auto* track = doc_->getTrackForLane(lane); track != nullptr && openTweens_.count(track->id) > 0) {
        const auto& tracks = doc_->getTracks();
        const int i = (int)(track - tracks.data());
        const int bottom =
            layout.trackTop(i) + layout.trackRowHeight(i) + takeBlockOf(track->id) + foldoutHeight(*track);
        height = std::clamp(bottom - top, 0, height);
    }
    return {0, top, row.getWidth(), height};
}

// Editors are positioned in the lanes region's own coordinates, i.e. content y minus the shared
// vertical scroll -- the same offset the clip lanes subtract -- and clipped by the container.
void TimelineAutomationLanes::placeBodies(const TimelineRowLayout& layout) {
    if (doc_ == nullptr)
        return;
    const int scroll = (int)std::llround(viewState_.trackScrollY);
    const auto shiftOf = [this](synth::LaneId id) {
        const auto found = travelShift_.find(id);
        return found != travelShift_.end() ? found->second : 0;
    };
    for (auto& [id, editor] : editors_) {
        const auto row = laneRowContentBounds(id, layout);
        editor->setBounds(row.translated(0, shiftOf(id) - scroll));
        if (travelShift_.count(id) > 0)
            editor->toFront(false);
    }
    for (auto& [id, entry] : modulators_)
        for (int i = 0; i < (int)entry.bands.size(); ++i) {
            auto rowBounds = modulatorRowContentBounds(id, i, layout);
            const auto& key = entry.infos[(size_t)i].key();
            const bool travelling = travellingRows_.count(key) > 0;
            if (travelling && !rowBounds.isEmpty())
                rowBounds.setHeight(modulatorRowDrawHeight(id, i));
            const auto pose = modulatorDragPose(id, i, rowBounds.getY());
            entry.bands[(size_t)i]->setBounds(
                rowBounds.translated(0, shiftOf(id) - scroll + modulatorGlideOffset(key) + pose.shift));
            if (pose.lift > 0.0f || travelling)
                entry.bands[(size_t)i]->toFront(false);
        }
    placeLeavingBands(layout, scroll);
    placeLeavingLaneBodies(layout);
    raiseRehomedBlocks(); // last: every track has placed its rows by now
    tintTravellingLanes();
    repositionOverlays();
}

// An open "+" row floats beside its header over the lanes region, so it follows the header when the list scrolls.
void TimelineAutomationLanes::repositionOverlays() {
    for (auto& [id, header] : headers_)
        header->getControlStrip().repositionRow();
    for (auto& [id, entry] : modulators_)
        for (auto& row : entry.rows)
            row->getControlStrip().repositionRow();
}

// Rides the panel's existing transport poll: nothing happens while the beat stands still, and only
// headers whose row is on screen re-evaluate (each repaints only if its text changed).
void TimelineAutomationLanes::tickReadouts(double beat, int visibleTop, int visibleBottom) {
    if (beat == lastReadoutBeat_)
        return;
    lastReadoutBeat_ = beat;
    for (auto& [id, header] : headers_) {
        const auto b = header->getBounds();
        if (b.getBottom() > visibleTop && b.getY() < visibleBottom)
            header->setReadoutBeat(beat);
    }
}

void TimelineAutomationLanes::tickHands() {
    if (!handProbe)
        return;
    for (auto& [id, header] : headers_) {
        synth::HandOnLane hand;
        const bool marked = handProbe(id, hand);
        const auto& mark = header->getHandMark();
        if (marked || mark.phase() != synth::HandOnLane::Phase::None || mark.amount() > 0.0f)
            header->setHand(hand, editorFor(id));
    }
}

// The header's slot shows the keyboard-cursor point's value when that point is selected, else the
// first selected point's; with several selected it reads "3 points". Read from the doc (a drag commits on release),
// when the selection or the doc changed; a selection that empties and refills within one doc notification repaints
// nothing.
void TimelineAutomationLanes::updateSelectedReadout(synth::LaneId lane) {
    auto* header = headerFor(lane);
    if (header == nullptr)
        return;
    std::optional<juce::String> text;
    const auto* editor = editorFor(lane);
    const auto* data = doc_ != nullptr ? doc_->getLane(lane) : nullptr;
    if (editor != nullptr && data != nullptr && editor->getPointSelection().size() > 1) {
        text = juce::String(editor->getPointSelection().size()) + " points";
    } else if (editor != nullptr && data != nullptr) {
        const auto& selection = editor->getPointSelection();
        const auto cursor = selection.getCursor();
        const auto chosen =
            cursor.has_value() && selection.contains(*cursor)
                ? cursor
                : (selection.isEmpty() ? std::nullopt : std::optional<double>(selection.getSelected().front()));
        if (chosen.has_value())
            for (const auto& p : data->points)
                if (p.beat == *chosen)
                    text = laneValueText(*data, p.value, host_);
    }
    header->setSelectedPointValue(text);
}

} // namespace synth::ui
