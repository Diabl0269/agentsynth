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
// passes the doc the transport's tempo (secondsPerBeat) because the doc has none of its own: it is
// what lets an audio clip cut from the left keep playing the audio that was under it.

#include "TimelineClipLaneArea.h"
#include "TimelineClipLaneInternal.h"
#include "UI/Layout/ContextMenuPlacement.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/ClipSourceTime.h"
#include "Transport/TransportService.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/RangeWash.h"
#include "UI/Timeline/SectionColours.h"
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

// Every clip of the range's tracks, cut at both edges. The ids are taken first: a cut re-seats a track's clips.
void splitRangeEdges(synth::TimelineDoc& doc, const TimelineClipLaneArea::RangeSpan& span,
                     const synth::SongTempo& song) {
    std::vector<synth::ClipId> ids;
    for (const auto& track : doc.getTracks())
        if (std::find(span.tracks.begin(), span.tracks.end(), track.id) != span.tracks.end())
            for (const auto& clip : track.clips)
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
std::optional<std::pair<synth::TrackId, double>> TimelineClipLaneArea::rangePointAt(juce::Point<int> pos) const {
    if (doc_ == nullptr || doc_->getTracks().empty())
        return std::nullopt;
    const auto layout = getRowLayout();
    if (layout.trackRowHeight() <= 0)
        return std::nullopt;
    const int contentY = pos.y + (int)std::llround(viewState_.trackScrollY);
    // A y below the last row (index -1 from the layout) clamps onto the last row; one in a track's
    // sub-lane area counts as that track.
    const int lastRow = (int)doc_->getTracks().size() - 1;
    const int hitRow = layout.trackIndexAtY(contentY);
    const int row = contentY < 0 ? 0 : (hitRow < 0 ? lastRow : hitRow);
    const double beat = std::max(0.0, snappedBeatAt(viewState_.xToBeat((double)pos.x)));
    return std::make_pair(doc_->getTracks()[(std::size_t)row].id, beat);
}

juce::Rectangle<int> TimelineClipLaneArea::rangeRect() const {
    if (doc_ == nullptr || !range_.hasWidth())
        return {};
    const auto rows = range_.coveredRows(*doc_);
    if (!rows)
        return {};
    const auto layout = getRowLayout();
    const int top = rowBounds(layout, rows->first).getY();
    const int bottom = rowBounds(layout, rows->second).getBottom();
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
    return RangeSpan{std::move(tracks), range_.getStartBeat(), range_.getEndBeat()};
}

// Read from the transport at use time (a tempo change between two range edits must be honoured),
// with the same 120 bpm fallback the waveform painter uses when there is no transport at all.
double TimelineClipLaneArea::secondsPerBeat() const {
    double bpm = kFallbackBpm;
    if (transport_ != nullptr) {
        const double live = transport_->getPositionSnapshot().bpm;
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

void TimelineClipLaneArea::setRange(synth::TrackId anchorTrack, double anchorBeat, synth::TrackId extentTrack,
                                    double extentBeat) {
    const auto before = rangeRect();
    range_.begin(anchorTrack, std::max(0.0, anchorBeat));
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
        setRange(range_.getAnchorTrack(), range_.getAnchorBeat(), point->first, point->second);
    else
        setRange(point->first, point->second, point->first, point->second);
    dragMode_ = DragMode::Range;
}

// The (track, snapped beat) extent IS the repaint gate: pointer movement inside one snap cell and
// one row repaints nothing, and a change repaints only the union of the old and new rects.
void TimelineClipLaneArea::updateRangeGesture(juce::Point<int> pos) {
    const auto point = rangePointAt(pos);
    if (!point)
        return;
    if (point->first == range_.getExtentTrack() && std::abs(point->second - range_.getExtentBeat()) < 1e-9)
        return;
    const auto before = rangeRect();
    range_.extendTo(point->first, point->second);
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
// how a range is dismissed — so a zero-width range never outlives its own release.
void TimelineClipLaneArea::endRangeGesture() {
    dragMode_ = DragMode::None;
    if (!range_.hasWidth())
        clearRange();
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
    rangewash::paint(g, paintableRect(rect, g.getClipBounds()).toFloat(), synth::theme::themeOf(*this));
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
    const double spb = secondsPerBeat();
    const auto song = songTempo();
    const auto revisionBefore = doc_->getRevision();

    auto mutate = [this, &span, &song, choice, spb] {
        switch (choice) {
        case RangeChoice::SplitAtEdges:
            splitRangeEdges(*doc_, *span, song);
            break;
        case RangeChoice::Delete:
            doc_->deleteRange(span->tracks, span->startBeat, span->endBeat, false, spb);
            break;
        case RangeChoice::DeleteCloseGap:
            doc_->deleteRange(span->tracks, span->startBeat, span->endBeat, true, spb);
            break;
        case RangeChoice::MakeSection:
            doc_->makeSection(span->startBeat, span->endBeat, "Section " + juce::String(doc_->getSections().size() + 1),
                              sectionColourFor((int)doc_->getSections().size()), spb);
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
    menu.addItem("Delete", [this] { applyRangeChoice(RangeChoice::Delete); });
    menu.addItem("Delete and close gap", [this] { applyRangeChoice(RangeChoice::DeleteCloseGap); });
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
