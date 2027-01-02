// FilterModuleNotes.cpp -- a poly voice's own cutoff, resonance, drive and key track while notes move the snapshot
// ring, for the ladder and Notch types. The class and the voice loop: FilterModule.h; the values:
// docs/modules/snapshots.md.

#include "Modules/FilterModule.h"

// Before the shared smoothers move, so that a voice's block runs exactly as it would on shared knobs with its values:
// cutoff, resonance and key track as the block starts, drive ramped across it. In the first such block the voices take
// over the shared smoothers as they stand; a voice that was silent has nothing to glide from.
void FilterModule::moveOwnTones(const juce::AudioBuffer<float>& buffer, int numSamples) {
    const bool seed = !ownTonesLive_;
    ownTonesLive_ = knobsArePerVoice() && polyParam->get();
    if (!ownTonesLive_)
        return;
    const auto midBlock = [&](int channel) {
        return channel < buffer.getNumChannels() ? buffer.getReadPointer(channel)[std::min(numSamples, kMaxBlock) / 2]
                                                 : 0.0f;
    };
    const float cutoffCv = juce::jlimit(-1.0f, 1.0f, midBlock(cvChannelFor(0, true)));
    const float resonanceCv = juce::jlimit(-1.0f, 1.0f, midBlock(cvChannelFor(1, true)));
    const float driveCable = juce::jlimit(-1.0f, 1.0f, blockCV(buffer, cvChannelFor(2, true)));
    const float keyTrackCv = blockCV(buffer, kKeyTrackCVChannel);
    const auto move = [](juce::SmoothedValue<float>& smoother, float target, bool jump) {
        if (jump)
            smoother.setCurrentAndTargetValue(target);
        else
            smoother.setTargetValue(target);
    };
    for (int v = 0; v < kNumVoices; ++v) {
        auto& own = ownTones_[(size_t)v];
        if (seed) {
            own.cutoff = smoothedCutoff;
            own.resonanceKnob = smoothedResonance;
            own.drive = smoothedDrive;
            own.keyTrack = smoothedKeyTrack;
        }
        selectKnobVoice(v);
        const bool wasSilent = ladderIdle[0][v] && ladderIdle[1][v];
        move(own.cutoff, knob(*cutoffParam), wasSilent);
        move(own.resonanceKnob, knob(*resonanceParam), wasSilent);
        move(own.drive, knob(*driveParam), wasSilent);
        move(own.keyTrack, 0.01f * modulateNormalised(*keyTrackParam, knob(*keyTrackParam), keyTrackCv), wasSilent);

        const float swept = juce::jlimit(20.0f, 20000.0f, sweepCutoff(own.cutoff.getCurrentValue(), cutoffCv));
        own.cutoffHz = keyTrackedCutoff(swept, own.keyTrack.getCurrentValue(), blockEndPitch(buffer, v));
        own.resonance = juce::jlimit(0.0f, 1.0f, own.resonanceKnob.getCurrentValue() + resonanceCv);
        own.driveStart = juce::jlimit(1.0f, 10.0f, own.drive.getCurrentValue() + 9.0f * driveCable);
        own.cutoff.skip(numSamples);
        own.resonanceKnob.skip(numSamples);
        own.drive.skip(numSamples);
        own.keyTrack.skip(numSamples);
        own.driveEnd = juce::jlimit(1.0f, 10.0f, own.drive.getCurrentValue() + 9.0f * driveCable);
    }
    selectKnobVoice(-1);
}

void FilterModule::driveOwnTones(juce::AudioBuffer<float>& buffer, int numSamples) {
    for (int v = 0; v < kNumVoices; ++v) {
        std::array<float*, synth::CustomFilterEngine::kMaxChannels> channels{};
        for (int leg = 0; leg < kLegCount; ++leg)
            if (const int ch = legBaseChannel(leg) + v;
                ch < buffer.getNumChannels() && buffer.getRMSLevel(ch, 0, numSamples) >= 1e-6f)
                channels[(size_t)(leg * kNumVoices + v)] = buffer.getWritePointer(ch);
        const auto& own = ownTones_[(size_t)v];
        customEngine.processLadderDrive(channels.data(), (int)channels.size(), numSamples, own.driveStart,
                                        own.driveEnd);
    }
}

const synth::MorphNoteDots* FilterModule::getCustomNoteDots() const {
    const bool plays = filterTypeParam->getIndex() == kCustomTypeIndex && !isBypassed() && !isMuted();
    return plays ? &customEngine.noteDots() : nullptr;
}
