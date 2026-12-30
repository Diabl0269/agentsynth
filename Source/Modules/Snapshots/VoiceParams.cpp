#include "VoiceParams.h"

#include "ModuleSnapshots.h"
#include "SnapshotVoices.h"

namespace synth {

void VoiceParams::begin(const ModuleSnapshots* snapshots) noexcept {
    snapshots_ = snapshots;
    voices_ = snapshots != nullptr ? snapshots->playingVoices() : nullptr;
    voice_ = -1;
}

bool VoiceParams::isDriven(const juce::AudioProcessorParameter& p) const noexcept {
    const int slot = snapshots_->slotOf(p);
    return slot >= 0 && voices_->drives(slot);
}

float VoiceParams::own(const juce::AudioProcessorParameter& p) const noexcept {
    return voices_->value(snapshots_->slotOf(p), voice_);
}

} // namespace synth
