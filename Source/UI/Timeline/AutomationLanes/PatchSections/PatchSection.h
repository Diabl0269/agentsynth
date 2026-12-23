#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <juce_core/juce_core.h>
#include <vector>

namespace synth::ui {

/** One heading of the timeline's Patch section: the lanes of modules no track plays, grouped by where the module sits.
 *  Derived from the live graph at draw time, never saved. */
struct PatchSection {
    enum class Kind { Voice, Shared, Bus };
    Kind kind = Kind::Voice;
    juce::String key; // the heading's identity (its fold and focus), stable across renames
    juce::String name;
    juce::StringArray chain; // the card names of the modules under this heading
    juce::StringArray users; // Shared only: the tracks and voices that play those modules
    std::vector<synth::LaneId> lanes;

    bool operator==(const PatchSection& other) const {
        return kind == other.kind && key == other.key && name == other.name && chain == other.chain &&
               users == other.users && lanes == other.lanes;
    }
};

} // namespace synth::ui
