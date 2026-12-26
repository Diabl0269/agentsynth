// TimelinePanelViewFit.cpp
//
// What "zoom to fit" fits in the timeline (the whole song, the selected clips or the Range tool's span, the loop) and
// how the panel takes a new view: the host handed to TimelineViewFit. TimelinePanelComponent is declared in
// TimelinePanelComponent.h.

#include "TimelinePanelComponent.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include "UI/Timeline/TimelineSectionStrip/TimelineSectionStrip.h"
#include "UI/Timeline/TimelineViewFit.h"
#include "UI/Timeline/TimelineZoomDepth.h"

namespace synth::ui {

namespace {
// Earliest start and latest end of `clips` (every clip when `only` is empty); none when there is no such clip.
std::optional<BeatSpan> spanOfClips(const synth::TimelineDoc& doc, const std::vector<synth::ClipId>& only,
                                    bool fromSongStart) {
    std::optional<BeatSpan> span;
    for (const auto& row : everyClipRowOf(doc))
        for (const auto& clip : *row.clips) {
            if (only.empty() && row.ref.isLane())
                continue; // the song is what the tracks hold; a take lane's clip counts when it is asked for
            if (!only.empty() && std::find(only.begin(), only.end(), clip.id) == only.end())
                continue;
            const double end = clip.startBeat + clip.lengthBeats;
            span = span ? BeatSpan{std::min(span->first, clip.startBeat), std::max(span->second, end)}
                        : BeatSpan{clip.startBeat, end};
        }
    if (span && fromSongStart)
        span->first = 0.0;
    return span;
}
} // namespace

TimelineViewFit& TimelinePanelComponent::viewFit() {
    if (viewFit_ != nullptr)
        return *viewFit_;
    TimelineViewFit::Host host;
    host.viewState = [this]() -> TimelineViewState& { return viewState_; };
    host.widthPx = [this] { return (double)ruler_.getWidth(); };
    host.span = [this](ViewFitKind kind) -> std::optional<BeatSpan> {
        switch (kind) {
        case ViewFitKind::Song:
            return doc_ != nullptr ? spanOfClips(*doc_, {}, true) : std::nullopt;
        case ViewFitKind::Selection: {
            if (doc_ == nullptr)
                return std::nullopt;
            if (const auto selected = clipSelection_.getSelected(); !selected.empty())
                return spanOfClips(*doc_, selected, false);
            if (const auto range = clipLaneArea_.getRangeSpan())
                return BeatSpan{range->startBeat, range->endBeat};
            return std::nullopt;
        }
        case ViewFitKind::Loop:
            if (transport_ == nullptr)
                return std::nullopt;
            return BeatSpan{transport_->getPositionSnapshot().loopStartPpq,
                            transport_->getPositionSnapshot().loopEndPpq};
        case ViewFitKind::Previous:
            break;
        }
        return std::nullopt;
    };
    // The zoom ceiling follows the tempo at the beat being fitted, as zoomHorizontalAroundX reads it.
    host.refreshCeiling = [this](double beat) {
        synth::ConstantTempoMap tempo;
        if (transport_ != nullptr) {
            const double bpm = transport_->getTempoMap().bpmAtBeat(beat);
            if (const auto snap = transport_->getPositionSnapshot(); snap.sampleRate > 0.0)
                tempo = {bpm, snap.sampleRate};
        }
        viewState_.maxPixelsPerBeat = timelineMaxPixelsPerBeat(tempo, beat);
    };
    // A fit takes the view away from the playhead by hand, so follow stops (as a manual scroll does).
    host.viewChanged = [this] {
        if (follow_.enabled)
            setFollowPlayheadEnabled(false);
        ruler_.repaint();
        sectionStrip_->repaint();
        tempoLane_->viewChanged();
        repaint();
    };
    host.say = [this](const juce::String& text) {
        if (onShowMessage)
            onShowMessage(text);
    };
    viewFit_ = std::make_unique<TimelineViewFit>(*this, std::move(host));
    return *viewFit_;
}

} // namespace synth::ui
