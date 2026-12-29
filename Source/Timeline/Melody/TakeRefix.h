// Changing a kept take's fixes on a clip the user may have edited: notes edited by hand are left alone and counted,
// the rest are recomputed from the take. Pure.
#pragma once

#include "Timeline/Melody/TakeFixes.h"

#include <cstddef>
#include <vector>

namespace synth::melody {

/** A note now on the clip. `touched` marks one changed in a way MelodyNote cannot show (muted, say). */
struct ClipMelodyNote {
    MelodyNote note;
    bool touched = false;
};

/** A clip note and what it becomes, which may be the same. */
struct NoteMove {
    std::size_t clip = 0; // index into the clip's notes
    MelodyNote to{};
};

struct RefixResult {
    std::vector<std::size_t> keep; // hand-edited clip notes, which stay as they are
    std::vector<NoteMove> moves;   // clip notes that stay the same note at a recomputed place
    std::vector<std::size_t> gone; // clip notes the settings no longer give (cleaned up, or joined to another)
    std::vector<MelodyNote> fresh; // recomputed notes with no note on the clip (cleaned up before, now back)
    int skipped = 0;               // notes edited or deleted by hand (notes added by hand are kept and counted too)
};

/** The clip's notes moved from take.settings to `settings`. A note differs from what take.settings gives only when
 *  the user changed it; every recomputed note made from the same sung note is then left out. A velocity set by hand is
 *  kept and does not hold its note back. */
RefixResult refixTake(const HumTake& take, const TakeFixSettings& settings, const std::vector<ClipMelodyNote>& clip);

/** Like refixTake, but edits made by hand are given up too: the clip ends as exactly what `settings` gives. */
RefixResult restoreTake(const HumTake& take, const TakeFixSettings& settings, const std::vector<ClipMelodyNote>& clip);

} // namespace synth::melody
