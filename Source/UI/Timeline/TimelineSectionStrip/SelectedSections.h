#pragma once

// The section strip's selection for a file that needs nothing else of the strip, whose own header reaches many files.

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <vector>

namespace synth::ui {
class TimelineSectionStrip;

/** TimelineSectionStrip::getSelectedPlacements(): the selected section blocks. */
std::vector<synth::PlacementId> selectedSections(const TimelineSectionStrip& strip);

} // namespace synth::ui
