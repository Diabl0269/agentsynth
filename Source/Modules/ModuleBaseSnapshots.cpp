// ModuleBase's share of module snapshots: the Snap parameters, their channels and jacks, and the per-block blend.
#include "ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Modules/Snapshots/SnapshotVoices.h"

bool ModuleBase::hasSnapshots() const noexcept { return snapshots_ != nullptr && !snapshots_->isEmpty(); }

bool ModuleBase::isSnapParam(const juce::String& id) const { return snapshots_ != nullptr && synth::isSnapParamId(id); }

int ModuleBase::snapJackCount() const noexcept {
    if (!hasSnapshots())
        return 0;
    return synth::kSnapAxes + (snapshots_->addedPitchChannel() >= 0 ? 1 : 0);
}

// The graph gives a module a private copy of an input channel only below its output count. Every CV, key and Snap
// channel above that is the source's own buffer, so clearing one would silence the other modules that read it.
void ModuleBase::clearOutputs(juce::AudioBuffer<float>& buffer) const noexcept { clearOutputsFrom(0, buffer); }

void ModuleBase::clearOutputsFrom(int first, juce::AudioBuffer<float>& buffer) const noexcept {
    for (int ch = first; ch < juce::jmin(getTotalNumOutputChannels(), buffer.getNumChannels()); ++ch)
        buffer.clear(ch, 0, buffer.getNumSamples());
}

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
    snapshots_ = std::make_unique<synth::ModuleSnapshots>(*this, getModuleType(), controls, *channels,
                                                          synth::snapshotVoicePortsFor(getModuleType()));
}

void ModuleBase::prepareSnapshots(double sampleRate) {
    if (snapshots_ != nullptr)
        snapshots_->prepare(sampleRate);
}

// The jacks read their block's first sample, as every per-block CV does (blockCV), so an unpatched one adds 0.
void ModuleBase::playSnapshots(const juce::AudioBuffer<float>& buffer) noexcept {
    knobVoices_ = nullptr;
    knobVoice_ = -1;
    if (snapshots_ == nullptr)
        return;
    // A macro's share goes first: this module's own ring may be among what it moves. The macro's own node has had its
    // share played already (MacroSnapshotLatch).
    if (auto* share = snapshots_->share(); share != nullptr && snapshots_->macro() == nullptr)
        share->blend().process({}, buffer.getNumSamples());
    if (!snapshots_->blend().isActive())
        return;
    std::array<float, synth::kSnapAxes> cv{};
    for (int a = 0; a < synth::kSnapAxes; ++a)
        cv[(size_t)a] = blockCV(buffer, snapshots_->channelFor(a));
    snapshots_->blend().process(cv, buffer.getNumSamples(), &buffer);
    knobVoices_ = snapshots_->playingVoices();
}

// The selected voice's own value; empty when it plays the live one: notes do not move the ring, or something else (a
// hand, a lane, Keep out) owns the parameter for every voice.
std::optional<float> ModuleBase::ownKnob(const juce::AudioProcessorParameter& p) const noexcept {
    if (knobVoices_ == nullptr || knobVoice_ < 0)
        return {};
    const int slot = snapshots_->slotOf(p);
    if (slot < 0 || !knobVoices_->drives(slot))
        return {};
    return knobVoices_->value(slot, knobVoice_);
}

float ModuleBase::knob(const juce::AudioParameterFloat& p) const noexcept {
    const auto own = ownKnob(p);
    return own ? *own : p.get();
}

int ModuleBase::knob(const juce::AudioParameterInt& p) const noexcept {
    const auto own = ownKnob(p);
    return own ? juce::roundToInt(*own) : p.get();
}

int ModuleBase::knob(const juce::AudioParameterChoice& p) const noexcept {
    const auto own = ownKnob(p);
    return own ? juce::roundToInt(*own) : p.getIndex();
}

bool ModuleBase::knob(const juce::AudioParameterBool& p) const noexcept {
    const auto own = ownKnob(p);
    return own ? *own >= 0.5f : p.get();
}

bool ModuleBase::isHiddenSnapChannel(int rawChannel) const noexcept {
    if (snapshots_ == nullptr || !snapshots_->isEmpty())
        return false;
    for (int a = 0; a < synth::kSnapAxes; ++a)
        if (snapshots_->channelFor(a) == rawChannel)
            return true;
    const int pitch = snapshots_->addedPitchChannel();
    return pitch >= 0 && rawChannel >= pitch && rawChannel < pitch + synth::MorphNoteDots::kVoices;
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
    const int pitch = snapshots_->addedPitchChannel();
    if (pitch >= 0 && raw >= pitch && raw < pitch + synth::MorphNoteDots::kVoices) {
        LogicalPort p;
        p.visibleJackIndex = firstJack + synth::kSnapAxes;
        p.role = PortRole::Pitch;
        p.isPolyGroupHead = raw == pitch;
        p.polyVoiceSpan = raw == pitch ? synth::MorphNoteDots::kVoices : 1;
        return p;
    }
    return {};
}

std::optional<juce::String> ModuleBase::snapInputLabel(int visibleJack, int firstJack) const {
    const int axis = visibleJack - firstJack;
    if (axis < 0 || axis >= snapJackCount())
        return {};
    const char* labels[] = {"Snap X", "Snap Y", "Snap Z", "Pitch"};
    return juce::String(labels[axis]);
}

std::vector<ModulationTarget> ModuleBase::withSnapTargets(std::vector<ModulationTarget> targets) const {
    for (int a = 0; hasSnapshots() && a < synth::kSnapAxes; ++a)
        targets.push_back({*snapInputLabel(a, 0), snapshots_->channelFor(a), synth::kSnapParamIds[a], true});
    return targets;
}
