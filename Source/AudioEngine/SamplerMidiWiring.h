#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace synth {

/** Message thread only. Tells every SamplerModule in `graph` whether a cable lands on its MIDI input
    (SamplerModule::setMidiInputWired), so a Sampler fed only by MIDI stays silent until its first note
    instead of free-running; a Sampler a Drum Kit pad plays counts as fed. It also points every Drum Kit instrument
    pad at its module (DrumKitModule::linkAllInstrumentPads) and every Track In at the Drum Kits it plays
   (linkDrumKitsToTracks). Idempotent. applyJSONToGraph calls it when it finishes;
   the audio thread can render the half-built graph before that, which SamplerModule covers separately for restored
   samples. */
void publishSamplerMidiWiring(juce::AudioProcessorGraph& graph);

} // namespace synth
