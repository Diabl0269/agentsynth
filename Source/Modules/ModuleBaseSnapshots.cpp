// ModuleBase's share of module snapshots: the Snap parameters, their channels and jacks, and the per-block blend.
#include "ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"

bool ModuleBase::hasSnapshots() const noexcept { return snapshots_ != nullptr && !snapshots_->isEmpty(); }

bool ModuleBase::isSnapParam(const juce::String& id) const { return snapshots_ != nullptr && synth::isSnapParamId(id); }

int ModuleBase::snapJackCount() const noexcept { return hasSnapshots() ? synth::kSnapAxes : 0; }

// Added by the module's own constructor, not the base one, so every parameter it already had keeps its index.
void ModuleBase::addSnapshotParameters() {
    const auto channels = synth::snapshotChannelsFor(getModuleType());
    jassert(channels.has_value() && snapshots_ == nullptr);
    if (!channels.has_value() || snapshots_ != nullptr)
        return;
    synth::SnapshotBlend::Controls controls;
    const char* names[synth::kSnapAxes] = {"Snap X", "Snap Y", "Snap Z"};
    juce::AudioParameterFloat** axes[synth::kSnapAxes] = {&controls.x, &controls.y, &controls.z};
    for (int a = 0; a < synth::kSnapAxes; ++a)
        addParameter(*axes[a] = new juce::AudioParameterFloat(synth::kSnapParamIds[a], names[a],
                                                              juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f,
                                                              synth::fractionPercentAttributes()));
    addParameter(controls.threeD = new juce::AudioParameterBool(synth::kSnap3DParamId, "Snap 3D", false));
    snapshots_ = std::make_unique<synth::ModuleSnapshots>(*this, controls, *channels);
}

void ModuleBase::prepareSnapshots(double sampleRate) {
    if (snapshots_ != nullptr)
        snapshots_->prepare(sampleRate);
}

// The jacks read their block's first sample, as every per-block CV does (blockCV), so an unpatched one adds 0.
void ModuleBase::playSnapshots(const juce::AudioBuffer<float>& buffer) noexcept {
    if (snapshots_ == nullptr || !snapshots_->blend().isActive())
        return;
    std::array<float, synth::kSnapAxes> cv{};
    for (int a = 0; a < synth::kSnapAxes; ++a)
        cv[(size_t)a] = blockCV(buffer, snapshots_->channelFor(a));
    snapshots_->blend().process(cv, buffer.getNumSamples());
}

bool ModuleBase::isHiddenSnapChannel(int rawChannel) const noexcept {
    if (snapshots_ == nullptr || !snapshots_->isEmpty())
        return false;
    for (int a = 0; a < synth::kSnapAxes; ++a)
        if (snapshots_->channelFor(a) == rawChannel)
            return true;
    return false;
}

std::optional<LogicalPort> ModuleBase::snapInputPort(int raw, int firstJack) const {
    if (!hasSnapshots())
        return {};
    for (int a = 0; a < synth::kSnapAxes; ++a)
        if (snapshots_->channelFor(a) == raw) {
            LogicalPort p;
            p.visibleJackIndex = firstJack + a;
            p.role = PortRole::ModCV;
            p.isPolyGroupHead = true;
            return p;
        }
    return {};
}

std::optional<juce::String> ModuleBase::snapInputLabel(int visibleJack, int firstJack) const {
    const int axis = visibleJack - firstJack;
    if (axis < 0 || axis >= snapJackCount())
        return {};
    const char* labels[synth::kSnapAxes] = {"Snap X", "Snap Y", "Snap Z"};
    return juce::String(labels[axis]);
}

std::vector<ModulationTarget> ModuleBase::withSnapTargets(std::vector<ModulationTarget> targets) const {
    for (int a = 0; a < snapJackCount(); ++a)
        targets.push_back({*snapInputLabel(a, 0), snapshots_->channelFor(a), synth::kSnapParamIds[a], true});
    return targets;
}
