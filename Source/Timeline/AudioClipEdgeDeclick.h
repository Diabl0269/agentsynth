// AudioClipEdgeDeclick.h
//
// The automatic few-ms ramp where an audio clip's edge cuts into its file (a trim or a split), so the edge does not
// click. Pure and header-only, shared by TimelineSnapshot::buildFrom, TimelineAudioSourceModule (what plays) and the
// clip lane's fade painting (what is drawn). Nothing is written to the document.
//
// The rule, per edge:
//   - only where the clip has no fade of its own there (stored or crossfade);
//   - the start: only when the clip starts inside its file (sourceStartSeconds > 0);
//   - the end: only when the file goes on past the clip's end;
//   - never at a seam where the neighbouring clip carries on the same file at the same gain and sourceBpm,
//     so an untouched split plays exactly as the unsplit clip did;
//   - except between pitch-shifted clips: each runs its own stretcher, whose phases do not meet, so both edges ramp.
//
// buildFrom can see only the document, so it records who is eligible and who the neighbours are (planClipEdges). Tempo,
// sample rate and the file's length are read where they are current: audio thread and paint (clipEdgeRamps).
#pragma once

#include "TimelineSnapshot.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace synth {

// The same length a rendered clip's stored edge fade has (RenderEdgeDeclick.h).
constexpr double kClipEdgeRampSeconds = 0.004;
// A clip that ends this close to its file's end plays the file's own ending.
constexpr double kClipEdgeFileEndToleranceSeconds = 0.001;
// How far apart two source positions may be and still count as the same sound carrying on.
constexpr double kClipSeamToleranceFrames = 1.5;

// Test seam: a test turns the ramps off to measure the edges without them. On by default.
inline std::atomic<bool>& clipEdgeRampsEnabledForTest() noexcept {
    static std::atomic<bool> enabled{true};
    return enabled;
}

// Message thread. Marks which edges of one track's clips may ramp and links the seams. `clips` is sorted by start beat
// and already carries its effective (crossfaded) fades.
inline void planClipEdges(TimelineSnapshot::AudioClipInfo* clips, int count) noexcept {
    constexpr double kAdjacentBeats = 1.0e-6;
    for (int i = 0; i < count; ++i) {
        auto& clip = clips[i];
        clip.declickStart = clip.sourceStartSeconds > 1.0e-6 && !(clip.fadeInBeats > 0.0);
        clip.declickEnd = !(clip.fadeOutBeats > 0.0);
    }
    for (int i = 0; i < count; ++i) {
        auto& later = clips[i];
        if (later.assetRef[0] == '\0' || later.fadeInBeats > 0.0)
            continue;
        for (int j = 0; j < i; ++j) {
            auto& earlier = clips[j];
            if (std::abs(earlier.startBeat + earlier.lengthBeats - later.startBeat) > kAdjacentBeats ||
                earlier.fadeOutBeats > 0.0 || earlier.gainLinear != later.gainLinear ||
                earlier.sourceBpm != later.sourceBpm || earlier.pitchSemitones != 0.0 || later.pitchSemitones != 0.0 ||
                std::strcmp(earlier.assetRef, later.assetRef) != 0)
                continue;
            later.hasPrevious = true;
            later.previousStartBeat = earlier.startBeat;
            later.previousSourceStartSeconds = earlier.sourceStartSeconds;
            earlier.hasNext = true;
            earlier.nextSourceStartSeconds = later.sourceStartSeconds;
        }
    }
}

struct ClipEdgeRamps {
    double inBeats = 0.0;
    double outBeats = 0.0;
};

// The ramps `clip` plays now. `sourceLengthFrames` is its file's length at `sampleRate` (0 = unknown: no end ramp).
// Allocation-free; safe on the audio thread.
inline ClipEdgeRamps clipEdgeRamps(const TimelineSnapshot::AudioClipInfo& clip, double bpm, double sampleRate,
                                   const TempoMapData* map, double sourceLengthFrames) noexcept {
    ClipEdgeRamps ramps;
    if (!clipEdgeRampsEnabledForTest().load(std::memory_order_relaxed) || !(clip.lengthBeats > 0.0) ||
        !(sampleRate > 0.0) || !(bpm > 0.0))
        return ramps;
    const double endBeat = clip.startBeat + clip.lengthBeats;

    // Whether the audio one clip reads at `seamBeat` is what the other starts reading there.
    const auto carriesOn = [&](double fromStartBeat, double fromSourceSeconds, double seamBeat, double toSeconds) {
        const double reached =
            sourcePositionForClipBeat(fromStartBeat, fromSourceSeconds, clip.sourceBpm, seamBeat, bpm, sampleRate, map);
        return std::abs(reached - toSeconds * sampleRate) <= kClipSeamToleranceFrames;
    };
    // The ramp's length in timeline beats at the tempo of `edgeBeat`; `direction` is +1 into the clip from its start.
    const auto rampBeats = [&](double edgeBeat, double direction) {
        if (map != nullptr && tempoMapVaries(*map)) {
            const double probe = edgeBeat + direction;
            const double seconds = std::abs(secondsBetweenBeats(*map, edgeBeat, probe));
            return seconds > 0.0 ? kClipEdgeRampSeconds / seconds : 0.0;
        }
        return kClipEdgeRampSeconds * bpm / 60.0;
    };

    if (clip.declickStart && !(clip.hasPrevious && carriesOn(clip.previousStartBeat, clip.previousSourceStartSeconds,
                                                             clip.startBeat, clip.sourceStartSeconds)))
        ramps.inBeats = rampBeats(clip.startBeat, 1.0);

    if (clip.declickEnd && sourceLengthFrames > 0.0 &&
        !(clip.hasNext && carriesOn(clip.startBeat, clip.sourceStartSeconds, endBeat, clip.nextSourceStartSeconds))) {
        const double endFrame = sourcePositionForClipBeat(clip.startBeat, clip.sourceStartSeconds, clip.sourceBpm,
                                                          endBeat, bpm, sampleRate, map);
        if (endFrame < sourceLengthFrames - kClipEdgeFileEndToleranceSeconds * sampleRate)
            ramps.outBeats = rampBeats(endBeat, -1.0);
    }

    // A short clip: two ramps share it, one ramp leaves the other edge's own fade alone.
    if (ramps.inBeats > 0.0 && ramps.outBeats > 0.0) {
        ramps.inBeats = std::min(ramps.inBeats, clip.lengthBeats * 0.5);
        ramps.outBeats = std::min(ramps.outBeats, clip.lengthBeats * 0.5);
    } else {
        ramps.inBeats = std::min(ramps.inBeats, std::max(0.0, clip.lengthBeats - clip.fadeOutBeats));
        ramps.outBeats = std::min(ramps.outBeats, std::max(0.0, clip.lengthBeats - clip.fadeInBeats));
    }
    return ramps;
}

} // namespace synth
