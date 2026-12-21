// MainComponentClipProcess.cpp -- Reverse and Normalize on audio clips (docs/timeline/clips.md#reverse-and-normalize).
// Reverse renders the audio each clip plays backwards into a copy that joins the project like a dropped file, and
// points the clip at it. Normalize reads the loudest peak of that audio and writes the clip gain that brings it to
// synth::kNormalizeTargetDb: no audio is written. Either way every selected clip is one undo step, and the originals
// stay in the project so undo plays them again.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentAudioImport.h"
#include "MainComponentInternal.h"
#include "SoundBrowser/LoopStretchFile.h"
#include "Timeline/AudioClipProcess.h"
#include <map>

namespace {

constexpr double kFallbackBpm = 120.0;

// Seconds of the file one beat of `clip` covers: its own tempo when it follows the song's, else the song's beat
// (averaged over the clip when the tempo changes, as a stretch reads it).
double secondsPerBeatFor(MainComponent& mc, const synth::Clip& clip) {
    if (clip.sourceBpm > 0.0)
        return 60.0 / clip.sourceBpm;
    const auto snap = mc.getAudioEngine().getTransport().getPositionSnapshot();
    const auto& tempo = mc.getAudioEngine().getTransport().getTempoMap();
    const double bpm = tempo.hasTempoChanges() ? tempo.averageBpm(clip.startBeat, clip.startBeat + clip.lengthBeats)
                       : snap.bpm > 0.0        ? snap.bpm
                                               : kFallbackBpm;
    return 60.0 / bpm;
}

std::vector<synth::ClipId> audioClipsAmong(MainComponent& mc, const std::vector<synth::ClipId>& ids) {
    std::vector<synth::ClipId> out;
    for (const auto id : ids) {
        const auto* clip = mc.getTimelineDoc().getClip(id);
        if (clip != nullptr && !clip->assetRef.isEmpty() && clip->lengthBeats > 0.0)
            out.push_back(id);
    }
    return out;
}

juce::String clipsText(size_t count, const juce::String& name) {
    return count == 1 ? name : juce::String((int)count) + " clips";
}

} // namespace

void MainComponentAudioImport::reverseAudioClips(MainComponent& mc, const std::vector<synth::ClipId>& requested) {
    const auto ids = audioClipsAmong(mc, requested);
    if (ids.empty())
        return;
    std::map<std::int64_t, juce::String> reversedRefs;
    juce::String failure;
    for (const auto id : ids) {
        const auto* clip = mc.getTimelineDoc().getClip(id);
        const auto source = mc.getAudioEngine().getAudioClipStreamer().resolveAssetRef(clip->assetRef);
        const double lengthSeconds = clip->lengthBeats * secondsPerBeatFor(mc, *clip);
        if (!source.existsAsFile()) {
            failure = "The clip's audio file is missing";
            continue;
        }
        if (lengthSeconds > synth::soundbrowser::kMaxReverseWindowSeconds) {
            failure = "Clips over five minutes do not reverse yet";
            continue;
        }
        // A folder of its own per render, as a stretch uses: the cache folder is shared by every process.
        const auto folder = synth::soundbrowser::stretchedLoopCacheFolder().getChildFile("Clips").getChildFile(
            juce::Uuid().toDashedString());
        const auto rendered = folder.getChildFile(source.getFileNameWithoutExtension() + "-reversed.wav");
        juce::String ref;
        if (synth::soundbrowser::renderReversedWindow(source, clip->sourceStartSeconds, lengthSeconds, rendered))
            ref = importAudioAsset(mc, rendered);
        folder.deleteRecursively();
        if (ref.isEmpty())
            failure = "Could not reverse the audio";
        else
            reversedRefs[id.value] = ref;
    }
    if (reversedRefs.empty()) {
        mc.getStatusBar().showMessage(failure.isNotEmpty() ? failure : "Nothing to reverse");
        return;
    }
    const juce::String name = mc.getTimelineDoc().getClip(synth::ClipId{reversedRefs.begin()->first})->name;
    mc.getUndoManager().recordTimelineChange(mc.getTimelineDoc(), [&] {
        for (const auto& [id, ref] : reversedRefs)
            synth::applyAudioClipReverse(mc.getTimelineDoc(), synth::ClipId{id}, ref);
    });
    mc.getStatusBar().showMessage("Reversed " + clipsText(reversedRefs.size(), name) +
                                  (failure.isNotEmpty() ? "; " + failure + " for the rest" : juce::String()));
}

void MainComponentAudioImport::normalizeAudioClips(MainComponent& mc, const std::vector<synth::ClipId>& requested) {
    const auto ids = audioClipsAmong(mc, requested);
    if (ids.empty())
        return;
    std::map<std::int64_t, double> gains;
    size_t limited = 0;
    size_t missing = 0;
    for (const auto id : ids) {
        const auto* clip = mc.getTimelineDoc().getClip(id);
        const auto source = mc.getAudioEngine().getAudioClipStreamer().resolveAssetRef(clip->assetRef);
        const double lengthSeconds = clip->lengthBeats * secondsPerBeatFor(mc, *clip);
        const float peak = synth::soundbrowser::windowPeak(source, clip->sourceStartSeconds, lengthSeconds);
        if (peak < 0.0f) {
            ++missing;
            continue;
        }
        const auto gain = synth::normalizeGainFor(peak);
        if (!gain)
            continue;
        limited += gain->limited ? 1 : 0;
        gains[id.value] = gain->gainDb;
    }
    if (gains.empty()) {
        mc.getStatusBar().showMessage(missing > 0 ? "The clip's audio file is missing"
                                                  : "The clip is silent, so there is no level to raise");
        return;
    }
    const juce::String name = mc.getTimelineDoc().getClip(synth::ClipId{gains.begin()->first})->name;
    const double firstGain = gains.begin()->second;
    mc.getUndoManager().recordTimelineChange(mc.getTimelineDoc(), [&] {
        for (const auto& [id, gainDb] : gains)
            mc.getTimelineDoc().setClipGainDb(synth::ClipId{id}, gainDb);
    });
    juce::String message = "Normalized " + clipsText(gains.size(), name);
    if (gains.size() == 1)
        message +=
            " to " + juce::String(synth::kNormalizeTargetDb, 1) + " dB (gain " + juce::String(firstGain, 1) + " dB)";
    if (limited > 0)
        message += "; held at the +12 dB gain limit";
    mc.getStatusBar().showMessage(message);
}
