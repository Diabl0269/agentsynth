#pragma once

// A Sampler layout saved while Start and End were knobs, read for the card that draws them as handles on the wave.

#include "Modules/CardLayout.h"

namespace synth {

/** `layout` saved against the Sampler's revision 5 default, carried to `revision`: a 560 px width step becomes
 *  420 px, and sections left as they were take `current`'s. A layout of another basis or type comes back unchanged. */
CardLayout upgradeSamplerRegionKnobs(CardLayout layout, const CardLayout& current, int revision);

} // namespace synth
