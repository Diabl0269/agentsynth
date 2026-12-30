// Which tracks play which Drum Kit, read off the cables: the one answer behind the link that lets a kit's Density and
// Variation knobs move its clips, the hits a clip carries for them, and the kit card's "No track plays this kit yet".
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <set>
#include <vector>

class DrumKitModule;

namespace synth {

/** The Drum Kits that a Track In's MIDI reaches directly or through macro ports, in cable order. Message thread, like
 *  everything here. */
std::vector<DrumKitModule*> drumKitsPlayedBy(juce::AudioProcessorGraph& graph,
                                             juce::AudioProcessorGraph::NodeID trackIn);

/** The uuids of the Track Ins that play a kit. Empty without walking any cable when the graph has no kit. */
std::set<juce::String> tracksPlayingDrumKits(juce::AudioProcessorGraph& graph);

/** Points every Track In at the knobs of the kits it plays. Idempotent; called wherever the MIDI wiring is published
 *  (publishSamplerMidiWiring). */
void linkDrumKitsToTracks(juce::AudioProcessorGraph& graph);

} // namespace synth
