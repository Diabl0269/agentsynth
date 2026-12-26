#include "TimelineClipLaneInternal.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"

#include "UI/Timeline/TimelineClipLaneArea/ClipRenderDrop.h"

#include <algorithm>
#include <cmath>

// The rows of the clip lane: which there are, where they lie, and which clip is under a point. A take
// lane that is open is a row like a track's own.
namespace synth::ui {

std::vector<ClipRowView> clipRowsOf(const synth::TimelineDoc& doc, const TimelineRowLayout& layout) {
    std::vector<ClipRowView> rows;
    rows.reserve(layout.rows().size());
    for (const auto& ref : layout.rows())
        if (auto row = clipRowAt(doc, ref))
            rows.push_back(*row);
    return rows;
}

std::vector<ClipRowView> everyClipRowOf(const synth::TimelineDoc& doc) {
    std::vector<ClipRowView> rows;
    const auto& tracks = doc.getTracks();
    for (int i = 0; i < (int)tracks.size(); ++i)
        for (int lane = -1; lane < (int)tracks[(size_t)i].takeLanes.size(); ++lane)
            rows.push_back(*clipRowAt(doc, {i, lane}));
    return rows;
}

std::optional<ClipRowView> clipRowAt(const synth::TimelineDoc& doc, RowRef ref) {
    static const std::vector<synth::Clip> none;
    const auto& tracks = doc.getTracks();
    if (!juce::isPositiveAndBelow(ref.track, (int)tracks.size()))
        return std::nullopt;
    const auto& track = tracks[(size_t)ref.track];
    if (!ref.isLane())
        return ClipRowView{ref, &track, nullptr, &track.clips};
    const int laneCount = (int)track.takeLanes.size();
    if (ref.lane > laneCount)
        return std::nullopt;
    const auto* lane = ref.lane < laneCount ? &track.takeLanes[(size_t)ref.lane] : nullptr;
    return ClipRowView{ref, &track, lane, lane != nullptr ? &lane->clips : &none};
}

RowRef rowRefOf(const synth::TimelineDoc& doc, synth::ClipRow row) {
    const auto& tracks = doc.getTracks();
    for (int i = 0; i < (int)tracks.size(); ++i) {
        if (tracks[(size_t)i].id != row.track)
            continue;
        if (!row.isLane())
            return {i};
        const auto& lanes = tracks[(size_t)i].takeLanes;
        if (row.isNewLane())
            return {i, (int)lanes.size()};
        for (int lane = 0; lane < (int)lanes.size(); ++lane)
            if (lanes[(size_t)lane].id == row.lane)
                return {i, lane};
    }
    return {};
}

void settleRows(synth::TimelineDoc& doc, std::vector<synth::ClipRow>& rows) {
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (!rows[i].isNewLane())
            continue;
        const auto promised = rows[i];
        const auto real = doc.settleRow(promised);
        std::replace(rows.begin() + (std::ptrdiff_t)i, rows.end(), promised, real);
        if (real == promised)
            return; // no room for another lane
    }
}

RowRef steppedRow(const TimelineRowLayout& layout, RowRef from, int step) {
    const int at = layout.indexOfRow(from);
    const int to = at + step;
    return at >= 0 && juce::isPositiveAndBelow(to, (int)layout.rows().size()) ? layout.rows()[(size_t)to] : from;
}

std::vector<ClipRowView> TimelineClipLaneArea::clipRows(const TimelineRowLayout& layout) const {
    return doc_ != nullptr ? clipRowsOf(*doc_, layout) : std::vector<ClipRowView>{};
}

// A track's own height (Track::heightScale, or the drag preview) rides on top of the shared zoom, so
// it enters the one layout as that track's row-height override. A fixed override (the Unassigned
// section row) wins: that row is not a clip row to resize.
TimelineRowLayout TimelineClipLaneArea::getRowLayout() const {
    if (doc_ == nullptr)
        return TimelineRowLayout(0, getRowHeight(), trackExtraHeights_, trackRowHeightOverrides_);
    const auto& tracks = doc_->getTracks();
    const int rowHeight = getRowHeight();
    std::vector<int> overrides(tracks.size(), 0);
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (i < trackRowHeightOverrides_.size() && trackRowHeightOverrides_[i] != 0) {
            overrides[i] = trackRowHeightOverrides_[i];
            continue;
        }
        const double scale = tracks[i].id == heightPreviewTrack_ ? heightPreviewScale_ : tracks[i].heightScale;
        if (scale != 1.0)
            overrides[i] = std::max(8, (int)std::llround((double)rowHeight * scale));
    }
    std::vector<int> extras = trackExtraHeights_;
    auto lanes = takeLaneHeights_;
    for (size_t i = 0; i < tracks.size() && i < trackFoldFactors_.size(); ++i) {
        const float factor = trackFoldFactors_[i]; // a folder opening or closing over this member
        if (factor >= 1.0f)
            continue;
        const int base = overrides[i] > 0 ? overrides[i] : rowHeight;
        overrides[i] = factor <= 0.0f ? -1 : std::max(1, (int)std::lround((double)base * (double)factor));
        if (i < extras.size())
            extras[i] = (int)std::lround((double)extras[i] * (double)std::max(0.0f, factor));
        if (i < lanes.size())
            for (auto& slot : lanes[i])
                slot = slot.scaledBy(std::max(0.0f, factor));
    }
    return TimelineRowLayout((int)tracks.size(), rowHeight, extras, overrides, lanes);
}

void TimelineClipLaneArea::setTrackHeightPreview(synth::TrackId track, double scale) {
    heightPreviewTrack_ = track;
    heightPreviewScale_ = std::clamp(scale, synth::Track::kMinHeightScale, synth::Track::kMaxHeightScale);
    repaint();
}

void TimelineClipLaneArea::clearTrackHeightPreview() {
    heightPreviewTrack_ = {};
    repaint();
}

void TimelineClipLaneArea::setTrackExtraHeights(std::vector<int> extraHeights) {
    if (extraHeights == trackExtraHeights_)
        return;
    trackExtraHeights_ = std::move(extraHeights);
    repaint();
}

void TimelineClipLaneArea::setTakeLaneHeights(std::vector<std::vector<LaneSlot>> heights) {
    if (heights == takeLaneHeights_)
        return;
    takeLaneHeights_ = std::move(heights);
    repaint();
}

void TimelineClipLaneArea::setTrackFoldFactors(std::vector<float> factors) {
    if (factors == trackFoldFactors_)
        return;
    trackFoldFactors_ = std::move(factors);
    repaint();
}

void TimelineClipLaneArea::setTrackRowHeightOverrides(std::vector<int> rowHeights) {
    if (rowHeights == trackRowHeightOverrides_)
        return;
    trackRowHeightOverrides_ = std::move(rowHeights);
    repaint();
}

// The automation lane editors sit over the extra areas, and the Automation track's section row
// holds no clips: neither is this component's to answer. Returning false lets a click there reach
// whatever is on top (an editor) or the panel behind it, instead of starting a marquee or a draw.
bool TimelineClipLaneArea::hitTest(int x, int y) {
    if (!juce::Component::hitTest(x, y))
        return false;
    if (doc_ == nullptr)
        return true;
    const auto hit = getRowLayout().hitAtY(y + (int)std::llround(viewState_.trackScrollY));
    if (hit.trackIndex < 0)
        return true; // below the last track: empty lane space stays clickable (deselect, marquee)
    if (hit.lane >= 0)
        return true;
    if (!hit.inClipRow)
        return false;
    const auto kind = doc_->getTracks()[(size_t)hit.trackIndex].kind;
    return kind != synth::TrackKind::Automation && kind != synth::TrackKind::Folder;
}

std::optional<ClipRowView> TimelineClipLaneArea::rowAt(juce::Point<int> pos) const {
    if (doc_ == nullptr || pos.y < 0)
        return std::nullopt;
    // Same vertical-scroll offset rowBounds() subtracts: a hit test and a painted row must never
    // disagree about which row a y lands in. Automation lanes and the space below the last row hold no clips.
    const auto ref = getRowLayout().hitAtY(pos.y + (int)std::llround(viewState_.trackScrollY)).row();
    return ref.isValid() ? clipRowAt(*doc_, ref) : std::nullopt;
}

juce::Rectangle<int> TimelineClipLaneArea::rowBounds(const TimelineRowLayout& layout, RowRef row) const {
    return {0, layout.rowTop(row) - (int)std::llround(viewState_.trackScrollY), getWidth(), layout.rowHeight(row)};
}

juce::Rectangle<int> TimelineClipLaneArea::computeClipRect(const TimelineViewState& viewState,
                                                           const TimelineRowLayout& layout, RowRef row,
                                                           double startBeat, double lengthBeats) {
    const double x0 = viewState.beatToX(startBeat);
    const double x1 = viewState.beatToX(startBeat + lengthBeats);
    // Far off screen at full zoom a beat maps past what an int (and the sum of two) holds.
    constexpr double kFarPx = 1 << 29;
    const int left = (int)TimelineViewState::pixelOf(juce::jlimit(-kFarPx, kFarPx, x0));
    const int right = (int)TimelineViewState::pixelOf(juce::jlimit(-kFarPx, kFarPx, x1));
    return {left, layout.rowTop(row) - (int)std::llround(viewState.trackScrollY), std::max(right - left, 1),
            layout.rowHeight(row)};
}

juce::Rectangle<int> TimelineClipLaneArea::computeClipRect(const TimelineViewState& viewState, int trackIndex,
                                                           double startBeat, double lengthBeats, int rowHeight) {
    return computeClipRect(viewState, TimelineRowLayout(trackIndex + 1, rowHeight), trackIndex, startBeat, lengthBeats);
}

juce::Rectangle<int> TimelineClipLaneArea::getClipRect(synth::ClipId id) const {
    for (const auto& [clip, rect] : collectClipRects())
        if (clip == id)
            return rect;
    return {};
}

std::vector<std::pair<synth::ClipId, juce::Rectangle<int>>> TimelineClipLaneArea::collectClipRects() const {
    std::vector<std::pair<synth::ClipId, juce::Rectangle<int>>> rects;
    const auto layout = getRowLayout();
    for (const auto& row : clipRows(layout))
        for (const auto& clip : *row.clips)
            rects.emplace_back(clip.id, computeClipRect(viewState_, layout, row.ref, clip.startBeat, clip.lengthBeats));
    return rects;
}

std::optional<TimelineClipLaneArea::ClipHit> TimelineClipLaneArea::hitTestClip(juce::Point<int> pos) const {
    for (const auto& [id, rect] : collectClipRects()) {
        if (!rect.contains(pos))
            continue;
        ClipHit hit{id, rect, ClipHit::Zone::Body};
        if (pos.x <= rect.getX() + detail::kResizeEdgeZonePx)
            hit.zone = ClipHit::Zone::LeftEdge;
        else if (pos.x >= rect.getRight() - detail::kResizeEdgeZonePx)
            hit.zone = ClipHit::Zone::RightEdge;
        return hit;
    }
    return std::nullopt;
}

// Except while a plain (non-copy) move drag is previewing a drop on another row, in which case the
// whole dragged set previews one row step down/up. A copy-drag deliberately does NOT move the
// original: its destination is drawn as a separate ghost (see paintDragGhosts).
RowRef TimelineClipLaneArea::effectiveRowFor(synth::ClipId id, RowRef row, const TimelineRowLayout& layout) const {
    // Same copyDrag_ guard as effectiveGeometryFor, and it must stay the same: see there.
    if (dragMode_ != DragMode::Move || copyDrag_ || previewRowDelta_ == 0 || renderDrop_->active())
        return row;
    for (const auto& origin : dragClips_)
        if (origin.id == id)
            return steppedRow(layout, row, previewRowDelta_);
    return row;
}

} // namespace synth::ui
