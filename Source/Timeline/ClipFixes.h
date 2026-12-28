// The fixes a melody clip can be offered: clean up, octave jumps, key, grid, and back to the take. plan() answers what
// a fix would do and touches nothing, so a lit button, its count, its dashes and the press all read one answer;
// apply() writes a plan into the document inside the caller's undo step. A clip that keeps its hummed take is
// recomputed from it (the order fixes are used in never matters); any other clip is fixed as its notes are.
// docs/timeline/clips.md#fix-clip.
#pragma once

#include "Music/MusicalScale.h"
#include "Timeline/Melody/HumTake.h"
#include "Timeline/MidiFunctions.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace synth {
class TempoMapData;
}

namespace synth::clipfix {

/** Which fixes to use; they always run in this order. */
struct Fixes {
    bool cleanUp = false;
    bool octaves = false;
    bool key = false;
    bool grid = false;
};

inline constexpr Fixes kCleanUp{true, false, false, false};
inline constexpr Fixes kOctaves{false, true, false, false};
inline constexpr Fixes kKey{false, false, true, false};
inline constexpr Fixes kGrid{false, false, false, true};
inline constexpr Fixes kAll{true, true, true, true};

struct Context {
    std::optional<MusicalScale> key;         // the clip's own key, or the song's; none = pitches are kept
    std::function<double(double)> secondsAt; // seconds at a beat of the clip, for what counts as short; may be empty
    double gridAmount = 1.0;                 // how far notes move to the grid
};

/** The context of `clip` in its song: its own key or the song's, and the song's tempo where the clip lies. `tempo` may
 *  be null and must outlive the context. */
Context contextFor(const Clip& clip, const std::optional<MusicalScale>& songKey, const TempoMapData* tempo);

struct Plan {
    std::vector<midifn::Change> changes;         // the clip's notes that change, and nothing else
    std::vector<MidiNote> add;                   // notes that come back
    int skipped = 0;                             // hand-edited notes a take's fix leaves alone
    std::shared_ptr<const melody::HumTake> take; // the take with its new settings; null for a clip without one

    /** Nothing would change on the clip. */
    bool empty() const noexcept { return changes.empty() && add.empty(); }
    int count() const noexcept { return (int)(changes.size() + add.size()); }
};

Plan plan(const Clip& clip, const Fixes& fixes, const Context& context);

/** The first version of a converted clip, as it was sung, hand edits given up. Empty when no take is kept. */
Plan planOriginal(const Clip& clip);

/** Writes `plan` into the clip; true if anything changed. No undo step: wrap the call. */
bool apply(TimelineDoc& doc, ClipId clip, const Plan& plan);

/** The straight grid the notes were most likely played to, in beats: the coarsest of 1/4, 1/8 and 1/16 that keeps
 *  every note on its own step and lies near nearly all of them. Read from the take where one is kept, so a fix never
 *  changes the answer. */
double suitedGrid(const Clip& clip);

/** One note at a time (a legato overlap is allowed): only such clips have octave slips. */
bool isMelody(const Clip& clip);

/** The notes fits are counted on for suggested keys: the take's, or the clip's, strays left out. */
std::vector<melody::CutNote> notesForKeys(const Clip& clip, const Context& context);

} // namespace synth::clipfix
