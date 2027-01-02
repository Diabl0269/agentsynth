// TimelineClipLaneRange.cpp
//
// The Range tool (EditTool::Range): the time-range drag and its Shift-extension, the range's own
// painting, and the range verbs (split at both edges, delete, delete and close the gap).
// TimelineClipLaneArea is declared in TimelineClipLaneArea.h; sibling TimelineClipLane*.cpp files
// in this directory hold the rest of the class.
//
// A range is a beat span across a run of track rows (synth::ui::RangeSelectionModel), deliberately
// independent of the clip selection: it covers parts of clips and empty space alike. The two are
// kept mutually exclusive — making a range clears the clip selection, and the range itself only
// lives while the Range tool is active (setActiveTool clears it) — so Copy/Cut/Delete are never
// ambiguous about which of the two they act on.
//
// Every doc edit here is composed per gesture inside ONE AppUndoManager::recordTimelineChange, and
// passes the doc the song's tempo and tempo map (songTempo) because the doc has none of its own: it is
// what lets an audio clip cut from the left keep playing the audio that was under it.

#include "TimelineClipLaneArea.h"
#include "TimelineClipLaneInternal.h"
#include "UI/Layout/ContextMenuPlacement.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/ClipSourceTime.h"
#include "Transport/TransportService.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/RangeWash.h"
#include "UI/Timeline/SectionColours.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

using namespace detail;

namespace {
// How far either side of the range's edge lines a repaint reaches — the lines are 1.5 px and
// antialiased, so an exact-rect repaint would leave a fringe behind when an edge moves.
constexpr int kRangeRepaintMarginPx = 2;

juce::Rectangle<int> unionOf(juce::Rectangle<int> a, juce::Rectangle<int> b) {
    if (a.isEmpty())
        return b;
    if (b.isEmpty())
        return a;
    return a.getUnion(b);
}

// Every clip of the range's rows, cut at both edges. The ids are taken first: a cut re-seats a track's clips.
void splitRangeEdges(synth::TimelineDoc& doc, const TimelineClipLaneArea::RangeSpan& span,
                     const synth::SongTempo& song) {
    std::vector<synth::ClipId> ids;
    for (const auto& row : span.rows())
        if (const auto* clips = doc.getRowClips(row))
            for (const auto& clip : *clips)
                ids.push_back(clip.id);
    for (const auto id : ids)
        synth::splitClipAtSongEdges(doc, id, span.startBeat, span.endBeat, song);
}
} // namespace

//==============================================================================
// ---- Geometry ----

// Rows are CLAMPED rather than rejected: dragging above the first row or below the last keeps the
// range's edge on the outermost row, the way a text selection keeps extending past the last line.
// The beat is snapped to the grid (never below 0) so both edges always land where a split can.
std::optional<std::pair<synth::ClipRow, double>> TimelineClipLaneArea::rangePointAt(juce::Point<int> pos) const {
    if (doc_ == nullptr || doc_->getTracks().empty())
        return std::nullopt;
    const auto layout = getRowLayout();
    if (layout.trackRowHeight() <= 0)
        return std::nullopt;
    const int contentY = pos.y + (int)std::llround(viewState_.trackScrollY);
    // A y below the last row (index -1 from the layout) clamps onto the last row; one in a track's
    // automation lanes counts as that track.
    const int lastRow = (int)doc_->getTracks().size() - 1;
    const auto hit = layout.hitAtY(contentY);
    const int row = contentY < 0 ? 0 : (hit.trackIndex < 0 ? lastRow : hit.trackIndex);
    const double beat = std::max(0.0, snappedBeatAt(viewState_.xToBeat((double)pos.x)));
    const auto onRow = clipRowAt(*doc_, {row, contentY < 0 ? -1 : hit.lane});
    return std::make_pair(onRow ? onRow->docRow() : synth::ClipRow(doc_->getTracks()[(std::size_t)row].id), beat);
}

std::vector<synth::ClipRow> TimelineClipLaneArea::RangeSpan::rows() const {
    if (lane.isValid() && !tracks.empty())
        return {{tracks.front(), lane}};
    return {tracks.begin(), tracks.end()};
}

std::vector<RowRef> TimelineClipLaneArea::rangeRows() const {
    std::vector<RowRef> covered;
    if (doc_ == nullptr || !range_.hasWidth())
        return covered;
    if (range_.isOnLane()) {
        const auto row = rowRefOf(*doc_, {range_.getAnchorTrack(), range_.getLane()});
        if (row.isValid())
            covered.push_back(row);
    } else if (const auto rows = range_.coveredRows(*doc_)) {
        for (int i = rows->first; i <= rows->second; ++i)
            covered.push_back(i);
    }
    return covered;
}

juce::Rectangle<int> TimelineClipLaneArea::rangeRect() const {
    const auto rows = rangeRows();
    if (rows.empty())
        return {};
    const auto layout = getRowLayout();
    const int top = rowBounds(layout, rows.front()).getY();
    const int bottom = rowBounds(layout, rows.back()).getBottom();
    const int left = (int)std::llround(viewState_.beatToX(range_.getStartBeat()));
    const int right = (int)std::llround(viewState_.beatToX(range_.getEndBeat()));
    return {left, top, std::max(1, right - left), bottom - top};
}

std::optional<TimelineClipLaneArea::RangeSpan> TimelineClipLaneArea::getRangeSpan() const {
    if (doc_ == nullptr || !range_.hasWidth())
        return std::nullopt;
    auto tracks = range_.coveredTracks(*doc_);
    if (tracks.empty())
        return std::nullopt;
    return RangeSpan{std::move(tracks), range_.getStartBeat(), range_.getEndBeat(), range_.getLane()};
}

// Read from the transport at use time (a tempo change between two range edits must be honoured),
// with the same 120 bpm fallback the waveform painter uses when there is no transport at all.
double TimelineClipLaneArea::secondsPerBeat() const {
    double bpm = kFallbackBpm;
    if (transport_ != nullptr) {
        const double live = transport_->getDisplaySnapshot().bpm;
        if (std::isfinite(live) && live > 0.0)
            bpm = live;
    }
    return 60.0 / bpm;
}

synth::SongTempo TimelineClipLaneArea::songTempo() const {
    return {secondsPerBeat(), transport_ != nullptr ? &transport_->getTempoMap() : nullptr};
}

//==============================================================================
// ---- Setting / clearing ----

void TimelineClipLaneArea::setRange(synth::ClipRow anchorRow, double anchorBeat, synth::TrackId extentTrack,
                                    double extentBeat) {
    const auto before = rangeRect();
    range_.begin(anchorRow, std::max(0.0, anchorBeat));
    range_.extendTo(extentTrack, std::max(0.0, extentBeat));
    if (!selection_.isEmpty()) {
        selection_.clear();
        repaint(); // the deselected clips' highlight is everywhere, not just under the range
        return;
    }
    requestToolPreviewRepaint(unionOf(before, rangeRect()).expanded(kRangeRepaintMarginPx, 0));
}

void TimelineClipLaneArea::clearRange() {
    if (!range_.isActive())
        return;
    const auto before = rangeRect();
    range_.clear();
    if (dragMode_ == DragMode::Range)
        dragMode_ = DragMode::None;
    if (!before.isEmpty())
        requestToolPreviewRepaint(before.expanded(kRangeRepaintMarginPx, 0));
}

//==============================================================================
// ---- The drag ----

// Shift extends a live range from its ANCHOR (the corner the original press landed on), so the
// far edge stays put while the user reaches for the near one; otherwise the press starts a fresh
// range. Either way the clip selection is dropped — see the file comment for why the two never
// coexist.
void TimelineClipLaneArea::beginRangeGesture(const juce::MouseEvent& e) {
    const auto point = rangePointAt(e.getPosition());
    if (!point)
        return;
    rangeBeforeGesture_ = range_;
    if (e.mods.isShiftDown() && range_.isActive())
        setRange({range_.getAnchorTrack(), range_.getLane()}, range_.getAnchorBeat(), point->first.track,
                 point->second);
    else if (point->first.isNewLane())
        return clearRange(); // the empty row under the last take has nothing to pick
    else
        setRange(point->first, point->second, point->first.track, point->second);
    dragMode_ = DragMode::Range;
}

// The (track, snapped beat) extent IS the repaint gate: pointer movement inside one snap cell and
// one row repaints nothing, and a change repaints only the union of the old and new rects.
void TimelineClipLaneArea::updateRangeGesture(juce::Point<int> pos) {
    const auto point = rangePointAt(pos);
    if (!point)
        return;
    const auto track = range_.isOnLane() ? range_.getExtentTrack() : point->first.track;
    if (track == range_.getExtentTrack() && std::abs(point->second - range_.getExtentBeat()) < 1e-9)
        return;
    const auto before = rangeRect();
    range_.extendTo(track, point->second);
    requestToolPreviewRepaint(unionOf(before, rangeRect()).expanded(kRangeRepaintMarginPx, 0));
}

// Esc: the range goes back to what it was before the press (a Shift-extension returns to its old extent, a fresh
// range disappears). The clip selection the press cleared stays cleared: a range and a clip selection never coexist.
void TimelineClipLaneArea::cancelRangeGesture() {
    const auto before = rangeRect();
    range_ = rangeBeforeGesture_;
    requestToolPreviewRepaint(unionOf(before, rangeRect()).expanded(kRangeRepaintMarginPx, 0));
}

// A press that never gained width is a click, and a click with the Range tool on empty ground is
// how a range is dismissed — so a zero-width range never outlives its own release. On a take lane the
// stretch becomes what the track plays, and stays selected so the next verb acts on it.
void TimelineClipLaneArea::endRangeGesture() {
    dragMode_ = DragMode::None;
    if (!range_.hasWidth())
        clearRange();
    else if (range_.isOnLane())
        compRange();
}

// One undo step. A stretch the lane has no audio in changes nothing; every other lane's stretch gives way because the
// track can only play one of them.
bool TimelineClipLaneArea::compRange() {
    return range_.hasWidth() && range_.isOnLane() &&
           compTake({range_.getAnchorTrack(), range_.getLane()}, range_.getStartBeat(), range_.getEndBeat());
}

bool TimelineClipLaneArea::compTake(synth::ClipRow lane, double fromBeat, double toBeat) {
    if (doc_ == nullptr || !lane.isLane() || TrackFreezeUi::refuseEdit(freezeUi_, *doc_, lane.track))
        return false;
    bool changed = false;
    const auto mutate = [&] {
        changed = doc_->compTakeLane(lane.lane, fromBeat, toBeat, secondsPerBeat(), songTempo().map);
    };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    repaint();
    return changed;
}

std::optional<bool> TimelineClipLaneArea::compSelection() {
    if (range_.hasWidth() && range_.isOnLane())
        return compRange();
    struct Stretch {
        synth::ClipRow row;
        double from, to;
    };
    std::vector<Stretch> stretches;
    if (doc_ != nullptr)
        for (const auto id : selection_.getSelected())
            if (const auto row = doc_->getRowForClip(id); row.isLane())
                if (const auto* clip = doc_->getClip(id))
                    stretches.push_back({row, clip->startBeat, clip->startBeat + clip->lengthBeats});
    if (stretches.empty())
        return std::nullopt;
    for (const auto& stretch : stretches)
        if (TrackFreezeUi::refuseEdit(freezeUi_, *doc_, stretch.row.track))
            return false;
    bool changed = false;
    const auto mutate = [&] {
        for (const auto& stretch : stretches)
            changed =
                doc_->compTakeLane(stretch.row.lane, stretch.from, stretch.to, secondsPerBeat(), songTempo().map) ||
                changed;
    };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    repaint();
    return changed;
}

// Left and Right pick a bar (the one under the playhead first, then the next one over), Shift stretches the far edge a
// bar, Return makes the stretch the playing take, Escape lets it go. Picking plays nothing yet, so the keys can look
// before they swipe.
bool TimelineClipLaneArea::handleLaneRangeKey(const juce::KeyPress& key, synth::ClipRow row) {
    if (activeTool_ != EditTool::Range || doc_ == nullptr || !row.isLane() || row.isNewLane())
        return false;
    const auto mods = key.getModifiers();
    const bool shift = mods == juce::ModifierKeys(juce::ModifierKeys::shiftModifier);
    if (!shift && mods != juce::ModifierKeys())
        return false;
    const bool onThisLane = range_.hasWidth() && range_.getLane() == row.lane;
    if (key.isKeyCode(juce::KeyPress::returnKey) && onThisLane) {
        compRange();
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::escapeKey) && onThisLane) {
        clearRange();
        return true;
    }
    const int step = key.isKeyCode(juce::KeyPress::rightKey) ? 1 : key.isKeyCode(juce::KeyPress::leftKey) ? -1 : 0;
    if (step == 0)
        return false;
    const double bar = std::max(0.25, currentBeatsPerBar());
    double anchor = range_.getAnchorBeat(), extent = range_.getExtentBeat();
    if (!onThisLane) {
        const double at = transport_ != nullptr ? transport_->getDisplaySnapshot().ppq : 0.0;
        anchor = std::floor(std::max(0.0, at) / bar) * bar;
        extent = anchor + bar;
    } else if (shift) {
        extent = std::max(0.0, extent + step * bar);
        if (std::abs(extent - anchor) < 1e-9) // through nothing and out on the other side
            extent = std::max(0.0, extent + step * bar);
    } else {
        const double move = std::max(step * bar, -range_.getStartBeat());
        anchor += move;
        extent += move;
    }
    setRange(row, anchor, row.track, extent);
    return true;
}

//==============================================================================
// ---- Painting ----

// Deliberately NOT the marquee's recipe (accent fill + accent border all round): the range washes
// its whole rows in the text colour and marks only its two time edges in the accent. A marquee
// selects objects and is gone on release; a range is a span of TIME that stays, and the two must
// read differently at a glance when both tools are in use.
void TimelineClipLaneArea::paintRange(juce::Graphics& g) {
    const auto rect = rangeRect();
    if (rect.isEmpty())
        return;
    // Neighbouring rows make one block; open take lanes between two covered tracks are not in the range.
    const auto layout = getRowLayout();
    juce::Rectangle<int> block;
    const auto paintBlock = [&] {
        if (!block.isEmpty())
            rangewash::paint(g, paintableRect(block, g.getClipBounds()).toFloat(), synth::theme::themeOf(*this));
    };
    for (const auto row : rangeRows()) {
        const auto bounds = rowBounds(layout, row).withX(rect.getX()).withWidth(rect.getWidth());
        const int index = row.track;
        if (!block.isEmpty() && (index == 0 || layout.laneCount(index - 1) == 0)) {
            block.setBottom(bounds.getBottom());
            continue;
        }
        paintBlock();
        block = bounds;
    }
    paintBlock();
}

//==============================================================================
// ---- The range verbs ----

// One recordTimelineChange for the whole verb, however many clips it splits, trims, removes or
// moves across however many tracks. Whether anything changed is read off the doc's revision, so a
// range over empty time (nothing to split or delete) reports false and — because the mutation was a
// no-op — leaves no undo entry either. The range itself stays, as in Cubase: the next verb (a
// paste, a second delete) acts on the same span.
bool TimelineClipLaneArea::applyRangeChoice(RangeChoice choice) {
    const auto span = getRangeSpan();
    if (!span)
        return false;
    if (choice != RangeChoice::MakeSection) {
        for (const auto track : span->tracks)
            if (TrackFreezeUi::refuseEdit(freezeUi_, *doc_, track))
                return false;
        if (choice == RangeChoice::DeleteCloseGap) // closing the gap moves every track, so any frozen one refuses it
            for (const auto& track : doc_->getTracks())
                if (TrackFreezeUi::refuseEdit(freezeUi_, *doc_, track.id))
                    return false;
    }
    const auto song = songTempo();
    const auto revisionBefore = doc_->getRevision();

    auto mutate = [this, &span, &song, choice] {
        switch (choice) {
        case RangeChoice::SplitAtEdges:
            splitRangeEdges(*doc_, *span, song);
            break;
        case RangeChoice::Delete:
            doc_->deleteRowRange(span->rows(), span->startBeat, span->endBeat, false, song);
            break;
        case RangeChoice::DeleteCloseGap:
            doc_->deleteRowRange(span->rows(), span->startBeat, span->endBeat, true, song);
            break;
        case RangeChoice::MakeSection:
            doc_->makeSection(span->startBeat, span->endBeat, "Section " + juce::String(doc_->getSections().size() + 1),
                              sectionColourFor((int)doc_->getSections().size()), song);
            break;
        }
    };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();

    repaint();
    const bool changed = doc_->getRevision() != revisionBefore;
    if (changed && choice == RangeChoice::MakeSection && onSectionMade)
        onSectionMade(span->startBeat);
    return changed;
}

// The menu itself, apart from showing it, so a test can walk the real items without the display a shown menu needs.
juce::PopupMenu TimelineClipLaneArea::buildRangeContextMenu() {
    juce::PopupMenu menu;
    if (!getRangeSpan())
        return menu;
    menu.addItem("Split at edges", [this] { applyRangeChoice(RangeChoice::SplitAtEdges); });
    synth::ui::addDestructiveItem(menu, "Delete", [this] { applyRangeChoice(RangeChoice::Delete); });
    synth::ui::addDestructiveItem(menu, "Delete and close gap",
                                  [this] { applyRangeChoice(RangeChoice::DeleteCloseGap); });
    juce::PopupMenu::Item makeSection("Make section");
    makeSection.setAction([this] { applyRangeChoice(RangeChoice::MakeSection); });
    makeSection.shortcutKeyDescription = shortcutHintFor(shortcuts_, "timelineMakeSection", sectionKey());
    menu.addItem(makeSection);
    addRenderToAudioItem(menu, renderSpansForRange());
    synth::ui::asksynthy::appendItem(menu, synth::selectionctx::Kind::bars, {}); // the range is the selection already
    return menu;
}

// Protected virtual for the display-less-runner reason spelled out on showClipContextMenu: a real
// menu must never be reached from a test. Every outcome is driven through applyRangeChoice.
void TimelineClipLaneArea::showRangeContextMenu(juce::Point<int> localPos) {
    juce::ignoreUnused(localPos);
    auto menu = buildRangeContextMenu();
    if (menu.getNumItems() == 0)
        return;
    menu.showMenuAsync(synth::ui::contextMenuOptionsAtPointer());
}

} // namespace synth::ui
