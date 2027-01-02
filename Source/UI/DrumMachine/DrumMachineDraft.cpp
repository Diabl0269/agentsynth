// DrumMachineDraft: the free stretch of the bar the empty grid stands for, and the clip made there.

#include "DrumMachineDraft.h"

#include "Transport/TempoMap.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace synth::ui {

namespace {
constexpr double kDraftBeatSlack = 1.0e-6;
} // namespace

DrumMachineDraft::DrumMachineDraft(synth::TrackId track, double playheadBeat)
    : track_(track)
    , playheadBeat_(std::max(0.0, playheadBeat)) {
    const auto row = scratch_.addTrack(synth::TrackKind::Midi, "draft");
    scratchClip_ = scratch_.addClip(row, 0.0, 4.0, kName);
}

// The bar's free stretches, and of them the one the playhead is in, else the next one, else the last.
bool DrumMachineDraft::fit(const synth::TimelineDoc& song, const synth::TempoMapData& meter) {
    const auto* track = song.getTrack(track_);
    if (track == nullptr)
        return false;
    const auto bar = meter.barAtBeat(playheadBeat_);
    const double barStart = meter.beatOfBar(bar);
    const double barEnd = barStart + meter.segmentAtBar(bar).beatsPerBar();
    std::vector<juce::Range<double>> gaps;
    double cursor = barStart;
    for (const auto& clip : track->clips) { // sorted by start
        const double end = clip.startBeat + clip.lengthBeats;
        if (end <= cursor || clip.startBeat >= barEnd)
            continue;
        if (clip.startBeat > cursor + kDraftBeatSlack)
            gaps.push_back({cursor, clip.startBeat});
        cursor = end;
    }
    if (barEnd > cursor + kDraftBeatSlack)
        gaps.push_back({cursor, barEnd});
    if (gaps.empty())
        return false;
    auto chosen = gaps.back();
    for (const auto& gap : gaps)
        if (playheadBeat_ < gap.getEnd()) {
            chosen = gap;
            break;
        }
    scratch_.moveClip(scratchClip_, chosen.getStart());
    scratch_.resizeClip(scratchClip_, chosen.getLength());
    return true;
}

synth::ClipId DrumMachineDraft::createIn(synth::TimelineDoc& song) {
    const auto* track = song.getTrack(track_);
    if (track == nullptr)
        return {};
    const auto nameTaken = [track](const juce::String& name) {
        return std::any_of(track->clips.begin(), track->clips.end(),
                           [&name](const synth::Clip& clip) { return clip.name == name; });
    };
    int number = 1;
    while (nameTaken("Beat " + juce::String(number)))
        ++number;
    const auto& draft = clip();
    const auto id = song.addClip(track_, draft.startBeat, draft.lengthBeats, "Beat " + juce::String(number));
    if (!id.isValid())
        return {};
    // The grid first: a drum's own length and swing carry the grid they were written on.
    if (draft.drumStep.isSet())
        song.setClipDrumStep(id, draft.drumStep);
    else if (draft.stepsPerBar != synth::Clip::kDefaultStepsPerBar)
        song.setClipStepsPerBar(id, draft.stepsPerBar);
    for (const auto& row : draft.drumRows) {
        if (row.lengthSteps > 0)
            song.setClipRowLength(id, row.pitch, row.lengthSteps, row.lengthStep);
        if (row.swing >= 0.0)
            song.setClipRowSwing(id, row.pitch, row.swing, row.swingStep);
        song.setClipRowDensity(id, row.pitch, row.density);
        song.setClipRowChance(id, row.pitch, row.chance);
    }
    song.setClipVariation(id, draft.variation);
    for (const int pitch : draft.mutedPitches)
        song.setClipPitchMuted(id, pitch, true);
    for (const int pitch : draft.soloPitches)
        song.setClipPitchSoloed(id, pitch, true);
    born_ = id;
    bornStart_ = draft.startBeat;
    return id;
}

bool DrumMachineDraft::holdsBornClip(const synth::TimelineDoc& song) const {
    const auto* clip = born_.isValid() ? song.getClip(born_) : nullptr;
    const auto* track = clip != nullptr ? song.getTrackForClip(born_) : nullptr;
    return track != nullptr && track->id == track_ && std::abs(clip->startBeat - bornStart_) < kDraftBeatSlack;
}

} // namespace synth::ui
