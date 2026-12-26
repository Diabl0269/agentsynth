// The keys a kept take could be in, best first, with how many of its notes each one holds. Pure.
#pragma once

#include "Timeline/Melody/HumTake.h"

#include <vector>

namespace synth::melody {

struct TakeKey {
    MusicalScale key;
    int fitting = 0; // the take's notes that are in the key
    int total = 0;
};

/** Major and natural minor keys by detectKey's fit, best first; of keys with the same notes only the better one is
 *  listed. The first is detectHumKey's. Empty when the take has no notes. */
std::vector<TakeKey> rankTakeKeys(const std::vector<CutNote>& notes);

} // namespace synth::melody
