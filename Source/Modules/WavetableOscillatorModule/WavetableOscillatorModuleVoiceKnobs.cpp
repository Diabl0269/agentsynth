// WavetableOscillatorModuleVoiceKnobs.cpp -- the knobs as the audio thread reads them for one voice, and a voice's own
// glides and unison mix while notes move the snapshot ring. The class: WavetableOscillatorModule.h; the voice loop:
// processPolyMode in WavetableOscillatorModule.cpp; the values: docs/modules/snapshots.md.

#include "WavetableOscillatorModule.h"

const WavetableOscillatorModule::Wavetable* WavetableOscillatorModule::audioTable() const {
    const int choice = knob(*tableParam);
    if (choice == kLoadedTableChoice)
        return audioLoadedTable != nullptr ? audioLoadedTable.get() : builtInTables()[0].get();
    return builtInTables()[(size_t)juce::jlimit(0, kNumBuiltIns - 1, choice)].get();
}

float WavetableOscillatorModule::tunedFrequency(float baseHz) const {
    const float semis = (float)knob(*octaveParam) * 12.0f + (float)knob(*coarseParam) + knob(*fineParam) / 100.0f;
    return semis != 0.0f ? baseHz * std::pow(2.0f, semis / 12.0f) : baseHz;
}

// In the first block with knobs of their own, the voices take over the shared glides as they stand, so the sound
// carries on without a step.
void WavetableOscillatorModule::seedOwnKnobs() {
    if (ownKnobsLive_)
        return;
    ownKnobsLive_ = true;
    for (auto& own : ownKnobs_)
        own = {smoothedPosition, smoothedLevel, smoothedWarp, smoothedSub, smoothedPan, smoothedFm, unisonMix};
}

void WavetableOscillatorModule::swapGlides(int voice) {
    auto& own = ownKnobs_[(size_t)voice];
    std::swap(smoothedPosition, own.position);
    std::swap(smoothedLevel, own.level);
    std::swap(smoothedWarp, own.warp);
    std::swap(smoothedSub, own.sub);
    std::swap(smoothedPan, own.pan);
    std::swap(smoothedFm, own.fm);
    std::swap(unisonMix, own.mix);
}

// Refills the ramps and the block's settings from the voice's own knobs; the voice stays selected, so its restart and
// tuning read them too. A voice that starts from silence has nothing to glide from. A Unison cable holds one count for
// every voice, as it does without snapshots.
WavetableOscillatorModule::BlockSettings WavetableOscillatorModule::playOwnKnobs(int voice, int cacheLen,
                                                                                 int numSamples) {
    selectKnobVoice(voice);
    swapGlides(voice);
    if (!voices[voice].active) {
        smoothedPosition.setCurrentAndTargetValue(knob(*positionParam));
        smoothedLevel.setCurrentAndTargetValue(levelParam->get());
        smoothedWarp.setCurrentAndTargetValue(knob(*warpAmountParam));
        smoothedSub.setCurrentAndTargetValue(knob(*subLevelParam));
        smoothedPan.setCurrentAndTargetValue(knob(*panParam));
        smoothedFm.setCurrentAndTargetValue(knob(*fmAmountParam));
        unisonMix.primed = false;
    }
    unisonNow_ = heldUnison_ >= 0 ? heldUnison_ : juce::jlimit(1, MAX_UNISON, knob(*unisonParam));
    fillParameterRamps(cacheLen);
    const auto settings = gatherBlockSettings(numSamples);
    swapGlides(voice);
    return settings;
}
