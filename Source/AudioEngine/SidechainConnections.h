#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace synth {

/** Message thread only. Tells every ModuleBase in `graph` which of its PortRole::Sidechain keys a
    cable currently lands on (ModuleBase::setSidechainKeyMask), so a keyed Compressor/Gate
    listens to its key only while one is plugged in, and whether one lands on a VCA's CV (gate)
    jack (the VCA gates by its CV only while one is plugged in). Idempotent; cheap enough for every
    graph change. */
void publishSidechainConnections(juce::AudioProcessorGraph& graph);

} // namespace synth
