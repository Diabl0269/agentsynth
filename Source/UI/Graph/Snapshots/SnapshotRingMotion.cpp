// SnapshotRingMotion.cpp -- see SnapshotRingMotion.h.
#include "SnapshotRingMotion.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/HostedSnapshots.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Modules/Snapshots/RestingValue.h"
#include "SnapshotPanels.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace synth::ui {

namespace {
constexpr float kDiffers = 1.0e-3f;
constexpr int kRingChannelBase = 10000;         // past every real input channel
constexpr int kHostedRingChannelBase = 1000000; // a plugin's parameters count from 0 too

bool isSnapChannel(const ModuleSnapshots& map, int channel) {
    for (int axis = 0; axis < kSnapAxes; ++axis)
        if (map.channelFor(axis) == channel)
            return true;
    return false;
}
} // namespace

SnapshotRingMotion::SnapshotRingMotion(GraphEditor& editor)
    : editor_(editor) {
    const auto& graph = SnapshotPanels::graphOf(editor);
    for (const auto& info : editor.getCachedModDisplayInfo()) {
        if (info.isBypassed)
            continue;
        const auto* node = graph.getNodeForId(info.destNodeID);
        const auto* map = node != nullptr ? snapshotsOf(node->getProcessor()) : nullptr;
        if (map != nullptr && isSnapChannel(*map, info.destChannelIndex))
            moved_.push_back(map);
    }
}

// The macro around moves the inner map's Snap X, Y and Z, and so its ring: a chain as long as the macros are deep.
bool SnapshotRingMotion::moves(const ModuleSnapshots& map) const {
    for (const auto* at = &map; at != nullptr; at = at->drivingMacro())
        if (at->isBlending() && std::find(moved_.begin(), moved_.end(), at) != moved_.end())
            return true;
    return false;
}

std::optional<float> SnapshotRingMotion::movementOf(const juce::AudioProcessorParameter& param, float live,
                                                    float shown) const {
    if (moved_.empty())
        return std::nullopt;
    const auto* driver = snapshotsDriving(param);
    if (driver == nullptr || synth::isHandOn(param) || !moves(driver->map()))
        return std::nullopt;
    if (const int slot = driver->slotOf(param); slot >= 0) {
        const auto& list = driver->list();
        const auto i = (size_t)slot;
        const auto differs = [&](const ModuleSnapshot& s) {
            return i < s.values.size() && std::abs(s.values[i] - list.front().values[i]) > kDiffers;
        };
        if (list.empty() || std::none_of(list.begin(), list.end(), differs))
            return std::nullopt;
    }
    return live - shown;
}

// The blend moves the live value under a knob that rests, so the ring is live minus shown. A knob with a cable of its
// own already has a ring, and the two add up as they do in the sound. No depth band: how far the ring's travel can take
// a knob depends on the whole map.
void SnapshotRingMotion::addTo(std::vector<ModulationDisplayInfo>& infos,
                               const std::vector<SnapshotKnobDisplay::Control>& controls) const {
    if (!movesAny())
        return;
    const auto& graph = SnapshotPanels::graphOf(editor_);
    const size_t own = infos.size();
    juce::AudioProcessorGraph::NodeID node;
    const juce::AudioProcessor* processor = nullptr;
    std::vector<ModulationTarget> targets;
    std::set<std::pair<juce::uint32, int>> done;
    for (const auto& control : controls) {
        const auto* knob = dynamic_cast<const juce::Slider*>(control.component);
        const auto shown = knob != nullptr && knob->isVisible() ? shownWhileDriven(control) : std::nullopt;
        const int channel = ringChannelOf(*control.param, control.hosted);
        if (!shown || done.count({control.node.uid, channel}) != 0)
            continue;
        if (processor == nullptr || node != control.node) { // the controls of one module stand together
            node = control.node;
            const auto* at = graph.getNodeForId(node);
            processor = at != nullptr ? at->getProcessor() : nullptr;
            const auto* read = dynamic_cast<const ModuleBase*>(processor);
            targets = read != nullptr ? read->getModulationTargets() : std::vector<ModulationTarget>();
        }
        const auto moved =
            movementOf(*control.param, liveValueWithoutCable(processor, *control.param, control.hosted), *shown);
        if (!moved)
            continue;
        done.insert({control.node.uid, channel});
        const auto* module = dynamic_cast<const ModuleBase*>(processor);
        const auto isItsOwn = [&](const ModulationTarget& target) {
            return control.hosted ? target.paramId == control.paramId
                                  : module->parameterForModTarget(target) == control.param;
        };
        bool added = false;
        for (size_t k = 0; k < own; ++k)
            for (const auto& target : targets)
                if (infos[k].destNodeID == node && target.channelIndex == infos[k].destChannelIndex &&
                    isItsOwn(target)) {
                    infos[k].modSignalValue += *moved;
                    added = true;
                }
        if (added)
            continue;
        ModulationDisplayInfo info{};
        info.destNodeID = node;
        info.destChannelIndex = channel;
        info.modSignalValue = info.modSignalPeak = *moved;
        info.amount = 0.0f;
        infos.push_back(info);
    }
}

int ringChannelOf(const juce::AudioProcessorParameter& param, bool hosted) {
    return (hosted ? kHostedRingChannelBase : kRingChannelBase) + param.getParameterIndex();
}

std::optional<float> shownWhileDriven(const SnapshotKnobDisplay::Control& control) {
    const auto* knob = dynamic_cast<const juce::Slider*>(control.component);
    if (knob == nullptr || control.param == nullptr || !SnapshotKnobDisplay::drives(*control.param))
        return std::nullopt;
    if (control.hosted)
        return (float)knob->getValue();
    return dynamic_cast<const juce::RangedAudioParameter&>(*control.param).convertTo0to1((float)knob->getValue());
}

float liveValueWithoutCable(const juce::AudioProcessor* module, const juce::AudioProcessorParameter& param,
                            bool hosted) {
    const auto* snapshots = hosted && module != nullptr ? snapshotsOf(module) : nullptr;
    return snapshots != nullptr && snapshots->hosted() != nullptr ? snapshots->hosted()->playedValue(param)
                                                                  : param.getValue();
}

} // namespace synth::ui
