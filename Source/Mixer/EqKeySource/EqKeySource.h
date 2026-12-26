#pragma once

// EqKeySource.h (docs/mixer/sends-and-buses.md#an-eq-bands-source): choosing which channel a Parametric EQ band
// listens to. A choice is an ordinary Key send, so it sounds and shows exactly as a cable does.
//
// Headless and message thread only, with NO UNDO OF THEIR OWN: each edit is a plain graph mutation (cables, sends and
// the band's Listen parameter) for a caller already inside one undo transaction.

#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

namespace synth {

class MacroSet;

/** A channel an EQ band may listen to. */
struct EqKeySource {
    juce::AudioProcessorGraph::NodeID strip;
    /** The key that carries this channel alone already, 0 = Key 1; -1 when picking it takes a new key. */
    int key = -1;
};

enum class EqKeyPick {
    picked,
    /** Every key carries another channel, or is still another band's choice. */
    allKeysInUse,
    /** The source channel has no send left. */
    noFreeSend,
    /** The source is no channel, or it hears this EQ already, so listening to it would close a loop. */
    notAllowed,
};

/** Every channel that may legally feed `eq`, ascending NodeID. */
std::vector<EqKeySource> listEqKeySources(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID eq);

/** Every channel or module whose output lands on key `key` of `eq`, ascending NodeID; macro ports are looked through.
 */
std::vector<juce::AudioProcessorGraph::NodeID> findEqKeyFeeders(juce::AudioProcessorGraph& graph,
                                                                juce::AudioProcessorGraph::NodeID eq, int key);

/** Makes band `band` listen to channel `strip`. Anything but `picked` leaves everything as it was. `macros` only names
 *  the source and may be null. */
EqKeyPick pickEqBandSource(juce::AudioProcessorGraph& graph, const MacroSet* macros,
                           juce::AudioProcessorGraph::NodeID eq, int band, juce::AudioProcessorGraph::NodeID strip);

/** Makes band `band` listen to key `key` (0 = Key 1), or to the EQ's own sound for -1. */
void pickEqBandKey(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID eq, int band, int key);

/** Unplugs every key pickEqBandSource wired that no band listens to any more; a cable the user made stays. True when
 *  something was unplugged. */
bool releaseUnusedEqKeys(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID eq);

} // namespace synth
