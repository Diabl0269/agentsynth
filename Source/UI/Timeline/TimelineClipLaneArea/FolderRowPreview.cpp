// FolderRowPreview.cpp: the folder row's preview of its members (FolderRowPreview.h). The row stays 32 px whatever
// the folder holds: one lane per member, split evenly with a 1 px gap, so up to kFolderPreviewMaxLanes members each
// keep a lane of at least 3 px (a line that still shows its colour). Past the cap the first members keep their lanes
// and the last lane carries all the rest, each clip still in its own track's colour, with "+N" pinned at the row's
// visible left edge so the count reads whatever part of the song is in view.
#include "UI/Timeline/TimelineClipLaneArea/FolderRowPreview.h"

#include "Timeline/TrackFolders.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {

constexpr int kPad = 2; // above the first lane and below the last
constexpr int kGap = 1; // between lanes
constexpr float kSpanAlpha = 0.22f;
constexpr float kSpanAlphaMuted = 0.1f;
constexpr float kContentAlphaMuted = 0.3f;
constexpr int kMinWidthForContent = 4; // narrower spans show the span alone

// A member that is itself a folder brings its own members (and theirs), so a nested folder reads in its parent's lane.
void appendWithDescendants(const TimelineDoc& doc, TrackId id, std::vector<TrackId>& out) {
    out.push_back(id);
    const auto* track = doc.getTrack(id);
    if (track == nullptr || track->kind != TrackKind::Folder)
        return;
    for (const auto member : membersOf(doc, id))
        if (std::find(out.begin(), out.end(), member) == out.end()) // a cycle in a damaged file stops here
            appendWithDescendants(doc, member, out);
}

int indexOf(const TimelineDoc& doc, TrackId id) {
    const auto& tracks = doc.getTracks();
    for (int i = 0; i < (int)tracks.size(); ++i)
        if (tracks[(size_t)i].id == id)
            return i;
    return -1;
}

void paintNotes(juce::Graphics& g, const Clip& clip, juce::Rectangle<int> lane, juce::Range<int> span,
                const FolderPreviewSource& source) {
    if (clip.notes.empty())
        return;
    int low = 127, high = 0;
    for (const auto& note : clip.notes) {
        low = std::min(low, note.pitch);
        high = std::max(high, note.pitch);
    }
    const float rows = (float)std::max(1, high - low);
    const float tickHeight = (float)std::min(2, lane.getHeight());
    for (const auto& note : clip.notes) {
        if (note.muted)
            continue;
        const auto x = source.xSpan(clip.startBeat + note.startBeat, note.lengthBeats).getIntersectionWith(span);
        if (x.isEmpty())
            continue;
        // The clip's own pitch range fills the lane, so a bass line and a hi-hat both show their shape.
        const float y = high == low ? (float)lane.getCentreY() - tickHeight * 0.5f
                                    : (float)lane.getY() +
                                          (float)(high - note.pitch) / rows * ((float)lane.getHeight() - tickHeight);
        g.fillRect((float)x.getStart(), y, (float)std::max(2, x.getLength()), tickHeight);
    }
}

void paintLane(juce::Graphics& g, const TimelineDoc& doc, const FolderPreviewLane& lane,
               const FolderPreviewSource& source) {
    const auto clipBounds = g.getClipBounds();
    for (const auto id : lane.tracks) {
        const auto* track = doc.getTrack(id);
        if (track == nullptr || track->kind == TrackKind::Folder)
            continue;
        const int index = indexOf(doc, id);
        for (const auto& clip : track->clips) {
            const auto span = source.xSpan(clip.startBeat, clip.lengthBeats);
            const juce::Rectangle<int> spanRect(span.getStart(), lane.bounds.getY(), span.getLength(),
                                                lane.bounds.getHeight());
            if (spanRect.isEmpty() || !spanRect.intersects(clipBounds))
                continue;
            const auto drawn = source.clipColour(*track, index, clip);
            const float muted = mutedAmountOf(drawn);
            const auto colour = drawn.withAlpha(1.0f);
            g.setColour(colour.withAlpha(kSpanAlpha + (kSpanAlphaMuted - kSpanAlpha) * muted));
            g.fillRect(spanRect);
            if (span.getLength() < kMinWidthForContent)
                continue;
            const auto ink = colour.withAlpha(1.0f + (kContentAlphaMuted - 1.0f) * muted);
            g.setColour(ink);
            if (clip.assetRef.isNotEmpty()) {
                if (source.waveform)
                    source.waveform(g, clip, spanRect, ink);
            } else {
                paintNotes(g, clip, lane.bounds, span, source);
            }
        }
    }
}

void paintOverflowLabel(juce::Graphics& g, const FolderPreviewLayout& layout, juce::Rectangle<int> row,
                        const FolderPreviewSource& source) {
    if (layout.overflow <= 0)
        return;
    const juce::String text = "+" + juce::String(layout.overflow);
    const juce::Font font(juce::FontOptions(10.0f));
    const int width = juce::GlyphArrangement::getStringWidthInt(font, text) + 8;
    const auto visible = row.getIntersection(g.getClipBounds());
    const juce::Rectangle<int> pill(std::max(row.getX(), visible.getX()) + 4, row.getBottom() - 15, width, 13);
    g.setColour(source.labelFill);
    g.fillRoundedRectangle(pill.toFloat(), 6.5f);
    g.setColour(source.labelInk);
    g.setFont(font);
    g.drawText(text, pill, juce::Justification::centred, false);
}

} // namespace

float mutedAmountOf(juce::Colour drawn) noexcept {
    const float alpha = drawn.getFloatAlpha();
    return juce::jlimit(0.0f, 1.0f, (1.0f - alpha) / (1.0f - kMutedTrackAlpha));
}

FolderPreviewLayout layoutFolderPreview(const TimelineDoc& doc, TrackId folder, juce::Rectangle<int> row) {
    FolderPreviewLayout out;
    const auto members = membersOf(doc, folder);
    if (members.empty())
        return out;
    const int lanes = std::min((int)members.size(), kFolderPreviewMaxLanes);
    out.overflow = (int)members.size() > kFolderPreviewMaxLanes ? (int)members.size() - (lanes - 1) : 0;
    const int inner = std::max(lanes, row.getHeight() - 2 * kPad);
    const int gap = inner >= lanes * 3 + (lanes - 1) * kGap ? kGap : 0;
    const float laneHeight = (float)(inner - (lanes - 1) * gap) / (float)lanes;
    for (int i = 0; i < lanes; ++i) {
        const int top = row.getY() + kPad + (int)std::lround((float)i * (laneHeight + (float)gap));
        const int bottom = row.getY() + kPad + (int)std::lround((float)i * (laneHeight + (float)gap) + laneHeight);
        FolderPreviewLane lane;
        lane.bounds = {row.getX(), top, row.getWidth(), std::max(1, bottom - top)};
        const bool last = i == lanes - 1;
        const size_t end = last ? members.size() : (size_t)i + 1;
        for (size_t m = (size_t)i; m < end; ++m)
            appendWithDescendants(doc, members[m], lane.tracks);
        out.lanes.push_back(std::move(lane));
    }
    return out;
}

void paintFolderRowPreview(juce::Graphics& g, const TimelineDoc& doc, int folderIndex, juce::Rectangle<int> row,
                           const FolderPreviewSource& source) {
    const auto& tracks = doc.getTracks();
    if (folderIndex < 0 || folderIndex >= (int)tracks.size() || !source.xSpan || !source.clipColour)
        return;
    const auto layout = layoutFolderPreview(doc, tracks[(size_t)folderIndex].id, row);
    for (const auto& lane : layout.lanes)
        paintLane(g, doc, lane, source);
    paintOverflowLabel(g, layout, row, source);
}

} // namespace synth::ui
