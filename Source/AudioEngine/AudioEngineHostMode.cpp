// Concern: host mode — the plugin wrapper's prepareForHost/processHostBlock/releaseFromHost trio, mirroring the
// standalone device-callback path without touching hardware, and the gate that keeps the host off the graph while an
// offline render drives it through the prepareOffline/processOfflineBlock/releaseOffline twins.

#include "AudioEngine.h"
#include "MidiRemote/RemoteEngine/RemoteMessageSink.h"

// True when the gate is closed: the request is kept (the latest one wins) and reopenHostGate() applies it. The caller
// already counts as a render pass, so closeHostGate()'s drain waits for a request that got in first.
bool AudioEngine::deferHostRequest(HostRequest request) {
    const std::lock_guard<std::mutex> lock(hostRequestLock_);
    if (!hostGateClosed_.load(std::memory_order_seq_cst))
        return false;
    request.serial = hostRequest_.serial + 1;
    hostRequest_ = request;
    return true;
}

// Returns once no host block, prepare or release is running: from then on processHostBlock is silent and touches
// nothing. The format the graph has now is the request to go back to unless the host makes a newer one.
bool AudioEngine::closeHostGate() {
    {
        const std::lock_guard<std::mutex> lock(hostRequestLock_);
        if (hostGateClosed_.load(std::memory_order_seq_cst))
            return false;
        hostRequest_ = {};
        hostGateClosed_.store(true, std::memory_order_seq_cst);
    }
    drainAudioCallbacks();

    const std::lock_guard<std::mutex> lock(hostRequestLock_);
    if (hostRequest_.kind == HostRequest::Kind::None && mainProcessorGraph.getSampleRate() > 0.0 &&
        mainProcessorGraph.getBlockSize() > 0)
        hostRequest_ = {HostRequest::Kind::Prepare,
                        mainProcessorGraph.getSampleRate(),
                        mainProcessorGraph.getBlockSize(),
                        mainProcessorGraph.getTotalNumInputChannels(),
                        mainProcessorGraph.getTotalNumOutputChannels(),
                        0};
    return true;
}

// The lock is not held across the prepare: a hosted plugin's prepare may wait for another thread that is calling us.
// A request that arrives meanwhile is applied on the next turn, and the gate opens only once none is left.
void AudioEngine::reopenHostGate() {
    if (!hostGateClosed_.load(std::memory_order_seq_cst))
        return;
    for (;;) {
        HostRequest request;
        {
            const std::lock_guard<std::mutex> lock(hostRequestLock_);
            request = hostRequest_;
        }
        if (request.kind == HostRequest::Kind::Prepare)
            prepareOffline(request.sampleRate, request.blockSize, request.numInputs, request.numOutputs);
        else if (request.kind == HostRequest::Kind::Release)
            releaseOffline();

        const std::lock_guard<std::mutex> lock(hostRequestLock_);
        if (hostRequest_.serial == request.serial) {
            hostGateClosed_.store(false, std::memory_order_seq_cst);
            return;
        }
    }
}

void AudioEngine::prepareForHost(double sampleRate, int blockSize, int numInputChannels, int numOutputChannels) {
    const ScopedRenderPass pass(*this);
    if (!deferHostRequest({HostRequest::Kind::Prepare, sampleRate, blockSize, numInputChannels, numOutputChannels, 0}))
        prepareOffline(sampleRate, blockSize, numInputChannels, numOutputChannels);
}

void AudioEngine::processHostBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    // Counted in before the gate is read, and out after the last thing this block touches (the input capture and the
    // remote pass run outside renderNextBlock's own guard).
    const ScopedRenderPass pass(*this);
    if (hostGateClosed_.load(std::memory_order_seq_cst)) {
        buffer.clear();
        midiMessages.clear();
        return;
    }
    processOfflineBlock(buffer, midiMessages);
}

void AudioEngine::releaseFromHost() {
    const ScopedRenderPass pass(*this);
    if (!deferHostRequest({HostRequest::Kind::Release, 0.0, 0, 0, 0, 0}))
        releaseOffline();
}

void AudioEngine::prepareOffline(double sampleRate, int blockSize, int numInputChannels, int numOutputChannels) {
    // The collector is still used in hosted mode: ExternalMidiModule-bound messages and any
    // future UI-generated MIDI go through it, and it must be reset to the host's rate or its
    // timestamps land in the wrong block.
    midiMessageCollector.reset(sampleRate);
    mainProcessorGraph.setPlayConfigDetails(numInputChannels, numOutputChannels, sampleRate, blockSize);
    // Before the graph, for the same reason as audioDeviceAboutToStart: the musical position is
    // preserved across the rate change, the sample position is re-derived. This also resets
    // the metronome, invalidates the clip streamer and flags any in-flight take.
    handleStreamFormatChange(sampleRate, blockSize);
    prepareSliceScratch(std::max(numInputChannels, numOutputChannels), blockSize);
    // Hosted mode takes the same input snapshot as the device callback. The host's buffer is
    // one in/out buffer the graph renders over in place, so the input has to be copied out of it
    // before the graph runs or "Audio Input" would tap the mix instead of the input.
    prepareDeviceInputSnapshot(numInputChannels, blockSize);
    mainProcessorGraph.prepareToPlay(sampleRate, blockSize);
}

void AudioEngine::processOfflineBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    // The host's input lives in the low channels of the same buffer it wants the output in, so the
    // capture has to happen HERE, before the graph gets a chance to overwrite them.
    const int hostInputChannels =
        std::min(deviceInputChannelCount_.load(std::memory_order_relaxed), buffer.getNumChannels());
    if (hostInputChannels > 0)
        captureDeviceInput(buffer.getArrayOfReadPointers(), hostInputChannels, buffer.getNumSamples());
    else
        captureDeviceInput(nullptr, 0, 0);

    // MIDI Remote runs on the AUDIO thread here — HostMode::Hosted never opens hardware MIDI, so
    // the host's own forwarded buffer IS the MIDI path
    // (docs/control/midi-remote.md#the-plugin-build-vst3au-inside-a-host's hostSourceKey).
    // RemoteMessageSink::handleMessage is lock-free and allocation-free by contract, which is what
    // makes this safe to call from processBlock. Guarded on remoteMessageSink_ so the cost is zero
    // while MIDI Remote is idle; remoteHostScratchMidi_ is a pre-allocated member so the clear()/
    // addEvent() below never allocate once warmed up. Consumed messages are dropped from the
    // buffer before renderNextBlock, same as the standalone path's "goes nowhere else" contract.
    //
    // This whole block runs BEFORE renderNextBlock(), so it is outside ScopedRenderPass too —
    // ScopedRemoteSinkCall covers it exactly like the standalone MIDI-thread call site, entered once
    // for the loop rather than per message since the sink is loaded once.
    {
        const ScopedRemoteSinkCall remoteSinkGuard(remoteSinkCallsInFlight_);
        if (auto* sink = remoteMessageSink_.load(std::memory_order_seq_cst); sink != nullptr) {
            remoteHostScratchMidi_.clear();
            for (const auto metadata : midiMessages) {
                const auto message = metadata.getMessage();
                if (!sink->handleMessage(synth::midi::hostSourceKey(), message))
                    remoteHostScratchMidi_.addEvent(message, metadata.samplePosition);
            }
            midiMessages.swapWith(remoteHostScratchMidi_);
        }
    }

    // The track headers' activity dots. Only three-byte messages are built, so nothing here allocates.
    for (const auto metadata : midiMessages)
        if (metadata.numBytes == 3)
            midiInputSources_.noteReachedTracks({}, metadata.getMessage());

    renderNextBlock(buffer, midiMessages);
}

void AudioEngine::releaseOffline() { mainProcessorGraph.releaseResources(); }
