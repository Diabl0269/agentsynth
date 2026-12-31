#pragma once

#include "ClashDetector.h"
#include "ClashPlace.h"
#include <vector>

namespace synth {

class TempoMapData;

/** One reading of every scanned channel: the stretch of the song its analysis window heard. */
struct ScanHop {
    double startBeat = 0.0, centreBeat = 0.0, endBeat = 0.0;
    double windowSeconds = 0.0; // the length of that stretch
    double stepSeconds = 0.0;   // since the reading before
};

/** Pure: the places where two channels clash, in song order. `edited` and `other` hold one entry per hop; a hop missing
 *  from either is not judged. */
std::vector<ClashPlace> findClashPlaces(const std::vector<BandLevels>& edited, const std::vector<BandLevels>& other,
                                        const std::vector<ScanHop>& hops, const TempoMapData& map,
                                        const ClashSettings& settings = {});

} // namespace synth
