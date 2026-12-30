// ADSRModuleNotes.cpp -- a poly voice's own envelope while notes move the snapshot ring. The class and the voice loop:
// ADSRModule.h; the values: docs/modules/snapshots.md.

#include "Modules/ADSRModule.h"

// Every voice's stages, threshold and velocity amount for this block, cables in. Sustain and Velocity are levels, so
// they glide as the shared ones do; in the first such block they take over the shared smoothers as they stand, and an
// idle voice has nothing to glide from.
void ADSRModule::moveOwnEnvelopes(const juce::AudioBuffer<float>& buffer, bool perNote) {
    const bool seed = perNote && !ownEnvelopesLive_;
    ownEnvelopesLive_ = perNote;
    if (!perNote)
        return;
    const double bpm = lastSeenBpm.load(std::memory_order_relaxed);
    const float sustainCv = blockCV(buffer, kSustainChannel);
    const float velocityCv = blockCV(buffer, kVelocityChannel);
    for (int v = 0; v < MAX_VOICES; ++v) {
        auto& own = ownEnvelopes_[(size_t)v];
        if (seed) {
            own.sustain = smoothedSustain;
            own.velocity = smoothedVelocity;
        }
        selectKnobVoice(v);
        const auto times = stageTimes(buffer, bpm);
        own.stages = makeParameters(times.attack, times.hold, times.decay, 0.0f, times.release, knob(*attackCurveParam),
                                    knob(*decayCurveParam), knob(*releaseCurveParam));
        own.threshold = knob(*thresholdParam);
        own.sustain.setTargetValue(modulateNormalised(*sustainParam, knob(*sustainParam), sustainCv));
        own.velocity.setTargetValue(0.01f * modulateNormalised(*velocityParam, knob(*velocityParam), velocityCv));
        if (envelopes[v].getStage() == synth::EnvelopeStage::Idle) {
            own.sustain.setCurrentAndTargetValue(own.sustain.getTargetValue());
            own.velocity.setCurrentAndTargetValue(own.velocity.getTargetValue());
        }
    }
    selectKnobVoice(-1);
}
