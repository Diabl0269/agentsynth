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

struct RefixResult {
    std::vector<std::size_t> keep; // indices into the clip's notes that stay as they are
    std::vector<MelodyNote> add;   // recomputed notes replacing all the others
    int skipped = 0;               // notes edited or deleted by hand (notes added by hand are kept and counted too)
};

/** The clip's notes moved from take.settings to `settings`. A note differs from what take.settings gives only when
 *  the user changed it; every recomputed note made from the same sung note is then left out. */
RefixResult refixTake(const HumTake& take, const TakeFixSettings& settings, const std::vector<ClipMelodyNote>& clip);

} // namespace synth::melody
