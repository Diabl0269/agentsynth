#include "ClashScanResult.h"

#include <algorithm>

namespace synth {

bool ClashScanResult::sounded(const std::map<juce::String, std::size_t>& points, const juce::String& uuid) const {
    const auto found = points.find(uuid);
    if (found == points.end() || silencedPoints.count(found->second) != 0)
        return false;
    // Below the detector's own floor nothing can clash, so that is what silent means here.
    const float floorDb = ClashSettings{}.floorDb;
    const auto& levels = readings.levels[found->second];
    return std::any_of(levels.begin(), levels.end(), [floorDb](const BandLevels& hop) {
        return std::any_of(hop.db.begin(), hop.db.end(), [floorDb](float db) { return db > floorDb; });
    });
}

std::vector<ClashPlace> ClashScanResult::placesFor(const juce::String& eqUuid, const juce::String& stripUuid) const {
    const auto eq = eqPoints.find(eqUuid);
    const auto strip = stripPoints.find(stripUuid);
    if (eq == eqPoints.end() || strip == stripPoints.end() || eq->second == strip->second ||
        silencedPoints.count(eq->second) != 0 || silencedPoints.count(strip->second) != 0)
        return {};
    return findClashPlaces(readings.levels[eq->second], readings.levels[strip->second], readings.hops, *readings.map);
}

} // namespace synth
