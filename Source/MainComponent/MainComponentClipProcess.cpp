// MainComponentClipProcess.cpp -- Reverse and Normalize on audio clips (docs/timeline/clips.md#reverse-and-normalize).
// Reverse renders the audio each clip plays backwards into a copy that joins the project like a dropped file, and
// points the clip at it, with short stored fades where the audio was cut out of a longer file. Normalize reads the
// loudest peak of that audio and writes the clip gain that brings it to the remembered level: no audio is written.
// Either way every selected clip is one undo step, and the originals stay in the project so undo plays them again. The
// audio clip editor asks for the same on a part of a clip: the audio is read first, and the cut and the change then
// land in one step, so a refusal cuts nothing.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentAudioImport.h"
#include "MainComponentInternal.h"
#include "SoundBrowser/LoopStretchFile.h"
#include "Timeline/AudioClipEdgeDeclick.h"
#include "Timeline/AudioClipProcess.h"
#include "Timeline/ClipSourceTime.h"
#include "Timeline/RenderEdgeDeclick.h"
#include <optional>

namespace {

constexpr double kFallbackBpm = 120.0;

// The seconds of its file that `clip` plays.
double fileSecondsOf(MainComponent& mc, const synth::Clip& clip) {
    auto& transport = mc.getAudioEngine().getTransport();
    const double bpm = transport.getPositionSnapshot().bpm;
    const synth::SongTempo song{60.0 / (bpm > 0.0 ? bpm : kFallbackBpm), &transport.getTempoMap()};
    return synth::clipSecondsBetween(clip, clip.startBeat, clip.startBeat + clip.lengthBeats, song);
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

// The fades `reversed` (a copy of the `lengthSeconds` of `source` that `clip` plays) needs: Render to audio's, but only
// at an edge the window cut out of a longer file. A reversed copy is a whole file, so it gets no automatic ramp.
synth::RenderEdgeFades cutEdgeFades(MainComponent& mc, const synth::Clip& clip, const juce::File& source,
                                    const juce::File& reversed, double lengthSeconds) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
    if (!synth::renderEdgeFadesEnabledForTest() || reader == nullptr || !(reader->sampleRate > 0.0))
        return {};
    auto fades = synth::measureRenderEdgeFades(reversed, mc.getAudioEngine().getTransport().getTempoMap(),
                                               clip.startBeat, clip.startBeat + clip.lengthBeats, 0.0, lengthSeconds);
    // Backwards: the copy starts where the window ended and ends where it started.
    const double fileSeconds = (double)reader->lengthInSamples / reader->sampleRate;
    if (clip.sourceStartSeconds + lengthSeconds >= fileSeconds - synth::kClipEdgeFileEndToleranceSeconds)
        fades.fadeInBeats = 0.0;
    if (!(clip.sourceStartSeconds > 1.0e-6))
        fades.fadeOutBeats = 0.0;
    return fades;
}

// Adds `fades` where the clip has none of its own, within what the other edge's fade leaves of it.
void addEdgeFades(synth::TimelineDoc& doc, synth::ClipId id, const synth::RenderEdgeFades& fades) {
    const auto* clip = doc.getClip(id);
    if (clip == nullptr)
        return;
    double in = clip->fadeInBeats;
    double out = clip->fadeOutBeats;
    if (!(in > 0.0))
        in = juce::jlimit(0.0, juce::jmax(0.0, clip->lengthBeats - out), fades.fadeInBeats);
    if (!(out > 0.0))
        out = juce::jlimit(0.0, juce::jmax(0.0, clip->lengthBeats - in), fades.fadeOutBeats);
    doc.setClipFades(id, in, out);
}

juce::String clipsText(size_t count, const juce::String& name) {
    return count == 1 ? name : juce::String((int)count) + " clips";
}

} // namespace

namespace {

// The audio clips among `ids` as they are now, and their ids in the same order: what the lanes' two edits work from.
std::vector<synth::Clip> wholeClips(MainComponent& mc, const std::vector<synth::ClipId>& ids) {
    std::vector<synth::Clip> out;
    for (const auto id : ids)
        out.push_back(*mc.getTimelineDoc().getClip(id));
    return out;
}

} // namespace

void MainComponentAudioImport::reverseAudioClips(MainComponent& mc, const std::vector<synth::ClipId>& requested) {
    const auto ids = audioClipsAmong(mc, requested);
    reverseClipParts(mc, wholeClips(mc, ids), [ids] { return ids; });
}

void MainComponentAudioImport::reverseClipParts(MainComponent& mc, const std::vector<synth::Clip>& parts,
                                                const std::function<std::vector<synth::ClipId>()>& targets) {
    if (parts.empty())
        return;
    std::vector<juce::String> reversedRefs(parts.size());
    std::vector<synth::RenderEdgeFades> fades(parts.size());
    size_t done = 0;
    juce::String name;
    juce::String failure;
    for (size_t i = 0; i < parts.size(); ++i) {
        const auto& clip = parts[i];
        const auto source = mc.getAudioEngine().getAudioClipStreamer().resolveAssetRef(clip.assetRef);
        const double lengthSeconds = fileSecondsOf(mc, clip);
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
        if (synth::soundbrowser::renderReversedWindow(source, clip.sourceStartSeconds, lengthSeconds, rendered))
            ref = importAudioAsset(mc, rendered);
        if (ref.isNotEmpty())
            fades[i] = cutEdgeFades(mc, clip, source, rendered, lengthSeconds);
        folder.deleteRecursively();
        if (ref.isEmpty()) {
            failure = "Could not reverse the audio";
            continue;
        }
        reversedRefs[i] = ref;
        name = clip.name;
        ++done;
    }
    if (done == 0) {
        mc.getStatusBar().showMessage(failure.isNotEmpty() ? failure : "Nothing to reverse");
        return;
    }
    mc.getUndoManager().recordTimelineChange(mc.getTimelineDoc(), [&] {
        const auto ids = targets();
        for (size_t i = 0; i < ids.size() && i < reversedRefs.size(); ++i)
            if (reversedRefs[i].isNotEmpty() &&
                synth::applyAudioClipReverse(mc.getTimelineDoc(), ids[i], reversedRefs[i]))
                addEdgeFades(mc.getTimelineDoc(), ids[i], fades[i]);
    });
    mc.getStatusBar().showMessage("Reversed " + clipsText(done, name) +
                                  (failure.isNotEmpty() ? "; " + failure + " for the rest" : juce::String()));
}

void MainComponentAudioImport::normalizeAudioClips(MainComponent& mc, const std::vector<synth::ClipId>& requested) {
    const auto ids = audioClipsAmong(mc, requested);
    normalizeClipParts(mc, wholeClips(mc, ids), [ids] { return ids; });
}

void MainComponentAudioImport::normalizeClipParts(MainComponent& mc, const std::vector<synth::Clip>& parts,
                                                  const std::function<std::vector<synth::ClipId>()>& targets) {
    if (parts.empty())
        return;
    std::vector<std::optional<double>> gains(parts.size());
    size_t done = 0;
    size_t limited = 0;
    size_t missing = 0;
    juce::String name;
    double gainDb = 0.0;
    const auto* settings = mc.getAppProperties()->getUserSettings();
    const double level = synth::normalizeLevelFrom(
        settings != nullptr ? settings->getValue(synth::kNormalizeLevelSettingKey) : juce::String());
    for (size_t i = 0; i < parts.size(); ++i) {
        const auto& clip = parts[i];
        const auto source = mc.getAudioEngine().getAudioClipStreamer().resolveAssetRef(clip.assetRef);
        const double lengthSeconds = fileSecondsOf(mc, clip);
        const float peak = synth::soundbrowser::windowPeak(source, clip.sourceStartSeconds, lengthSeconds);
        if (peak < 0.0f) {
            ++missing;
            continue;
        }
        const auto gain = synth::normalizeGainFor(peak, level);
        if (!gain)
            continue;
        limited += gain->limited ? 1 : 0;
        gains[i] = gainDb = gain->gainDb;
        name = clip.name;
        ++done;
    }
    if (done == 0) {
        mc.getStatusBar().showMessage(missing > 0 ? "The clip's audio file is missing"
                                                  : "The clip is silent, so there is no level to raise");
        return;
    }
    mc.getUndoManager().recordTimelineChange(mc.getTimelineDoc(), [&] {
        const auto ids = targets();
        for (size_t i = 0; i < ids.size() && i < gains.size(); ++i)
            if (gains[i])
                mc.getTimelineDoc().setClipGainDb(ids[i], *gains[i]);
    });
    const auto target = synth::normalizeLevelText(level) + " dB";
    const auto limit = "held at the +" + juce::String((int)synth::kClipGainMaxDb) + " dB gain limit";
    juce::String message = "Normalized " + clipsText(done, name);
    if (done == 1 && limited > 0) {
        message += " short of " + target + ", " + limit;
    } else {
        message += " to " + target;
        if (done == 1)
            message += " (gain " + juce::String(gainDb, 1) + " dB)";
        if (limited > 0)
            message += "; " + juce::String((int)limited) + " " + limit;
    }
    mc.getStatusBar().showMessage(message);
}
