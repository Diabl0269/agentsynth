#pragma once

#include "Modules/DrumSequencer/DrumSequencerModule.h"
#include "Timeline/PatternCopy/DrumPatternCopy.h"
#include <juce_audio_processors/juce_audio_processors.h>

// A sequencer card's settings as they are set, a cable's push left out: what both directions of a pattern copy read
// (MainComponentSequencerClips). Message thread.
namespace sequencer_card {

inline float valueOf(juce::AudioProcessor& module, const char* id) {
    const auto* param = findParameterByID(&module, id);
    return param != nullptr ? param->convertFrom0to1(param->getValue()) : 0.0f;
}

/** The pattern picked on the card, from 0. */
inline int pickedPattern(synth::DrumSequencerModule& module) {
    return juce::jlimit(0, synth::kDrumSequencerPatterns - 1,
                        juce::roundToInt(valueOf(module, synth::drum_sequencer_ids::kPattern)) - 1);
}

inline synth::DrumBeatKnobs drumKnobs(synth::DrumSequencerModule& module) {
    namespace ids = synth::drum_sequencer_ids;
    return {(double)valueOf(module, ids::kDensity), (double)valueOf(module, ids::kChance),
            (double)valueOf(module, ids::kVariation), (double)valueOf(module, ids::kSwing)};
}

} // namespace sequencer_card
