#pragma once

#include <juce_core/juce_core.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::planrevert {

// Concern: taking an applied edit plan back, or putting it back, as a three-way merge over project snapshots.
// The pure half: no UI, no engine. The service captures the snapshots around an apply and applies the result.

/** Everything an edit plan can change in the live project, as the JSON each part saves itself as. */
struct PlanSnapshot {
    juce::var graph;    // AIStateMapper::graphToJSON
    juce::var timeline; // TimelineDoc::toVar
    juce::var macros;   // MacroSet::toVar; void when the host has none
    double tempo = 120.0;
    juce::var songKey; // the packed song key (int), or void for none

    // One var holding the four parts, so the generic revert walks them together.
    juce::var asVar() const;
    static PlanSnapshot fromVar(const juce::var& whole);
};

/** A setting the user changed by hand after the plan changed it too: `part` and `setting` word the question. */
struct Conflict {
    juce::String part, setting;
};
/** The `setting` of a conflict about a part the plan added and the user then edited. */
inline constexpr const char* kWholePart = "the part itself";

/** Undoes the change `before -> after` inside `current`, leaving what the plan never touched as it is.
 *  Wherever `current` still holds the plan's value the old value returns; where the user moved a setting the plan
 *  also changed, `keepMine` keeps theirs and otherwise the old value wins, and each such place is appended to
 *  `conflicts`. Elements the plan added go, elements it removed come back (graph nodes keep their ids: they return
 *  with their snapshot "id" and "uuid", which AIStateMapper::applySnapshotPreservingNodes adopts). Putting a plan
 *  back is the same call with `before` and `after` swapped and `keepMine` false. */
juce::var revert(const juce::var& before, const juce::var& after, const juce::var& current, bool keepMine,
                 std::vector<Conflict>* conflicts = nullptr);

/** Where a card stands against the project: `applied` while the plan's values are all in place, `undone` once none
 *  are, `changed` in between (some taken back or moved by hand). */
enum class PlanState { applied, undone, changed, elsewhere };
PlanState stateOf(const juce::var& before, const juce::var& after, const juce::var& current);

/** True when both hold the same JSON (objects and arrays compared by content, numbers by value). */
bool sameVar(const juce::var& a, const juce::var& b);

} // namespace synth::planrevert
