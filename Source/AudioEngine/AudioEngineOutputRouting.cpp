// Concern: output pairs -- which strips play past Main to the device's other outputs, and their direct outs
// (docs/mixer/output-pairs.md).

#include "AudioEngine.h"
#include "AudioEngine/DirectOutBus.h"
#include "Mixer/OutputPair.h"
#include "Modules/ChannelStripModule.h"
#include <algorithm>
#include <set>

namespace {
// Which callback channel carries physical output `physical`: the callback gets the open outputs only, in order, so
// with outputs 1, 2, 5 and 6 open, output 5 is the third channel the callback sees.
int callbackIndexOf(const juce::BigInteger& active, int physical) {
    if (physical < 0 || !active[physical])
        return -1;
    int index = 0;
    for (int bit = 0; bit < physical; ++bit)
        index += active[bit] ? 1 : 0;
    return index;
}
} // namespace

// Called from audioDeviceAboutToStart with the device that is starting, so a test's fake device counts as much as the
// manager's own.
void AudioEngine::noteDeviceOutputs(juce::AudioIODevice* device) {
    const int names = device != nullptr ? device->getOutputChannelNames().size() : 0;
    // Another device, or one that came back with more outputs: the pairs the strips chose open again on the next timer
    // tick, as when the project opened. Outputs switched off in the Audio tab keep the count, so they stay off.
    if (names != deviceOutputNames_)
        openedForRoutingSerial_ = 0;
    deviceOutputNames_ = names;
    deviceActiveOutputs_ = device != nullptr ? device->getActiveOutputChannels() : juce::BigInteger();
    directOuts_->prepare(device != nullptr ? device->getCurrentBufferSizeSamples() : 0);
}

std::vector<synth::OutputPair> AudioEngine::availableOutputPairs() const {
    if (isHosted())
        return {synth::OutputPair{}};
    return synth::outputPairsForDevice(deviceOutputNames_);
}

// A pair is live while the device has it and every one of its outputs is open: an output turned off in the Audio
// tab, or a device with fewer outputs, sends the strip back to Main until the pair returns.
bool AudioEngine::isOutputPairLive(const synth::OutputPair& pair) const {
    if (pair.isMain())
        return true;
    if (isHosted() || !synth::deviceHasOutputPair(pair, deviceOutputNames_))
        return false;
    for (int channel = pair.first; channel < pair.first + pair.width; ++channel)
        if (!deviceActiveOutputs_[channel])
            return false;
    return true;
}

bool AudioEngine::isDeviceOutputPairOn(const synth::OutputPair& pair) const {
    auto* device = deviceManager.getCurrentAudioDevice();
    if (isHosted() || device == nullptr || !synth::deviceHasOutputPair(pair, device->getOutputChannelNames().size()))
        return false;
    const auto active = device->getActiveOutputChannels();
    for (int channel = pair.first; channel < pair.first + pair.width; ++channel)
        if (!active[channel])
            return false;
    return true;
}

// Judged by the mask that would be left, not by counting pairs that are on: a pair with one output on counts too.
bool AudioEngine::canTurnOffDeviceOutputPair(const synth::OutputPair& pair) const {
    auto* device = deviceManager.getCurrentAudioDevice();
    if (isHosted() || device == nullptr)
        return false;
    auto left = device->getActiveOutputChannels();
    left.setRange(pair.first, pair.width, false);
    return !left.isZero();
}

bool AudioEngine::setDeviceOutputPairOn(const synth::OutputPair& pair, bool on) {
    auto* device = deviceManager.getCurrentAudioDevice();
    if (isHosted() || device == nullptr || !synth::deviceHasOutputPair(pair, device->getOutputChannelNames().size()) ||
        (!on && !canTurnOffDeviceOutputPair(pair)))
        return false;
    auto setup = deviceManager.getAudioDeviceSetup();
    auto channels = setup.useDefaultOutputChannels ? device->getActiveOutputChannels() : setup.outputChannels;
    const auto before = channels;
    channels.setRange(pair.first, pair.width, on);
    if (channels == before || channels.isZero())
        return false;
    setup.useDefaultOutputChannels = false;
    setup.outputChannels = channels;
    if (deviceManager.setAudioDeviceSetup(setup, true).isNotEmpty())
        return false;
    refreshOutputRouting();
    return true;
}

// The same setup edit the Audio tab's Outputs switches make (AudioOutputsSection::setChannel), so they show the
// pairs as on. Restarts the device once for all of them; pairs already open, or that the device lacks, cost nothing.
bool AudioEngine::openDeviceOutputs(const std::vector<synth::OutputPair>& pairs) {
    auto* device = deviceManager.getCurrentAudioDevice();
    if (device == nullptr)
        return false;
    const int outputs = device->getOutputChannelNames().size();
    auto setup = deviceManager.getAudioDeviceSetup();
    auto channels = setup.useDefaultOutputChannels ? device->getActiveOutputChannels() : setup.outputChannels;
    const auto before = channels;
    for (const auto& pair : pairs)
        if (!pair.isMain() && synth::deviceHasOutputPair(pair, outputs))
            channels.setRange(pair.first, pair.width, true);
    if (channels == before)
        return false;
    setup.useDefaultOutputChannels = false;
    setup.outputChannels = channels;
    return deviceManager.setAudioDeviceSetup(setup, true).isEmpty();
}

bool AudioEngine::setStripOutputPair(juce::AudioProcessorGraph::NodeID nodeId, const synth::OutputPair& pair) {
    auto* node = mainProcessorGraph.getNodeForId(nodeId);
    auto* strip = node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
    if (strip == nullptr)
        return false;
    strip->setOutputPair(pair);
    if (!isHosted()) {
        openedForRoutingSerial_ = ChannelStripModule::outputRoutingSerial(); // the timer need not open it again
        openDeviceOutputs({pair});
    }
    refreshOutputRouting();
    return true;
}

// Every strip whose pair is live gets a slot and diverts; a strip back on Main keeps its slot (aimed where it last
// played) so its glide back to Master fades out on the outputs it was on. Slots of strips that left the graph are
// released. In the plugin nothing ever diverts.
void AudioEngine::refreshOutputRouting() {
    std::set<const void*> live;
    for (auto* node : mainProcessorGraph.getNodes()) {
        auto* strip = node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
        if (strip == nullptr)
            continue;
        live.insert(strip);
        const auto pair = strip->getOutputPair();
        if (isHosted() || pair.isMain() || !isOutputPairLive(pair)) {
            strip->setDiverted(false);
            continue;
        }
        const int slot = directOuts_->acquire(strip);
        if (slot == synth::DirectOutBus::kNoSlot) {
            strip->setDiverted(false); // every slot is taken: the strip stays on Main rather than go silent
            continue;
        }
        directOuts_->setTarget(slot, callbackIndexOf(deviceActiveOutputs_, pair.first), pair.width == 1);
        strip->setDirectOutBuffer(directOuts_->buffer(slot));
        strip->setDiverted(true);
    }
    for (const auto& [slot, owner] : directOuts_->owners())
        if (live.count(owner) == 0)
            directOuts_->release(slot);
    outputRoutingSignature_ = currentOutputRoutingSignature();
}

// A pair chosen without the menu (a project that opens, an undo or redo) opens its outputs the way a pick does, once
// per change of the strips' pairs: outputs the user later turns off in the Audio tab stay off (the strip plays on Main
// and its chip says so) until a pair is chosen again. Opening restarts the device, whose start refreshes the routing
// again. A device whose output count changed opens them again too (noteDeviceOutputs). Runs from the engine timer
// only, never from a device start (a restart inside one is not allowed).
void AudioEngine::openOutputsTheStripsChose() {
    const auto serial = ChannelStripModule::outputRoutingSerial();
    if (isHosted() || serial == openedForRoutingSerial_)
        return;
    openedForRoutingSerial_ = serial;
    std::vector<synth::OutputPair> wanted;
    for (auto* node : mainProcessorGraph.getNodes())
        if (auto* strip = node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr)
            if (const auto pair = strip->getOutputPair();
                !pair.isMain() && std::find(wanted.begin(), wanted.end(), pair) == wanted.end())
                wanted.push_back(pair);
    openDeviceOutputs(wanted);
}

// What the timer compares to notice a change nothing announced: an undo that put a pair back through setExtraState, a
// device that came or went, outputs ticked in the Audio tab, a strip added or removed.
std::uint64_t AudioEngine::currentOutputRoutingSignature() const {
    std::uint64_t hash = ChannelStripModule::outputRoutingSerial();
    hash = hash * 1000003u + (std::uint64_t)deviceOutputNames_;
    hash = hash * 1000003u + (std::uint64_t)(std::uint32_t)deviceActiveOutputs_.toInteger();
    hash = hash * 1000003u + (std::uint64_t)mainProcessorGraph.getNumNodes();
    return hash;
}
