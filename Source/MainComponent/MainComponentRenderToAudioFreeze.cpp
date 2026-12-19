// Concern: freeze -- what may freeze, the span a freeze renders, and the one undo step that turns a finished render
// into a frozen track (or back). The render itself is MainComponentRenderToAudio's; see docs/timeline/freeze.md.

#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentRenderToAudio.h"
#include "MainComponentRenderToAudioPlan.h"
#include "Mixer/FreezeChain.h"
#include "Timeline/TrackFolders.h"
#include "ToastHost.h"
#include <algorithm>

namespace {

// Rendered past the last clip's end so a release or a reverb tail is in the file, as Render to audio does.
constexpr double kTailSeconds = 2.0;

// The span a freeze renders: from the first to the last end of the track's clips that play.
bool playingSpan(const synth::Track& track, double& startBeat, double& endBeat) {
    bool any = false;
    for (const auto& clip : track.clips) {
        if (clip.muted)
            continue;
        const double end = clip.startBeat + clip.lengthBeats;
        startBeat = any ? std::min(startBeat, clip.startBeat) : clip.startBeat;
        endBeat = any ? std::max(endBeat, end) : end;
        any = true;
    }
    return any;
}

bool anySoloedWithFolders(const synth::TimelineDoc& doc) {
    const auto& tracks = doc.getTracks();
    return std::any_of(tracks.begin(), tracks.end(), [&doc](const synth::Track& t) {
        return (t.kind == synth::TrackKind::Midi || t.kind == synth::TrackKind::Audio) &&
               synth::isSoloedWithFolder(doc, t);
    });
}

} // namespace

juce::String MainComponentRenderToAudio::freezeProblem(MainComponent& mc, synth::TrackId trackId) {
    const auto& doc = mc.timelineDoc;
    const auto* track = doc.getTrack(trackId);
    if (track == nullptr || (track->kind != synth::TrackKind::Midi && track->kind != synth::TrackKind::Audio))
        return "Only a MIDI or audio track can be frozen";
    if (track->freeze.active())
        return track->name + " is already frozen";
    if (track->armed)
        return "Disarm " + track->name + " to freeze it";
    double start = 0.0, end = 0.0;
    if (!playingSpan(*track, start, end))
        return "Nothing to freeze: " + track->name + " has no clips that play";
    // Muted or solo-gated by the timeline, the chain would render silence into the copy.
    if (synth::isMutedWithFolder(doc, *track))
        return "Unmute " + track->name + " to freeze it";
    if (anySoloedWithFolders(doc) && !synth::isSoloedWithFolder(doc, *track))
        return "Solo " + track->name + " or clear the solo to freeze it";
    return synth::resolveFreezeChain(mc.audioEngine.getGraph(), doc, trackId).problem;
}

// A refusal is a warning toast over the timeline, where the user is looking; before the toast exists (a component still
// being built) the status bar keeps the line.
void MainComponentRenderToAudio::refuse(MainComponent& mc, const juce::String& message) {
    if (mc.toast_ == nullptr) {
        mc.statusBar.showMessage(message);
        return;
    }
    mc.toast_->show(synth::ToastSurface::timeline, message, {}, {}, {}, synth::ui::ToastComponent::Severity::warning);
}

bool MainComponentRenderToAudio::freezeTrack(MainComponent& mc, synth::TrackId trackId) {
    if (const auto problem = freezeProblem(mc, trackId); problem.isNotEmpty()) {
        refuse(mc, problem);
        return false;
    }
    synth::ui::RenderSpan span;
    span.track = trackId;
    playingSpan(*mc.timelineDoc.getTrack(trackId), span.startBeat, span.endBeat);
    return request(mc, {span}, true);
}

// The finished render becomes the track's freeze: one undo step that only sets the doc's freeze state. The engine
// derives everything else (the chain off, the copy playing) from it when the change is published.
void MainComponentRenderToAudio::commitFreeze(Safe safe, std::shared_ptr<Plan> plan) {
    auto* mc = safe.getComponent();
    if (mc == nullptr || plan->items.empty())
        return;
    const auto& item = plan->items.front();
    const auto chain = synth::resolveFreezeChain(mc->audioEngine.getGraph(), mc->timelineDoc, item.source);
    synth::TrackFreeze freeze;
    freeze.assetRef = item.file.assetRef;
    freeze.stripUuid = chain.stripUuid;
    freeze.startBeat = plan->startBeat;
    const double tailEnd = plan->tempo.beatFromSeconds(plan->tempo.secondsFromBeat(plan->endBeat) + kTailSeconds);
    freeze.lengthBeats = tailEnd - plan->startBeat;
    // A render at one tempo follows later tempo edits by stretching. One that crosses a change already holds it, so it
    // plays as a recording (0 = not stretched).
    freeze.bpm =
        plan->tempo.singleTempoIn(plan->startBeat, tailEnd) ? plan->tempo.segmentAtBeat(plan->startBeat).bpm : 0.0;
    const bool pushed = chain.ok() && mc->undoManager.recordTimelineChange(mc->timelineDoc, [&] {
        mc->timelineDoc.setTrackFreeze(item.source, freeze);
    });
    mc->isBounceInProgress_ = false;
    if (!pushed) {
        item.file.wavFile.deleteFile();
        item.file.peaksFile.deleteFile();
        refuse(*mc, "Could not freeze the track");
        return;
    }
    mc->statusBar.showMessage("Froze " + item.sourceName);
}

bool MainComponentRenderToAudio::unfreezeTrack(MainComponent& mc, synth::TrackId trackId) {
    const auto* track = mc.timelineDoc.getTrack(trackId);
    if (track == nullptr || !track->freeze.active())
        return false;
    if (mc.isBounceInProgress_) {
        refuse(mc, "Can't unfreeze while an export or a render is running");
        return false;
    }
    const auto name = track->name;
    const bool pushed = mc.undoManager.recordTimelineChange(
        mc.timelineDoc, [&] { mc.timelineDoc.setTrackFreeze(trackId, synth::TrackFreeze{}); });
    if (pushed)
        mc.statusBar.showMessage("Unfroze " + name);
    return pushed;
}
