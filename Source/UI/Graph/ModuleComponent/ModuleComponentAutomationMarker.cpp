// ModuleComponentAutomationMarker.cpp
//
// The "this knob has an automation lane" marker on a card (docs/layout/module-card.md#automated-marker). Mirrors the
// MIDI-mapped badge: the card asks the host ONCE per tick (owner.onQueryAutomatedParamsForNode) which of its
// parameters are automated, every registered control moves its marker fade towards the answer, and the card repaints
// only while a fade is running. The control's tooltip gains an "Automated: <name>" line and its screen-reader
// description says "Automated" for as long as the lane exists.

#include "ModuleComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"

void ModuleComponent::refreshAutomatedMarkers() {
    if (module == nullptr || !owner.onQueryAutomatedParamsForNode)
        return;
    const double now = synth::ui::AutomatedMarkerFade::nowMs();
    const auto automated = owner.onQueryAutomatedParamsForNode(nodeId);
    const bool changed = midiLearnableRegistry_->refreshAutomated(automated, now, synth::ui::prefersReducedMotion());
    if (!changed)
        return;
    // Repaint the markers' own corners on every frame of the fade (one frame source per card, made on first use);
    // the last frame repaints once more as the fade lands.
    if (automatedTicker_ == nullptr)
        automatedTicker_ = std::make_unique<synth::ui::AutomatedMarkerTicker>(*this);
    juce::Component::SafePointer<ModuleComponent> safeThis(this);
    const auto repaintMarkers = [safeThis] {
        if (safeThis != nullptr)
            safeThis->midiLearnableRegistry_->repaintAutomated(*safeThis);
    };
    repaintMarkers();
    automatedTicker_->run(repaintMarkers);
}

void ModuleComponent::paintAutomatedMarkers(juce::Graphics& g) { midiLearnableRegistry_->paintAutomated(g, *this); }
