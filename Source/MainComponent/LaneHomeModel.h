#pragma once

#include "Timeline/TrackOwnership.h"
#include <functional>
#include <juce_core/juce_core.h>
#include <map>
#include <utility>
#include <vector>

class AudioEngine;

namespace synth {

class MacroSet;
namespace ui {
struct PatchSection;
}

/** Where each module's automation lanes belong in the live document: the input of resolveLaneHomes built from the
 *  graph, the macros and the tracks, and the lane moves that follow from it (docs/timeline/automation.md). */
class LaneHomeModel {
public:
    /** All three must outlive this. */
    LaneHomeModel(AudioEngine& engine, TimelineDoc& doc, const MacroSet& macros);

    struct Resolved {
        std::map<juce::String, NodeHome> homes;               // by node uuid
        std::vector<std::pair<TrackId, juce::String>> starts; // what NodeHome::trackStartIndices indexes
    };
    Resolved resolve() const;

    /** The nodes whose lanes belong on a track, by node uuid. */
    std::map<juce::String, TrackId> trackHomes() const;

    /** Which track plays each node by its cables alone: groups ignored, a node two tracks reach absent. */
    std::map<juce::String, TrackId> cableOwners() const;

    /** The track a new lane for `nodeUuid` goes on: its module's, else the Automation track (made on first use).
     *  Call inside the caller's mutation. Invalid only at kMaxTracks. */
    TrackId trackForNewLane(const juce::String& nodeUuid);

    /** The Patch section's headings, in the order they are drawn: every lane on the Automation track by its home. */
    std::vector<ui::PatchSection> patchSections() const;

    /** For each lane on a track whose module other tracks use too: their names, comma separated. */
    std::map<LaneId, juce::String> sharedLaneUsers() const;

    /** Puts the lanes on the Automation track where their modules sit; an emptied Automation track goes. A lane on any
     *  other track stays. For a load and an AI batch. */
    void moveUnassignedLanesHome();

    /** Call before a graph or macro edit, with the macros as they were (void: as they are): the returned closure moves
     *  the lanes of the modules whose home the edit changed, and no others. */
    std::function<void()> prepareRehome(const juce::var& macrosBefore);

private:
    using Destinations = std::map<juce::String, TrackId>; // invalid id: the Automation track
    using LaneFilter = std::function<bool(const Track&, const juce::String& nodeUuid)>;
    OwnershipGraph graphInput(const MacroSet& macros) const;
    std::vector<std::pair<TrackId, juce::String>> trackStarts() const;
    Destinations destinations(const MacroSet& macros) const;
    TrackId automationTrack();
    void moveLanes(const LaneFilter& shouldMove, const Destinations& destinations);

    AudioEngine& engine_;
    TimelineDoc& doc_;
    const MacroSet& macros_;
};

} // namespace synth
