#pragma once

// A stretched copy of a loop on disk, for the places that take a file (an audio track). The copy is cached per session
// in the temp folder, so dropping the same loop at the same tempo twice renders once.

#include "SoundBrowser/LoopStretch.h"
#include <juce_core/juce_core.h>

namespace synth::soundbrowser {

/** Where stretched copies are written: "Agent Synth Stretched Loops" in the system temp folder. */
juce::File stretchedLoopCacheFolder();

/** A WAV of `source` stretched to `target` in `cacheFolder`, rendered now (blocking) unless the same copy is already
 *  there. `source` itself when nothing needs stretching, the file is longer than SoundPreviewPlayer::kMaxSeconds, or it
 *  cannot be read or written. Call it on a thread that may block for a second or so. */
juce::File stretchedLoopFile(const juce::File& source, const LoopTarget& target,
                             const juce::File& cacheFolder = stretchedLoopCacheFolder());

/** What an audio track takes for a loop: the loop file (a key-shifted copy at the loop's own tempo when Match key
 *  shifts it) and the tempo it was made at, which the clip keeps so playback stretches it to the song's tempo live.
 *  `sourceBpm` is 0, and `file` the copy stretchedLoopFile writes, when the loop's tempo is unknown. */
struct TrackLoop {
    juce::File file;
    double sourceBpm = 0.0;
};
TrackLoop loopForTrack(const juce::File& source, const LoopTarget& target,
                       const juce::File& cacheFolder = stretchedLoopCacheFolder());

/** Remembers, for this session, that `file` is a loop made at `bpm` (0 forgets it), so a file drop that only carries
 *  the file still lands as a clip that follows the tempo. Message thread. */
void rememberLoopTempo(const juce::File& file, double bpm);
/** The tempo rememberLoopTempo stored for `file`, else 0. Message thread. */
double rememberedLoopTempo(const juce::File& file);

/** The longest window renderStretchedWindow reads: rendering blocks the caller, about a second per minute of audio. */
constexpr double kMaxStretchWindowSeconds = 60.0;

/** Writes to `dest` (replacing it) a WAV of the `lengthSeconds` of `source` from `startSeconds`, played `tempoRatio`
 *  times faster (so round(window / ratio) samples) at the same pitch. Past the file's end reads as silence. False, with
 *  `dest` untouched, when the window is empty or over kMaxStretchWindowSeconds, the ratio is not positive, or the file
 *  cannot be read or written. Blocking. */
bool renderStretchedWindow(const juce::File& source, double startSeconds, double lengthSeconds, double tempoRatio,
                           const juce::File& dest);

/** The longest window renderReversedWindow reads at once (it holds the whole window in memory). */
constexpr double kMaxReverseWindowSeconds = 300.0;

/** Writes to `dest` (replacing it) a WAV of the `lengthSeconds` of `source` from `startSeconds`, played backwards, at
 *  the file's own rate (at most two channels). Only the part of the window the file holds is written (a window running
 *  past the end is cut there, never padded with silence), so reversing the result again gives the same window back,
 *  sample for sample. False, with `dest` untouched, when the window is empty or over kMaxReverseWindowSeconds, or the
 *  file cannot be read or written. Blocking. */
bool renderReversedWindow(const juce::File& source, double startSeconds, double lengthSeconds, const juce::File& dest);

/** The loudest sample, in magnitude over every channel, of the part of the window the file holds; negative when the
 *  file cannot be read or the window holds nothing. Reads in blocks, so any window length is fine. Blocking. */
float windowPeak(const juce::File& source, double startSeconds, double lengthSeconds);

} // namespace synth::soundbrowser
