#include "TakePlacement.h"
#include "Transport/TempoMap.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace synth {

TakePlacement computeTakePlacement(const TakePlacementInput& input) noexcept {
    TakePlacement out;

    if (input.takeLengthSamples <= 0)
        return out; // nothing was recorded: no clip, no undo step

    // Defensive defaults rather than a division by zero: a take is always bounded by the transport
    // it was recorded against, and a nonsense rate/tempo means we no longer know what that was.
    const double sampleRate = input.sampleRate > 0.0 ? input.sampleRate : 44100.0;
    const double bpm = input.bpm > 0.0 ? input.bpm : 120.0;
    const double samplesPerBeat = 60.0 * sampleRate / bpm;

    const auto* map = input.tempoMap != nullptr && input.tempoMap->hasTempoChanges() ? input.tempoMap : nullptr;
    const double punchSamples =
        map != nullptr ? map->secondsFromBeat(input.punchInBeat) * sampleRate : input.punchInBeat * samplesPerBeat;
    const std::int64_t punchSample = std::max((std::int64_t)0, (std::int64_t)std::llround(punchSamples));
    // The window may not run past the punch-out: the samples up to it are all the clip may hold.
    std::int64_t lastSample = std::numeric_limits<std::int64_t>::max();
    if (std::isfinite(input.punchOutBeat)) {
        const double outSamples = map != nullptr ? map->secondsFromBeat(input.punchOutBeat) * sampleRate
                                                 : input.punchOutBeat * samplesPerBeat;
        lastSample = std::max((std::int64_t)0, (std::int64_t)std::llround(outSamples));
    }

    if (!input.captureStartValid) {
        // No anchor: the tap never captured a block under a transport playhead. Fall back to the
        // legacy placement — the punch beat, untrimmed — which is the best answer available
        // without knowing where frame 0 actually sits.
        out.clipStartSample = punchSample;
        out.trimFrames = 0;
        out.lengthFrames = std::min(input.takeLengthSamples, lastSample - punchSample);
        if (out.lengthFrames <= 0)
            return {}; // the whole take sits at or after the punch-out
        out.hasContent = true;
    } else {
        // Where the take's frame 0 was PLAYED, as opposed to captured. See TakePlacement.h.
        const std::int64_t playedStartSample = input.captureStartTimelineSample +
                                               (std::int64_t)input.captureStartBlockOffset -
                                               (std::int64_t)input.recordingLatencySamples;

        out.clipStartSample = std::max({punchSample, playedStartSample, (std::int64_t)0});
        out.trimFrames = out.clipStartSample - playedStartSample;
        if (out.trimFrames >= input.takeLengthSamples)
            return out; // the take ended before its own punch: all pre-roll, nothing to commit

        out.lengthFrames = std::min(input.takeLengthSamples - out.trimFrames, lastSample - out.clipStartSample);
        if (out.lengthFrames <= 0)
            return {}; // the take only began at or after the punch-out: nothing of it is inside the range
        out.hasContent = true;
    }

    const auto beatAt = [&](std::int64_t sample) {
        return map != nullptr ? map->beatFromSeconds((double)sample / sampleRate) : (double)sample / samplesPerBeat;
    };
    out.clipStartBeat = beatAt(out.clipStartSample);
    const double lengthBeats = map != nullptr ? beatAt(out.clipStartSample + out.lengthFrames) - out.clipStartBeat
                                              : (double)out.lengthFrames / samplesPerBeat;
    out.clipLengthBeats = std::max(lengthBeats, input.minClipLengthBeats);
    out.sourceStartSeconds = (double)out.trimFrames / sampleRate;
    return out;
}

} // namespace synth
