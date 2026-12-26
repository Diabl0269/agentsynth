// How an op's effect inserts meet an instrument track's default stages; see the header.
#include "MainComponentTrackDefaultStages.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/ModuleBase.h"
#include <algorithm>
#include <array>

namespace synth::maincomponent {

namespace {
// The channel's insert stages, in signal order (buildDefaultAudioChannel).
constexpr std::array<const char*, 3> kChannelStageTypes{"Gate", "Parametric EQ", "Compressor"};

int channelStageIndex(const juce::String& type) {
    for (size_t i = 0; i < kChannelStageTypes.size(); ++i)
        if (type == kChannelStageTypes[i])
            return static_cast<int>(i);
    return -1;
}
} // namespace

bool insertsNameFilter(const std::vector<synth::InstrumentTrackInsert>& inserts) {
    return std::any_of(inserts.begin(), inserts.end(), [](const auto& insert) { return insert.type == "Filter"; });
}

size_t countOwnModuleInserts(const std::vector<synth::InstrumentTrackInsert>& inserts) {
    size_t count = inserts.size();
    int nextStage = static_cast<int>(kChannelStageTypes.size());
    while (count > 0) {
        const int stage = channelStageIndex(inserts[count - 1].type);
        if (stage < 0 || stage >= nextStage)
            break;
        nextStage = stage;
        --count;
    }
    return count;
}

void splitJacksWhenJoinedHidesTheRightLeg(juce::AudioProcessor& processor) {
    auto* module = dynamic_cast<ModuleBase*>(&processor);
    if (module == nullptr || !module->hasSplitBlockStereo() || module->isDualIO())
        return;
    if (auto* dual = findParameterByID(&processor, "dualIO"))
        dual->setValueNotifyingHost(1.0f);
}

std::vector<juce::String> applyInsertsToChannelStages(juce::AudioProcessorGraph& graph,
                                                      const synth::DefaultChannel& channel,
                                                      const std::vector<synth::InstrumentTrackInsert>& channelInserts) {
    const std::array<juce::String, 3> stageUuids{channel.gateUuid, channel.eqUuid, channel.compressorUuid};
    std::vector<juce::String> applied;
    for (const auto& insert : channelInserts) {
        const int stage = channelStageIndex(insert.type);
        if (stage < 0)
            continue;
        const auto& uuid = stageUuids[static_cast<size_t>(stage)];
        for (auto* node : graph.getNodes()) {
            if (node->properties["uuid"].toString() != uuid)
                continue;
            if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
                module->setBypassed(false);
            if (auto* params = insert.params.getDynamicObject())
                synth::AIStateMapper::applyUntrustedParams(node->getProcessor(), params);
            applied.push_back(uuid);
            break;
        }
    }
    return applied;
}

} // namespace synth::maincomponent
