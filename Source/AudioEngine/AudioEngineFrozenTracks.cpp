// Concern: frozen tracks in the engine -- which modules stop rendering and which channel strips play a rendered copy,
// derived from the timeline doc each time it is published, never stored. See docs/timeline/freeze.md.

#include "AudioEngine.h"
#include "Mixer/FreezeChain.h"
#include "Modules/ChannelStripModule.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <set>

// A track whose freeze the engine can honour (its chain still belongs to it alone, the strip is the one the freeze was
// made for and the file resolves) has its chain switched off and its strip fed the copy. Any other frozen track keeps
// running live: a missing file or an edited graph never leaves a track silent. Re-derived on every publish, so a
// load, an undo, a graph edit and an unfreeze all land here with no extra wiring.
void AudioEngine::refreshFrozenTracks(const synth::TimelineDoc& doc) {
    if (!doc.hasFrozenTrack() && !frozenTracksApplied_)
        return; // nothing frozen now, nothing to switch back on: the common case costs nothing
    std::set<juce::AudioProcessorGraph::NodeID> offNodes;
    std::set<juce::AudioProcessorGraph::NodeID> playStrips;
    if (doc.hasFrozenTrack()) {
        for (const auto& track : doc.getTracks()) {
            if (!track.freeze.active())
                continue;
            const auto chain = synth::resolveFreezeChain(mainProcessorGraph, doc, track.id);
            if (!chain.ok() || chain.stripUuid != track.freeze.stripUuid ||
                !clipStreamer_.resolveAssetRef(track.freeze.assetRef).existsAsFile())
                continue;
            offNodes.insert(chain.nodes.begin(), chain.nodes.end());
            playStrips.insert(chain.strip);
        }
    }
    frozenTracksApplied_ = !offNodes.empty() || !playStrips.empty();
    for (auto* node : mainProcessorGraph.getNodes()) {
        auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        if (module == nullptr)
            continue;
        const bool off = offNodes.count(node->nodeID) > 0;
        module->setChainFrozen(off);
        if (auto* strip = dynamic_cast<ChannelStripModule*>(module))
            strip->setFrozenPlaybackEnabled(playStrips.count(node->nodeID) > 0);
    }
}
