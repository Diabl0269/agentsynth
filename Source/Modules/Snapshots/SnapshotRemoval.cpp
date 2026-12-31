#include "SnapshotRemoval.h"

#include "AudioEngine/ConnectionIndex.h"
#include "Modules/ModuleBase.h"
#include "Modules/Shapes/MorphNoteDots.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

namespace synth {

// A cable through an attenuverter takes the attenuverter with it, unless that one also feeds something else.
void removeSnapshotCables(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId,
                          const ModuleSnapshots& snapshots) {
    const ConnectionIndex cables(graph);
    for (const auto& cable : cables.into(nodeId)) {
        const int channel = cable.destination.channelIndex, pitch = snapshots.addedPitchChannel();
        bool intoSnap = pitch >= 0 && channel >= pitch && channel < pitch + MorphNoteDots::kVoices;
        for (int axis = 0; axis < kSnapAxes; ++axis)
            intoSnap = intoSnap || channel == snapshots.channelFor(axis);
        if (!intoSnap)
            continue;
        const auto* source = graph.getNodeForId(cable.source.nodeID);
        const auto* from = source != nullptr ? dynamic_cast<const ModuleBase*>(source->getProcessor()) : nullptr;
        if (from != nullptr && from->getModuleType() == ModuleType::Attenuverter &&
            cables.outOf(cable.source.nodeID).size() == 1)
            graph.removeNode(cable.source.nodeID);
        else
            graph.removeConnection(cable);
    }
}

bool removeAllSnapshots(juce::AudioProcessorGraph& graph, TimelineDoc& doc, juce::AudioProcessorGraph::NodeID nodeId) {
    const auto node = graph.getNodeForId(nodeId);
    auto* snapshots = node != nullptr ? snapshotsOf(node->getProcessor()) : nullptr;
    if (snapshots == nullptr || snapshots->isEmpty())
        return false;
    removeSnapshotCables(graph, nodeId, *snapshots);
    if (const auto uuid = node->properties["uuid"].toString(); uuid.isNotEmpty())
        for (const auto* id : {kSnapParamIds[0], kSnapParamIds[1], kSnapParamIds[2], kSnap3DParamId})
            if (const auto* lane = doc.getLaneForParam(uuid, id))
                doc.removeLane(lane->id);
    snapshots->setList({});
    return true;
}

} // namespace synth
