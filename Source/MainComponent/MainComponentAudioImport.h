#pragma once

// The audio-import helpers and the Sounds view's load, split out of MainComponent to keep its header under the
// file-size cap. A friend of MainComponent, so each takes the component as its first parameter. Message thread only.

#include "SoundBrowser/LoopStretch.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <juce_core/juce_core.h>
#include <vector>

class MainComponent;
namespace synth::shapes {
struct LibraryShape; // Modules/Shapes/ShapeLibrary.h, kept out of this header's eight includers
}

struct MainComponentAudioImport {
    /** `file`'s duration in beats at `sourceBpm` (a loop's own tempo), or at the transport's current bpm when that
     *  is 0; 0.0 when it is not readable audio. */
    static double audioFileLengthInBeats(const MainComponent& mc, const juce::File& file, double sourceBpm = 0.0);
    /** Copies `sourceFile` into the project (with its waveform sidecar) and returns its asset ref; empty after a
     * status-bar message when it fails.
     */
    static juce::String importAudioAsset(MainComponent& mc, const juce::File& sourceFile);
    /** Writes the waveform sidecar for the imported audio `assetRef`, so the clip paints its waveform from its first
     *  frame; a failure costs only the waveform. */
    static void writePeaksFor(MainComponent& mc, const juce::String& assetRef);
    /** After a project load: writes, off the message thread, the waveform sidecar of every audio clip whose audio is
     *  there but whose sidecar is not (a project saved before imports wrote one), then repaints. Leaves the document
     *  clean. */
    static void backfillMissingPeaks(MainComponent& mc);
    /** Imports `sourceFile`, then adds a new audio track holding a clip of it at `startBeat`, as one undo step; a
     *  `sourceBpm` above 0 makes the clip follow the song's tempo (Clip::sourceBpm). */
    static void addAudioTrackWithClip(MainComponent& mc, double startBeat, const juce::File& sourceFile,
                                      double sourceBpm = 0.0);
    /** The body of addAudioTrack's undo step (call inside a recorded change); an invalid id when no track was added. */
    static synth::TrackId buildAudioTrackChannel(MainComponent& mc, int index, juce::String& trackName);
    /** A Stretch edge drag's drop on audio clip `id`: renders its audio at the new span and points the clip at the
     * copy, one undo step; a plain resize, with a status-bar message, when the audio cannot be stretched. */
    static void stretchAudioClip(MainComponent& mc, synth::ClipId id, double newStartBeat, double newLengthBeats);
    /** Reverse on the audio clips among `ids`: each plays its audio backwards from a rendered copy, all as one undo
     *  step; a status-bar message when a clip cannot be reversed. Non-audio ids are ignored. */
    static void reverseAudioClips(MainComponent& mc, const std::vector<synth::ClipId>& ids);
    /** Normalize on the audio clips among `ids`: each clip's gain is set so its loudest peak reaches
     *  the remembered level (synth::kNormalizeLevelSettingKey; no audio is written), all as one undo step. */
    static void normalizeAudioClips(MainComponent& mc, const std::vector<synth::ClipId>& ids);
    /** The two above on parts of clips: `parts` are the clips as cut to the part. Their audio is read first, then one
     *  undo step calls `targets` (which may cut) and changes the clips it returns, matched to `parts` by place; nothing
     *  is called or changed when every part is refused. */
    static void reverseClipParts(MainComponent& mc, const std::vector<synth::Clip>& parts,
                                 const std::function<std::vector<synth::ClipId>()>& targets);
    static void normalizeClipParts(MainComponent& mc, const std::vector<synth::Clip>& parts,
                                   const std::function<std::vector<synth::ClipId>()>& targets);
    /** Loads `sound` into the selected Sampler, else the selected audio track at the playhead, else a new Sampler. */
    /** `loop` is how the sound fits the song (the Sounds view's loopTargetFor); an audio track takes the fitted copy,
     *  as a drop does. */
    static void loadSoundFromBrowser(MainComponent& mc, const juce::File& sound,
                                     const synth::soundbrowser::LoopTarget& loop = {});
    /** Return on a shape in the Sounds view: stamps it onto the selected Filter or LFO card (one undo step); false,
     * with nothing changed, when no selected card takes it. */
    static bool stampShapeFromBrowser(MainComponent& mc, const synth::shapes::LibraryShape& shape);
};
