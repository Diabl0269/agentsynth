#pragma once

// The parameters a module card shows, in the order it shows them: what the focus bank's knobs and a control surface's
// module settings both run (docs/control/midi-remote.md#focus-bank).

#include "UI/Graph/PickTargetOverlay/PickCandidate.h"

#include <vector>

class ModuleComponent;

namespace synth::midi {

std::vector<synth::ui::PickCandidate> eligibleOnCardParameters(ModuleComponent& card);

} // namespace synth::midi
