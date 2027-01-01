#include "ModuleBase.h"

#include "AudioEngine/CableProbe.h"
#include "AudioEngine/CanvasMidiSources.h"
#include "AudioEngine/RealtimeScope.h"
#include "Modules/Shapes/MorphNoteDots.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Modules/Snapshots/RestingValue.h"
#include "RenderShortcuts.h"

ModuleBase::ModuleBase(const juce::String& name, int numInputs, int numOutputs, StereoAudio stereo)
    : AudioProcessor(
          BusesProperties()
              .withInput("Input", juce::AudioChannelSet::discreteChannels(std::max(1, numInputs)), numInputs > 0)
              .withOutput("Output", juce::AudioChannelSet::discreteChannels(std::max(1, numOutputs)), numOutputs > 0))
    , moduleName(name) {
    addParameter(bypassedParam = new juce::AudioParameterBool("bypassed", "Bypassed", false));
    outputStage_.reserveDefault(numInputs > 0 && numOutputs > 0 ? std::min(numOutputs, 2) : 0);

    // Bus layout stays fixed for the module's lifetime (JUCE cannot renegotiate without dropping
    // graph connections), so Dual I/O only ever changes jack *visibility* and the logical-port
    // mapping:
    //   Dual on  — separate Left / Right jacks
    //   Dual off — one "Audio" jack (both raw legs for a contiguous pair; the left leg only for
    //              a split-block module, whose right block is not adjacent to ch0)
    //
    // Added here, second, rather than late in each module's own list: the base constructor is
    // the only place that runs for EVERY module without anyone opting in. Parameter order is
    // explicitly not part of a module's contract (docs/architecture/module-base.md#bypassmute-contract) — look
    // parameters up with findParameterByID, never by index.
    const bool declared = stereo == StereoAudio::Declared;
    if (declared || (stereo == StereoAudio::Auto && hasStereoOutputPairShape(numInputs, numOutputs)))
        addParameter(dualIOParam = new juce::AudioParameterBool("dualIO", "Dual I/O", declared));
}

ModuleBase::ModuleBase(const juce::String& name, int numInputs, int numOutputs, synth::WithSnapshots with)
    : ModuleBase(name, numInputs + synth::kSnapAxes + (with.addsPitchInput ? synth::MorphNoteDots::kVoices : 0),
                 numOutputs,
                 with.splitStereo    ? StereoAudio::Declared
                 : with.noStereoPair ? StereoAudio::None
                                     : StereoAudio::Auto) {}

ModuleBase::~ModuleBase() = default;

void ModuleBase::getStateInformation(juce::MemoryBlock& destData) {
    juce::ValueTree state("ModuleState");
    for (auto* param : getParameters()) {
        if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*>(param)) {
            if (isSnapParam(p->paramID) && !hasSnapshots())
                continue; // unchanged blobs for a module without snapshots
            state.setProperty(p->paramID, synth::restingValueOf(*p), nullptr);
            if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(p))
                synth::saveChoiceName(state, *c, synth::restingValueOf(*p));
        }
    }
    if (hasSnapshots())
        state.setProperty(synth::kSnapshotsNodeKey, juce::JSON::toString(snapshots_->toVar(), true), nullptr);
    copyXmlToBinary(*state.createXml(), destData);
}

void ModuleBase::setStateInformation(const void* data, int sizeInBytes) {
    auto xmlState = getXmlFromBinary(data, sizeInBytes);
    if (xmlState != nullptr) {
        if (xmlState->hasTagName("ModuleState")) {
            juce::ValueTree state = juce::ValueTree::fromXml(*xmlState);
            const synth::ModuleSnapshots::ScopedRestore restore(snapshots_.get());
            if (snapshots_ != nullptr)
                snapshots_->fromVar(juce::JSON::parse(state.getProperty(synth::kSnapshotsNodeKey).toString()));
            for (auto* param : getParameters()) {
                if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*>(param)) {
                    if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(p)) {
                        synth::loadChoice(state, *c, legacyChoiceCount(p->paramID));
                        continue;
                    }
                    if (state.hasProperty(p->paramID)) {
                        p->setValue((float)state.getProperty(p->paramID));
                    }
                }
            }
        }
    }
}

std::vector<ModuleBase::JackTarget> ModuleBase::getJackTargets(int visibleJackIndex, bool isInput) const {
    std::vector<JackTarget> targets;
    const int numRaw = isInput ? getTotalNumInputChannels() : getTotalNumOutputChannels();

    for (int raw = 0; raw < numRaw; ++raw) {
        const LogicalPort p = isInput ? mapInputChannel(raw) : mapOutputChannel(raw);
        if (p.isPolyGroupHead && p.visibleJackIndex == visibleJackIndex)
            targets.push_back({raw, p.role, std::max(1, p.polyVoiceSpan), std::max(1, p.voiceStride)});
    }

    if (targets.empty())
        targets.push_back({visibleJackIndex, PortRole::Other, 1});

    return targets;
}

namespace {
// Hands the finished output (after Mix, Pan and any fade) to whoever listens to this module, on every way out of
// processBlock. A joined jack carries one signal on both legs. A channel strip captures inside its own render instead,
// before the solo gate.
struct ListenAtReturn {
    ModuleBase& module;
    const juce::AudioBuffer<float>& output;
    ~ListenAtReturn() {
        const auto& point = module.listenPoint();
        if (point.hasTap() && !point.capturesInsideRender())
            point.capture(output, module.isDualIO() ? module.rightAudioLegChannel() : 0, module.getSampleRate());
    }
};

// Copies the notes this module sends out for the tracks that record from it, on every way out of processBlock.
struct NotesAtReturn {
    synth::CanvasMidiLane* lane;
    const juce::MidiBuffer& midi;
    ~NotesAtReturn() {
        if (lane != nullptr)
            lane->write(midi);
    }
};
} // namespace

void ModuleBase::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    // Defined here, not inline in the header, so the sanitizer header is not reached by every file that includes
    // ModuleBase.h.
    const synth::RealtimeModuleScope realtimeScope; // run-rtsan build only: this module's render is checked
    const synth::CableProbeTap probeTap(outputStage_.cableProbe(), instanceSerial_, buffer); // on every way out below
    const ListenAtReturn listenAtReturn{*this, buffer};
    const NotesAtReturn notesAtReturn{midiOutLane_.load(std::memory_order_acquire), midiMessages};
    if (outputStage_.frozen()) {
        // A frozen track's chain: no render, no output, nothing left over for the next module (a rendered copy plays
        // into the channel strip instead).
        clearOutputs(buffer);
        midiMessages.clear();
        return;
    }
    if (auto* inbox = noteInbox_.load(std::memory_order_acquire))
        inbox->drainInto(midiMessages, buffer.getNumSamples());
    applyInputDownMix(buffer);
    playSnapshots(buffer);
    latchOutputStageCv(buffer);
    const bool paramBypass = bypassedParam->get();
    const bool paramMute = mutedParam != nullptr && mutedParam->get();
    if (outputStage_.isIdle(paramBypass, paramMute)) {
        if (synth::RenderShortcuts::enabled() && !paramBypass && !paramMute && midiMessages.isEmpty() &&
            renderSilentBlock(buffer))
            return;
        processModuleBlock(buffer, midiMessages);
    } else
        renderThroughOutputStage(buffer, midiMessages);
}

// One pass over getModulationTargets(): a target matches when its `paramId` equals `paramId`, or when it declares no
// `paramId` and its `name` equals that parameter's display name (the knob-binding fallback). The ONE rule the canvas
// modulator picker and a patch's "destParam" both use.
int ModuleBase::modulationChannelForParam(const juce::String& paramId) const {
    if (paramId.isEmpty())
        return -1;
    juce::String displayName;
    for (auto* param : getParameters()) {
        if (auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(param);
            ranged != nullptr && ranged->paramID == paramId) {
            displayName = ranged->getName(64);
            break;
        }
    }
    for (const auto& target : getModulationTargets()) {
        if (target.paramId == paramId)
            return target.channelIndex;
        if (target.paramId.isEmpty() && displayName.isNotEmpty() && target.name == displayName)
            return target.channelIndex;
    }
    return -1;
}

const juce::RangedAudioParameter* ModuleBase::parameterForModTarget(const ModulationTarget& target) const {
    for (auto* param : getParameters()) {
        auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(param);
        if (ranged == nullptr)
            continue;
        if (target.paramId.isNotEmpty() ? ranged->paramID == target.paramId : ranged->getName(100) == target.name)
            return ranged;
    }
    return nullptr;
}

// The inverse of modulateNormalised. The range is asked rather than the parameter, whose convertTo0to1 snaps to the
// parameter's step and would turn a straight drawn line into stairs.
float ModuleBase::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    const auto& range = param.getNormalisableRange();
    const auto normalised = [&range](float v) { return range.convertTo0to1(juce::jlimit(range.start, range.end, v)); };
    return normalised(value) - normalised(base);
}

// Reads the output stage another module's render thread writes; safe only from a node that renders before this one in
// the same pass or in a job this one's job waits on (a cable's producer reading its consumer's state, say).
bool ModuleBase::rendersWetOnly() const noexcept {
    return !bypassedParam->get() && outputStage_.isIdle(false, mutedParam != nullptr && mutedParam->get());
}

bool ModuleBase::channelsSilent(const juce::AudioBuffer<float>& buffer, int firstChannel, int numChannels) noexcept {
    const int n = buffer.getNumSamples();
    const int end = juce::jmin(firstChannel + numChannels, buffer.getNumChannels());
    bool anyNonZero = false; // `!= 0` is true for NaN too, so a NaN block never reads as silent
    for (int ch = juce::jmax(0, firstChannel); ch < end; ++ch) {
        const float* data = buffer.getReadPointer(ch);
        for (int i = 0; i < n; ++i)
            anyNonZero |= data[i] != 0.0f;
        if (anyNonZero)
            return false;
    }
    return true;
}

bool ModuleBase::outputLevelSettled() noexcept {
    if (outputLevelParam == nullptr)
        return true;
    smoothedOutputLevel.setTargetValue(outputLevelTarget());
    return !smoothedOutputLevel.isSmoothing();
}
