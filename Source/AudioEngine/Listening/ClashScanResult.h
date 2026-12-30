#pragma once

#include "ClashPlaces.h"
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace synth {

/** The levels of a whole song, one row per listen point that was heard. */
struct ScanReadings {
    std::vector<ScanHop> hops;
    std::vector<std::vector<BandLevels>> levels; // per listen point, one entry per hop
    std::shared_ptr<const TempoMapData> map;     // the song's own as it was scanned; null only when nothing was
    double endBeat = 0.0;                        // where the song ends
    int streamDropouts = 0;                      // blocks an audio clip's file was too slow for
};

/** A finished scan. Data only: it outlives the EQ, the tracks and the graph it was taken from. */
struct ClashScanResult {
    ScanReadings readings;
    std::map<juce::String, std::size_t> eqPoints;    // EQ uuid -> the point its Compare hears for this EQ's own channel
    std::map<juce::String, std::size_t> stripPoints; // channel strip uuid -> its point
    /** The points of channels another channel's solo kept out of the mix: they count as silent. */
    std::set<std::size_t> silencedPoints;

    bool hasEq(const juce::String& eqUuid) const { return eqPoints.count(eqUuid) != 0; }
    /** False when the point was never heard, or stayed silent for the whole song. */
    bool sounded(const std::map<juce::String, std::size_t>& points, const juce::String& uuid) const;
    /** Where the two clash, in song order; empty when either was not scanned. */
    std::vector<ClashPlace> placesFor(const juce::String& eqUuid, const juce::String& stripUuid) const;
};

} // namespace synth
