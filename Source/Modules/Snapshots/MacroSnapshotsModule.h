#pragma once

#include "MacroSnapshots.h"
#include "Modules/ModuleBase.h"

/** "Macro Snapshots" -- the hidden node behind a macro's snapshot map: it has the ring's parameters and its Snap jacks,
    and no sound. Named by synth::Macro::snapshotNode, never on the canvas, never offered or authorable. See
    docs/modules/snapshots.md#one-map-for-a-whole-macro. */
class MacroSnapshotsModule : public ModuleBase {
public:
    MacroSnapshotsModule()
        : ModuleBase("Macro Snapshots", 0, 0, synth::WithSnapshots{}) {
        addSnapshotParameters();
        getSnapshots()->addMacro();
    }

    void prepareToPlay(double sampleRate, int) override { prepareSnapshots(sampleRate); }
    // Nothing to bypass or mute: the jacks were read before this, in ModuleBase::playSnapshots.
    void processModuleBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}

    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    ModuleType getModuleType() const override { return ModuleType::MacroSnapshots; }
    ModulationCategory getModulationCategory() const override { return ModulationCategory::Other; }
    std::vector<ModulationTarget> getModulationTargets() const override { return withSnapTargets({}); }

    int getVisibleInputPortCount() const override { return snapJackCount(); }
    int getVisibleOutputPortCount() const override { return 0; }
    juce::String getInputPortLabel(int i) const override {
        return snapInputLabel(i, 0).value_or(ModuleBase::getInputPortLabel(i));
    }
    LogicalPort mapInputChannel(int raw) const override { return snapInputPort(raw, 0).value_or(LogicalPort{}); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MacroSnapshotsModule)
};
