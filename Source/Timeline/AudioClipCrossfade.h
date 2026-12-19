// AudioClipCrossfade.h
//
// The automatic crossfade where two audio clips on one track overlap. Pure and header-only, shared by
// TimelineSnapshot::buildFrom (what plays) and the clip lane's fade painting (what is drawn), so the picture and the
// sound read the same numbers. The clips' stored fades are never written: this only RAISES the effective fade of the
// two clips that meet, for the length of the overlap.
//
// The rule (a partial overlap only): an earlier clip `e` and a later clip `l` with e.start < l.start < e.end < l.end.
// The overlap is [l.start, e.end); `l` fades in over it and `e` fades out over it, both linear, so the two gains sum to
// one all the way through. A clip that lies wholly inside another, or starts at the same beat, has no meeting edge and
// gets no crossfade (it just sums, as overlapping clips always did). A longer stored fade is kept, with its own curve;
// where the crossfade wins, that side plays straight (curve 0), so the two gains still sum to one.
#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace synth {

struct CrossfadeSpan {
    double startBeat = 0.0;
    double lengthBeats = 0.0;
    bool active = true; // false: a muted or empty clip, which neither fades nor is faded against
};

struct CrossfadeFades {
    double fadeInBeats = 0.0;
    double fadeOutBeats = 0.0;
    double fadeInCurve = 0.0; // synth::fadeCurveGain's curve, -1..1; 0 = straight
    double fadeOutCurve = 0.0;
};

// The length of the crossfade between `earlier` and `later`, or 0 when they do not meet in a partial overlap.
inline double crossfadeOverlapBeats(const CrossfadeSpan& earlier, const CrossfadeSpan& later) noexcept {
    if (!earlier.active || !later.active)
        return 0.0;
    const double earlierEnd = earlier.startBeat + earlier.lengthBeats;
    const double laterEnd = later.startBeat + later.lengthBeats;
    if (!(earlier.startBeat < later.startBeat) || !(later.startBeat < earlierEnd) || !(earlierEnd < laterEnd))
        return 0.0;
    return earlierEnd - later.startBeat;
}

// A clip's `own` fades raised to a crossfade of `inBeats` / `outBeats`: where the crossfade is longer it wins and plays
// straight; a longer own fade keeps its length and curve. The painter calls this with a drag's values, the snapshot
// (through crossfadedFades) with the stored or previewed ones, so both read the same rule.
inline CrossfadeFades raisedFades(CrossfadeFades own, double inBeats, double outBeats) noexcept {
    if (inBeats > own.fadeInBeats) {
        own.fadeInBeats = inBeats;
        own.fadeInCurve = 0.0;
    }
    if (outBeats > own.fadeOutBeats) {
        own.fadeOutBeats = outBeats;
        own.fadeOutCurve = 0.0;
    }
    return own;
}

// The effective fades of every clip of one track: its own `own` fades, raised by each crossfade it takes part in.
// `spans` and `own` are parallel and sorted by start beat, as a track's clips are.
inline std::vector<CrossfadeFades> crossfadedFades(const std::vector<CrossfadeSpan>& spans,
                                                   const std::vector<CrossfadeFades>& own) {
    std::vector<CrossfadeFades> out = own;
    out.resize(spans.size());
    for (std::size_t i = 0; i < spans.size(); ++i)
        for (std::size_t j = i + 1; j < spans.size(); ++j) {
            if (spans[j].startBeat >= spans[i].startBeat + spans[i].lengthBeats)
                break; // sorted by start: nothing later reaches back into clip i
            const double overlap = crossfadeOverlapBeats(spans[i], spans[j]);
            if (overlap <= 0.0)
                continue;
            out[i] = raisedFades(out[i], 0.0, overlap);
            out[j] = raisedFades(out[j], overlap, 0.0);
        }
    return out;
}

} // namespace synth
