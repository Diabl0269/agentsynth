// TimelineClipLaneSizing.cpp
//
// Clip edge sizing during a drag: which sizing mode the drag uses (the Sizing field's, or Stretch while Option is
// held), the preview of the dragged clip and of its linked copies, and the readout drawn on the clip. The preview
// is synth::clipEdgeResult, the same function TimelineDoc::resizeClipEdge commits with. TimelineClipLaneArea is
// declared in TimelineClipLaneArea.h; sibling TimelineClipLane*.cpp files in this directory hold the rest.

#include "ClipRenderDrop.h"
#include "TimelineClipLaneArea.h"
#include "TimelineClipLaneInternal.h"
#include "UI/Timeline/EdgeAutoScroll.h"
#include "UI/Timeline/SectionCapMessages.h"
#include "UI/Timeline/SectionLimitHint.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kReadoutFontHeight = 11.0f;
constexpr int kReadoutPaddingPx = 4;
} // namespace

synth::ClipSizingMode TimelineClipLaneArea::dragSizingMode() const noexcept {
    return stretchOnce_ ? synth::ClipSizingMode::Stretch : clipSizingMode_;
}

// The dragged clip itself, and every clip linked to it: a linked group shares notes and length, so the drop changes
// them all alike. The one exception is a left-edge Trim, which takes the dragged clip out of its group and leaves
// the others untouched (see TimelineDoc::resizeClipEdge).
std::optional<synth::ClipEdgeResult> TimelineClipLaneArea::resizePreviewFor(const synth::Clip& clip) const {
    const bool left = dragMode_ == DragMode::ResizeLeft;
    if ((!left && dragMode_ != DragMode::ResizeRight) || doc_ == nullptr)
        return std::nullopt;
    const auto* active = doc_->getClip(activeClip_);
    if (active == nullptr)
        return std::nullopt;
    const auto edge = left ? synth::ClipEdge::Left : synth::ClipEdge::Right;
    auto result = synth::clipEdgeResult(*active, edge, dragSizingMode(), left ? previewStart_ : active->startBeat,
                                        previewLength_, &detail::songTempo(transport_));
    if (clip.id == active->id)
        return result;

    const bool leavesGroup = left && dragSizingMode() == synth::ClipSizingMode::Trim;
    if (clip.linkGroup == 0 || clip.linkGroup != active->linkGroup || leavesGroup)
        return std::nullopt;
    result.startBeat = clip.startBeat; // a copy keeps its own place; only the shared content follows
    return result;
}

// An audio clip's stretch is a rendered copy of its audio, which only the owner can import into the project; without a
// listener the drop falls through to the plain trim below it in mouseUp.
std::optional<std::pair<double, double>> TimelineClipLaneArea::audioStretchDrop() const {
    const bool resizing = dragMode_ == DragMode::ResizeLeft || dragMode_ == DragMode::ResizeRight;
    if (!resizing || dragSizingMode() != synth::ClipSizingMode::Stretch || !onAudioClipStretchRequested ||
        doc_ == nullptr)
        return std::nullopt;
    const auto* clip = doc_->getClip(activeClip_);
    if (clip == nullptr || clip->assetRef.isEmpty() || std::abs(previewLength_ - resizeOriginalLength_) <= 1e-9)
        return std::nullopt;
    const double start = dragMode_ == DragMode::ResizeLeft ? previewStart_ : resizeOriginalStart_;
    return std::make_pair(start, previewLength_);
}

// Only Stretch says anything: the new length as a share of the original audio's, so a clip stretched before reads
// its total stretch, not a restart at 100%.
juce::String TimelineClipLaneArea::sizingReadout() const {
    if (!isDragInProgress() || dragMode_ == DragMode::Move || dragSizingMode() != synth::ClipSizingMode::Stretch ||
        doc_ == nullptr)
        return {};
    const auto* clip = doc_->getClip(activeClip_);
    if (clip == nullptr || resizeOriginalLength_ <= 0.0)
        return {};
    // The document is untouched mid-drag, so the clip still has the length the drag started from.
    const double start = dragMode_ == DragMode::ResizeLeft ? previewStart_ : resizeOriginalStart_;
    const double share = synth::stretchShareOfOriginal(*clip, start, previewLength_, songTempo());
    return juce::String(juce::roundToInt(share * 100.0)) + "%";
}

// A small dark pill at the clip's top right. Fixed black and white rather than theme tokens, like the clip's own
// label: it sits on the clip's arbitrary track hue, whatever the app theme. Dropped when the clip is too narrow.
void TimelineClipLaneArea::paintSizingReadout(juce::Graphics& g, juce::Rectangle<int> clipRect) const {
    const auto text = sizingReadout();
    if (text.isEmpty())
        return;
    const juce::Font font{juce::FontOptions(kReadoutFontHeight)};
    const int width = (int)std::ceil(juce::GlyphArrangement::getStringWidth(font, text)) + 2 * kReadoutPaddingPx;
    const int height = (int)kReadoutFontHeight + 4;
    if (width + 4 > clipRect.getWidth() || height + 4 > clipRect.getHeight())
        return;
    const auto pill = juce::Rectangle<int>(clipRect.getRight() - width - 2, clipRect.getY() + 2, width, height);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.fillRoundedRectangle(pill.toFloat(), 3.0f);
    g.setColour(juce::Colours::white);
    g.setFont(font);
    g.drawText(text, pill, juce::Justification::centred, false);
}

const SectionLimitHint& TimelineClipLaneArea::getLimitHint() const noexcept { return *limitHint_; }

// The same tests the release applies: an edge drag held at its placement, a plain move whose drop
// capClipToPlacement would trim (an Option copy grows the section instead), or a draw the commit cuts.
void TimelineClipLaneArea::refreshLimitHint() {
    const auto cut = [this](double start, double end) { return doc_->capToPlacementEnd(start, end) < end - 1e-9; };
    const char* text = nullptr;
    if (doc_ == nullptr) {
    } else if (dragMode_ == DragMode::ResizeRight || dragMode_ == DragMode::ResizeLeft) {
        if (resizeHeldBySection_)
            text = kSectionLimitEdgeHint;
    } else if (dragMode_ == DragMode::Draw) {
        if (drawDragged_ && cut(drawAnchorBeat_, drawEndBeat_))
            text = kSectionLimitEdgeHint;
    } else if (dragMode_ == DragMode::Move && renderDrop_->active()) {
        text = renderDrop_->hint();
    } else if (dragMode_ == DragMode::Move && !dragClips_.empty() &&
               std::min_element(
                   dragClips_.begin(), dragClips_.end(),
                   [](const auto& a, const auto& b) {
                       return a.originalStart < b.originalStart;
                   })->originalStart +
                       viewState_.xToBeat((double)keepInsideSpan(lastDragPointer_.x, 0, getWidth())) - mouseDownBeat_ <
                   -1.0 / viewState_.pixelsPerBeat) {
        text = kTimelineStartLimitHint; // the drag asks for a start before bar 1; stepDragPreview() holds it there
    } else if (dragMode_ == DragMode::Move && !copyDrag_ &&
               (std::abs(previewDeltaBeats_) > 1e-9 || previewRowDelta_ != 0)) {
        for (const auto& origin : dragClips_) {
            const double start = origin.originalStart + previewDeltaBeats_;
            if (cut(start, start + origin.lengthBeats))
                text = kSectionLimitMoveHint;
        }
    }
    limitHint_->update(text, lastDragPointer_.toFloat());
}

} // namespace synth::ui
