// HostedParameterId.h -- the name a hosted plugin's parameter goes by in everything the app saves.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace synth {

/** The parameter's stable id, or "legacy:<index>" when the plugin gives it none. */
inline juce::String hostedParameterId(const juce::AudioProcessorParameter& param) {
    juce::String id;
    if (const auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*>(&param))
        id = hosted->getParameterID();
    return id.isNotEmpty() ? id : "legacy:" + juce::String(param.getParameterIndex());
}

} // namespace synth
