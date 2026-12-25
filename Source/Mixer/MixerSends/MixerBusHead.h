#pragma once

// MixerBusHead.h (docs/mixer/sends-and-buses.md): where a send into a bus lands.
//
// A bus's own insert chain sits upstream of its strip (Gate -> EQ -> Compressor -> strip), so a send must
// land on the FIRST module of that chain -- the chain head -- or the inserts would never process it. With an
// empty chain the head is the strip itself. Headless like MixerSends.h and with NO UNDO OF THEIR OWN: each
// function is a plain graph mutation for a caller already inside one undo transaction.

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <utility>
#include <vector>

namespace synth {

class ConnectionIndex;

/** True when `source` is a strip, or a macro port that a strip's cable runs through: a feed into a bus (a send), never
 *  one of its inserts. `into` lists the cables landing on a node. */
bool isBusFeedSource(
    juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID source,
    const std::function<std::vector<juce::AudioProcessorGraph::Connection>(juce::AudioProcessorGraph::NodeID)>& into);
/** isBusFeedSource over an index built once for the caller's pass. */
bool isBusFeedSource(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables,
                     juce::AudioProcessorGraph::NodeID source);

/** The first module of `busStrip`'s own chain, or `busStrip` when the chain is empty or branches. Pure query. */
juce::AudioProcessorGraph::NodeID busChainHead(juce::AudioProcessorGraph& graph,
                                               juce::AudioProcessorGraph::NodeID busStrip);

/** The (left, right) input channels of `head` a bus feed lands on. */
std::pair<int, int> busHeadInputChannels(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID head,
                                         juce::AudioProcessorGraph::NodeID busStrip);

/** Moves the strip-to-strip cables landing on `busStrip` onto its chain head. False, nothing changed, when the
 *  chain is empty or the head is already fed. */
bool routeBusFeedsThroughChain(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID busStrip);

/** routeBusFeedsThroughChain for every bus strip -- the load-time repair for a project saved with sends on the
 *  strip. Returns how many buses changed. */
int routeAllBusFeedsThroughChains(juce::AudioProcessorGraph& graph);

/** Adds `node` as the first insert of `busStrip`'s empty chain: the feeding cables move onto it and it is
 *  wired into the strip. False, nothing changed, when it cannot be wired. */
bool spliceInBusHead(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID busStrip,
                     juce::AudioProcessorGraph::NodeID node);

} // namespace synth
