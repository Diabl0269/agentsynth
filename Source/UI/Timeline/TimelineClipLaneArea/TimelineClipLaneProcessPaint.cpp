// TimelineClipLaneProcessPaint.cpp -- ClipProcess: an audio clip's waveform and its too-loud mark, the old picture
// fading into the new one while its audio or gain changes (see TimelineClipLaneProcess.h).

#include "ClipFadeGainHandles.h"
#include "ClipLoudMark.h"
#include "TimelineClipLaneArea.h"
#include "TimelineClipLaneInternal.h"
#include "TimelineClipLaneProcess.h"
#include "Transport/TransportService.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include "WaveformDraw.h"
#include "WaveformTime.h"
#include <algorithm>

namespace synth::ui {

using namespace detail;

std::optional<synth::Clip> ClipProcess::lookFadingOut(const synth::Clip& drawn, double playRate,
                                                      double& oldRate) const {
    const auto* from = morph_.from(drawn.id);
    // A pitch-only change leaves the picture as it is: only the tag fades (paintPitchTag).
    if (from == nullptr || (from->assetRef == drawn.assetRef && from->sourceStartSeconds == drawn.sourceStartSeconds &&
                            from->gainDb == drawn.gainDb && from->playRate == playRate))
        return std::nullopt;
    synth::Clip before = drawn;
    before.assetRef = from->assetRef;
    before.sourceStartSeconds = from->sourceStartSeconds;
    before.gainDb = from->gainDb;
    oldRate = from->playRate;
    return before;
}

void ClipProcess::paintWaveform(juce::Graphics& g, const synth::Clip& clip, const synth::Track& track,
                                juce::Rectangle<int> rect, juce::Rectangle<int> restingRect, juce::Colour onLane) {
    double playRate = 1.0;
    const auto drawn = drawnWindow(clip, rect, restingRect, playRate);
    const auto paintLook = [&](const synth::Clip& look, double rate) {
        juce::Graphics::ScopedSaveState state(g); // the waveform is as tall as the clip's gain makes it
        lane_.handles_->applyWaveformGain(g, look, rect);
        lane_.paintWaveform(g, lane_.handles_->asPlayed(look, clip, track, rect), rect, onLane, nullptr, rate);
    };
    synth::Clip noted = drawn;
    if (lane_.dragMode_ == TimelineClipLaneArea::DragMode::Move)
        noted.startBeat = clip.startBeat; // a drag is not yet a change of where the clip starts
    morph_.notePainted(noted, lane_.handles_->valuesFor(clip).gainDb, playRate);
    double oldRate = 1.0;
    const auto before = lookFadingOut(drawn, playRate, oldRate);
    if (!before) {
        paintLook(drawn, playRate);
        return;
    }
    const float old = juce::jlimit(0.0f, 1.0f, morph_.oldAmount());
    g.beginTransparencyLayer(1.0f - old);
    paintLook(drawn, playRate);
    g.endTransparencyLayer();
    g.beginTransparencyLayer(old);
    paintLook(*before, oldRate);
    g.endTransparencyLayer();
}

void ClipProcess::paintLoudEdge(juce::Graphics& g, const synth::Clip& clip, const synth::Track& track,
                                juce::Rectangle<int> rect, juce::Rectangle<int> restingRect, juce::Colour onLane,
                                const Outline& outline) {
    double playRate = 1.0, oldRate = 1.0;
    const auto drawn = drawnWindow(clip, rect, restingRect, playRate);
    const auto before = lookFadingOut(drawn, playRate, oldRate);
    const float old = before ? juce::jlimit(0.0f, 1.0f, morph_.oldAmount()) : 0.0f;
    const auto paintLook = [&](const synth::Clip& look, double rate, float alpha) {
        paintLoudEdgeOf(g, lane_.handles_->asPlayed(look, clip, track, rect), rect, onLane, outline, rate, alpha);
    };
    paintLook(drawn, playRate, 1.0f - old);
    if (before)
        paintLook(*before, oldRate, old);
}

WaveformTime ClipProcess::waveformTime(const synth::Clip& clip, double playRate, double& sampleRate) const {
    double bpm = kFallbackBpm;
    if (lane_.transport_ != nullptr) {
        const auto snap = lane_.transport_->getDisplaySnapshot();
        if (snap.bpm > 0.0)
            bpm = snap.bpm;
        if (snap.sampleRate > 0.0)
            sampleRate = snap.sampleRate;
        // Under a tempo change the clip spans its own time, not the playhead's tempo.
        const auto& tempo = lane_.transport_->getTempoMap();
        if (tempo.hasTempoChanges())
            bpm = tempo.averageBpm(clip.startBeat, clip.startBeat + clip.lengthBeats);
    }
    // A warped clip's beat is its own source tempo's beat, whatever the song tempo is.
    if (clip.sourceBpm > 0.0)
        bpm = clip.sourceBpm;
    // A clip drawn while its stretch is previewed reads its old part of the file into the new span.
    return {clip, lane_.songTempo(), bpm / playRate, playRate};
}

std::vector<std::pair<float, float>> ClipProcess::peakColumns(const synth::Clip& look,
                                                              const synth::PeaksFile::Data& data,
                                                              const WaveformTime& time, double sampleRate, int width,
                                                              int first, int count) const {
    if (width <= 0 || count <= 0)
        return {};
    if (time.bends()) {
        const double fileRate = data.sampleRate > 0.0 ? data.sampleRate : sampleRate;
        if (data.bucketSize <= 0 || !(fileRate > 0.0))
            return {};
        std::vector<double> edges((std::size_t)count + 1);
        for (std::size_t i = 0; i < edges.size(); ++i)
            edges[i] =
                time.fileSecondsAt((double)(first + (int)i) / (double)width) * fileRate / (double)data.bucketSize;
        return synth::PeaksFile::columnsBetween(data.buckets, data.numChannels, edges);
    }
    const auto range =
        TimelineClipLaneArea::bucketRangeForClip(data, look.lengthBeats, look.sourceStartSeconds, time.bpm, sampleRate);
    return synth::PeaksFile::smoothToColumns(data.buckets, data.numChannels, range.firstBucket, range.bucketCount,
                                             width, first, count);
}

void ClipProcess::paintOverLevelTint(juce::Graphics& g, const synth::Clip& look, juce::Rectangle<int> rect,
                                     juce::Colour onLane, const synth::PeaksFile::Data& data, const WaveformTime& time,
                                     double sampleRate, const WaveformInk& ink) {
    const auto level = ClipLevelAlong::of(look);
    juce::Path area;
    auto bounds = rect.reduced(1);
    if (rect.getWidth() <= kMinWidthForWaveform) {
        bounds = rect.reduced(0, 1); // the summary bar fills the clip's width
        constexpr int kColumns = 32;
        area = overLevelBarArea(bounds, peakColumns(look, data, time, sampleRate, kColumns, 0, kColumns), ink.level,
                                level);
    } else {
        const auto visible = paintableRect(bounds, g.getClipBounds());
        area = overLevelArea(bounds, visible.getX(), visible.getRight(), ink.level, level);
    }
    if (area.isEmpty())
        return;
    const auto red = overLevelInkFor(synth::theme::themeOf(lane_).colors.error, onLane, ink.outline);
    const juce::FillType tint(overLevelTint(bounds, red, ink.level));
    juce::Graphics::ScopedSaveState state(g);
    if (g.reduceClipRegion(area))
        lane_.drawWaveformShape(g, look, rect, data, time, sampleRate, {red, red, red, ink.level, &tint});
}

void ClipProcess::paintLoudEdgeOf(juce::Graphics& g, const synth::Clip& look, juce::Rectangle<int> rect,
                                  juce::Colour onLane, const Outline& outline, double playRate, float alpha) {
    const auto* data = look.gainDb > 0.0 && alpha > 0.0f ? lane_.findPeaksData(look.assetRef) : nullptr;
    const auto bounds = rect.reduced(1);
    if (data == nullptr || bounds.isEmpty() || !WaveformLevel::of(look.gainDb, data->loudest).goesOver())
        return;
    double sampleRate = kFallbackSampleRate;
    const auto time = waveformTime(look, playRate, sampleRate);
    // A little past what is painted: a hot column out there lights the edge in here.
    const auto visible = paintableRect(bounds, g.getClipBounds()).expanded(kLoudEdgeReach, 0).getIntersection(bounds);
    const int first = visible.getX() - bounds.getX();
    const auto strengths =
        loudEdgeStrengths(peakColumns(look, *data, time, sampleRate, bounds.getWidth(), first, visible.getWidth()),
                          first, bounds.getWidth(), ClipLevelAlong::of(look));
    const auto red = overLevelInkFor(synth::theme::themeOf(lane_).colors.error, onLane, waveformInkFor(onLane).outline);
    synth::ui::paintLoudEdge(g, outline.body, outline.corner, outline.lineWidth, visible.getX(), strengths,
                             red.withMultipliedAlpha(alpha));
}

} // namespace synth::ui
