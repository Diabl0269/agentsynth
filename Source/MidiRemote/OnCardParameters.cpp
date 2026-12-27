#include "MidiRemote/OnCardParameters.h"

#include "UI/Graph/ModuleComponent/ModuleComponent.h"

namespace synth::midi {

// Registry order (collectPickCandidates' own contract) IS on-card order; keep only a parameter candidate whose control
// is actually showing. isShowing() also needs a native peer, which a headless test host never has
// (PickTargetOverlay.cpp's own comment); this checks the candidate's own isVisible() flag instead of walking the whole
// ancestor chain -- addAndMakeVisible() sets it on every learnable control at creation, and a card's own internal
// show/hide toggles (a collapsed section, a hidden tab) already clear it directly on that control.
std::vector<synth::ui::PickCandidate> eligibleOnCardParameters(ModuleComponent& card) {
    std::vector<synth::ui::PickCandidate> candidates;
    card.collectPickCandidates(candidates);
    std::vector<synth::ui::PickCandidate> eligible;
    for (auto& candidate : candidates) {
        if (candidate.target.kind != PickTarget::Kind::parameter)
            continue;
        auto* component = candidate.component.getComponent();
        if (component != nullptr && component->isVisible())
            eligible.push_back(candidate);
    }
    return eligible;
}

} // namespace synth::midi
