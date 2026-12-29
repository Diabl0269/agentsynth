#pragma once

#include "Timeline/DrumDensity.h"
#include <atomic>
#include <juce_core/juce_core.h>

namespace synth {

/** The Drum Kit card's Density and Variation as the clips that play the kit hear them, cables included. The kit's audio
 *  callback writes them each block and every Track In linked to the kit reads them at the start of its own, so a turn
 *  arrives one block late, live and in a render alike. Not clamped here: the reader adds the clip's own setting
 *  first. */
struct DrumClipControls final : juce::ReferenceCountedObject {
    using Ptr = juce::ReferenceCountedObjectPtr<DrumClipControls>;

    std::atomic<float> density{(float)kDrumDensityAsDrawn}; ///< the default moves nothing
    std::atomic<float> variation{0.0f};
};

} // namespace synth
