#pragma once

#include "PlanPlacement.h"
#include "PlanRevert.h"
#include <vector>

namespace synth::planedits {

// Concern: what the user changed in the project between two snapshots, and whether an edit plan depends on it. Pure: no
// UI, no engine.

/** One changed thing, named as the canvas and the track list name it ("Filter 2", "Bass", "the tempo"). */
struct Edit {
    enum class How { changed, deleted, added };
    juce::String name;
    How how = How::changed;
    bool lost = false; // a module the plan itself changes, and it is gone
};

/** Everything that changed in the sound or the tracks. Moving or restyling a card, selection, zoom, transport and a
 *  value an automation lane drives are no change. */
std::vector<Edit> editsBetween(const planrevert::PlanSnapshot& seen, const planrevert::PlanSnapshot& now);

/** The part of editsBetween() that `plan` names or needs. `merge` false (the plan replaces the patch) makes every
 *  changed module count, because the plan would wipe the change. With `placed` (where the plan's new parts go) the
 *  tracks are the ones that variant writes to: "Merge into Drums" needs Drums, a second track does not. */
std::vector<Edit> editsThatMatter(const planrevert::PlanSnapshot& seen, const planrevert::PlanSnapshot& now,
                                  const juce::var& plan, bool merge, const planplace::Placement* placed = nullptr);

/** "Filter", "Filter and 2 more". A deleted thing is named first. */
juce::String nameList(const std::vector<Edit>& edits);

/** Every one of `edits` is something the user deleted. */
bool onlyDeleted(const std::vector<Edit>& edits);

} // namespace synth::planedits
