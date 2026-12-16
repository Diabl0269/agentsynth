#include "ClipSplitAtPlayhead.h"

#include "AppUndoManager.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>

namespace synth::ui::splitatplayhead {

namespace {
// A playhead this close to a clip's edge is on the edge: cutting there would leave a sliver no one can see or grab.
constexpr double kEdgeToleranceBeats = 1.0e-6;
} // namespace

std::vector<synth::ClipId> targetsAt(const synth::TimelineDoc& doc, const std::vector<synth::ClipId>& selected,
                                     double beat) {
    std::vector<synth::ClipId> targets;
    for (const auto& track : doc.getTracks())
        for (const auto& clip : track.clips) {
            if (!(beat > clip.startBeat + kEdgeToleranceBeats &&
                  beat < clip.startBeat + clip.lengthBeats - kEdgeToleranceBeats))
                continue;
            if (selected.empty() || std::find(selected.begin(), selected.end(), clip.id) != selected.end())
                targets.push_back(clip.id);
        }
    return targets;
}

Result splitAt(synth::TimelineDoc& doc, const std::vector<synth::ClipId>& selected, double beat, double secondsPerBeat,
               AppUndoManager* undo, TrackFreezeUi* freeze) {
    const auto targets = targetsAt(doc, selected, beat);
    if (targets.empty())
        return {};
    for (auto id : targets)
        if (TrackFreezeUi::refuseClipEdit(freeze, doc, id))
            return {Outcome::FrozenTrack, 0};

    int cut = 0;
    auto mutate = [&doc, &targets, beat, secondsPerBeat, &cut] {
        for (auto id : targets) {
            const auto* clip = doc.getClip(id);
            if (clip != nullptr && doc.splitClipAtTempo(id, beat - clip->startBeat, secondsPerBeat).second.isValid())
                ++cut;
        }
    };
    if (undo != nullptr)
        undo->recordTimelineChange(doc, mutate);
    else
        mutate();
    return cut > 0 ? Result{Outcome::Cut, cut} : Result{};
}

juce::String messageFor(const Result& result) {
    return result.outcome == Outcome::NothingAtPlayhead ? juce::String("No clip under the playhead to split")
                                                        : juce::String();
}

} // namespace synth::ui::splitatplayhead
