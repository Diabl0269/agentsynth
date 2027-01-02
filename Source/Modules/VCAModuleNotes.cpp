// VCAModuleNotes.cpp -- a poly voice's own Level while notes move the snapshot ring. The class and the voice sum:
// VCAModule.h; the values: docs/modules/snapshots.md.

#include "Modules/VCAModule.h"

// Aims each voice's gain at its own Level, before the sum moves the shared one. In the first such block the voices take
// over the shared gain as it stands. A voice nothing was heard of (no sound, or its envelope at 0) starts its next note
// at the Level it is set to.
void VCAModule::moveOwnGains(const juce::AudioBuffer<float>& buffer, bool gated) {
    const bool seed = !ownGainsLive_;
    ownGainsLive_ = knobsArePerVoice();
    if (!ownGainsLive_)
        return;
    const auto carries = [&](int channel) {
        return channel < buffer.getNumChannels() &&
               hasAnyNonZero(buffer.getReadPointer(channel), buffer.getNumSamples());
    };
    for (int v = 0; v < MAX_VOICES; ++v) {
        auto& gain = ownGains_[(size_t)v];
        if (seed)
            gain = smoothedGain;
        selectKnobVoice(v);
        gain.setTargetValue(knob(*gainParam));
        if (!seed && !voiceHeard_[(size_t)v])
            gain.setCurrentAndTargetValue(knob(*gainParam));
        voiceHeard_[(size_t)v] = (!gated || carries(kPolyCVBase + v)) && (carries(v) || carries(kRightBase + v));
    }
    selectKnobVoice(-1);
}
