// Concern: HostedPluginModule's share of module snapshots -- the snapshots move the plugin's own parameters, which come
// and go with the instance. See docs/modules/snapshots.md#a-hosted-plugins-parameters.
#include "HostedPluginModule.h"
#include "Modules/Snapshots/HostedSnapshots.h"
#include "PluginStateCapture.h"

namespace synth {

struct HostedPluginModule::HeldState {
    juce::String encoded;
    HostedSnapshots::StateStamp stamp;
    unsigned capture = 0;
};

// Last in the constructor: the Snap parameters come after every one a saved project already has.
void HostedPluginModule::addHostedSnapshots() {
    addSnapshotParameters();
    auto* snapshots = getSnapshots();
    snapshots->addHosted(std::make_unique<HostedSnapshots>(*snapshots, [this](int index) -> std::atomic<float>* {
        for (int k = 0; k < kMaxModSlots; ++k)
            if (modSlotParamIndex_[(size_t)k].load(std::memory_order_acquire) == index)
                return &modSlotBase_[(size_t)k];
        return nullptr;
    }));
}

HostedSnapshots* HostedPluginModule::hostedSnapshots() const noexcept {
    const auto* snapshots = getSnapshots();
    return snapshots != nullptr ? const_cast<ModuleSnapshots*>(snapshots)->hosted() : nullptr;
}

// Like the card layout and the slots, snapshots belong to the plugin they were made for.
void HostedPluginModule::clearSnapshots() {
    getSnapshots()->setList({});
    getSnapshots()->forgetPluginInMacros();
    hostedSnapshots()->forgetPlugin();
}

// Before the mute and bypass branches, so the blend, its glides and a held value go on as on every other module.
void HostedPluginModule::playHostedSnapshots(juce::AudioPluginInstance& instance, int numSamples) noexcept {
    modSlotDriven_.fill(false);
    auto& snapshots = *getSnapshots();
    auto& blend = snapshots.hosted()->blend();
    auto* share = snapshots.share();
    auto* macroBlend = share != nullptr ? &share->hosted()->blend() : nullptr;
    if (!blend.isActive() && (macroBlend == nullptr || !macroBlend->isActive()))
        return;
    std::array<HostedSnapshotBlend::ModSlot, kMaxModSlots> slots;
    for (size_t k = 0; k < slots.size(); ++k) {
        slots[k].param = modSlotParamIndex_[k].load(std::memory_order_acquire);
        slots[k].base = &modSlotBase_[k];
    }
    // Only one of them moves the plugin; what the other lets go of may be what this one has just taken.
    const bool ownLetGo = blend.adopt(instance, slots);
    if (macroBlend != nullptr) {
        if (macroBlend->adopt(instance, slots))
            blend.lookAgain();
        if (ownLetGo)
            macroBlend->lookAgain();
        macroBlend->process(instance, {}, false, numSamples, slots);
    }
    // Not ModuleSnapshots::currentRing(): with fewer than two snapshots that looks up the ring at rest, under a lock.
    blend.process(instance, snapshots.blend().currentRing(), snapshots.is3D(), numSamples, slots);
    for (size_t k = 0; k < slots.size(); ++k)
        modSlotDriven_[k] = slots[k].driven;
}

void HostedPluginModule::notePluginChanged(bool programChanged) noexcept {
    if (programChanged)
        hostedSnapshots()->noteProgramChanged();
    else
        hostedSnapshots()->noteStateChanged();
}

// What the slot's parameter rests at: the snapshots move the base itself while they drive it.
float HostedPluginModule::modSlotResting(int slot) const {
    const auto& id = modSlotParamIds_[(size_t)slot];
    if (const auto resting = hostedSnapshots()->restingValue(id))
        return *resting;
    if (const auto* share = getSnapshots()->share(); share != nullptr)
        if (const auto resting = share->hosted()->restingValue(id))
            return *resting;
    return modSlotBase_[(size_t)slot].load(std::memory_order_relaxed);
}

// The plugin's state for getExtraState. Its live values move with the ring, so the undo history, which compares, is
// given the last chunk again while nothing else has changed; what it does not hold is what the snapshots put back
// anyway (HostedSnapshots::bind). Anything that is written to a file is always read afresh.
juce::String HostedPluginModule::encodedPluginState(juce::AudioPluginInstance& instance) const {
    const auto read = [&instance] {
        juce::MemoryBlock blob;
        instance.getStateInformation(blob);
        return blob.getSize() > 0 ? blob.toBase64Encoding() : juce::String();
    };
    auto* snapshots = hostedSnapshots();
    const auto* capture = PluginStateCapture::current();
    if (capture == nullptr || !snapshots->isAnyDriving())
        return read();
    if (heldState_ != nullptr) {
        if (heldState_->capture == capture->serial)
            return heldState_->encoded;
        if (capture->policy == PluginStateCapture::Policy::MayHold &&
            snapshots->onlyBlendMovedSince(heldState_->stamp)) {
            heldState_->capture = capture->serial;
            return heldState_->encoded;
        }
    }
    const auto stamp = snapshots->stateStamp(); // before the reading: a change during it counts as later
    heldState_ = std::make_shared<HeldState>(HeldState{read(), stamp, capture->serial});
    return heldState_->encoded;
}

} // namespace synth
