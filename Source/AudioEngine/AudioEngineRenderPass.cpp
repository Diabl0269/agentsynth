// Concern: render pass — the device callback's audio-thread entry point, one-render-pass-at-a-time bookkeeping,
// slicing, the device-input snapshot and the feedback guard.

#include "AudioEngine.h"
#include "AudioEngine/DirectOutBus.h"
#include "AudioEngine/HardwareMidiOut.h"
#include "AudioEngine/TrackWorkerRender.h"
#include "MacroSnapshotLatch.h"
#include "Mixer/MasterLoudness.h"
#include "RealtimeScope.h"
#include "Timeline/MidiRecorder.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace {

// Replaces a non-finite sample (NaN or +-Inf) with silence. A raw IEEE-754 bit test, not
// std::isfinite -- an exponent field of all 1s (0x7f800000) means Inf (zero mantissa) or NaN (any
// nonzero mantissa); every other bit pattern, including -0.0 and every denormal, is finite and
// must come back untouched. This repo does not build with -ffast-math today (checked), but
// std::isfinite is exactly the kind of call such a flag is permitted to fold to `true`, and the
// bit test costs nothing extra -- it stays correct even if that ever changes. Branchless (a
// select, not a compare-and-jump) so it is real-time safe at one sample per channel per block.
inline float scrubNonFinite(float sample) noexcept {
    const auto bits = std::bit_cast<std::uint32_t>(sample);
    return ((bits & 0x7f800000u) == 0x7f800000u) ? 0.0f : sample;
}

// Scrubs every sample of `buffer`'s first `numChannels` channels in place. See the call site in
// renderNextBlock for why that is the one place on the signal path this can live.
void scrubNonFiniteOutput(juce::AudioBuffer<float>& buffer, int numChannels) noexcept {
    const int numSamples = buffer.getNumSamples();
    for (int channel = 0; channel < numChannels; ++channel) {
        float* data = buffer.getWritePointer(channel);
        for (int i = 0; i < numSamples; ++i)
            data[i] = scrubNonFinite(data[i]);
    }
}

} // namespace

void AudioEngine::audioDeviceIOCallbackWithContext(const float* const* inputChannelData, int numInputChannels,
                                                   float* const* outputChannelData, int numOutputChannels,
                                                   int numSamples, const juce::AudioIODeviceCallbackContext& context) {
    juce::ignoreUnused(context);

    // The channel-aliasing subtlety, which is why this is not simply a buffer wrapped
    // around outputChannelData:
    //
    // juce::AudioProcessor renders IN PLACE over ONE buffer of max(numIn, numOut) channels.
    // Channels [0, numInputChannels) are what the graph's "Audio Input" node reads and channels
    // [0, numOutputChannels) are what its "Audio Output" node writes — the SAME memory. So the
    // device's input has to be COPIED into that buffer before the graph runs: the device's input
    // block is const and the graph is going to overwrite these channels with its result. Any
    // channel the input doesn't cover starts silent, exactly as before.
    //
    // The channels the device's outputs don't cover (a device with more inputs than outputs) come
    // from deviceScratch_. Both it and the pointer array are sized in audioDeviceAboutToStart, so
    // nothing here allocates; if a block ever arrives wider or longer than that, we serve the
    // output channels alone rather than allocate. This is juce::AudioProcessorPlayer's pattern.
    const auto pointerCapacity = static_cast<int>(deviceChannelPointers_.size());
    const int scratchChannels = deviceScratch_.getNumChannels();
    const bool scratchFitsBlock = deviceScratch_.getNumSamples() >= numSamples;

    int totalChannels = std::min(std::max(numInputChannels, numOutputChannels), pointerCapacity);
    int nextScratchChannel = 0;

    for (int channel = 0; channel < totalChannels; ++channel) {
        float* dest =
            (channel < numOutputChannels && outputChannelData != nullptr) ? outputChannelData[channel] : nullptr;
        if (dest == nullptr) {
            // An input channel past the output count, or an output channel the device handed us as
            // null. Borrow a scratch channel; if there is none to borrow, stop here — the render
            // buffer keeps every channel it has already resolved, which always includes the ones
            // the speakers will actually read.
            if (!scratchFitsBlock || nextScratchChannel >= scratchChannels) {
                totalChannels = channel;
                break;
            }
            dest = deviceScratch_.getWritePointer(nextScratchChannel++);
        }

        const float* src =
            (channel < numInputChannels && inputChannelData != nullptr) ? inputChannelData[channel] : nullptr;

        // This copy stays unconditional — it is the CAPTURE path (it feeds the render
        // buffer's now-vestigial IO-node channels and, below, captureDeviceInput's snapshot), and
        // the engine always captures input, armed or monitored or not. What actually gates the mic
        // -> speaker loop lives downstream of here: AudioInputModule::processBlock silences its own
        // graph output while monitoring is disabled (TransportService::isInputMonitoringEnabledForBlock),
        // and AudioEngine::runFeedbackGuard (called from renderPass, post-graph) disables monitoring
        // and zeroes the block outright if the output stays near-clip too long. See
        // docs/architecture/audio-engine.md#input-monitoring--feedback-guard.
        if (src != nullptr)
            std::copy(src, src + numSamples, dest);
        else
            std::fill(dest, dest + numSamples, 0.0f);

        deviceChannelPointers_[static_cast<std::size_t>(channel)] = dest;
    }

    // Any output channel that did not make it into the render buffer (only reachable in the
    // degraded no-scratch path above, or if a block somehow arrived before a prepare) still has to
    // leave the speakers silent rather than replaying whatever the device left in it.
    for (int channel = totalChannels; channel < numOutputChannels; ++channel)
        if (outputChannelData != nullptr && outputChannelData[channel] != nullptr)
            std::fill(outputChannelData[channel], outputChannelData[channel] + numSamples, 0.0f);

    // A SECOND copy of the input, into storage the graph never renders over, taken before
    // the graph runs. The copy above put the input into the render buffer for the "Audio Input" IO
    // node's benefit; the graph then overwrites those very channels with its result, so a module
    // that reads them mid-graph sees output, not input. See captureDeviceInput.
    captureDeviceInput(inputChannelData, numInputChannels, numSamples);

    juce::AudioBuffer<float> buffer(deviceChannelPointers_.data(), totalChannels, numSamples);
    juce::MidiBuffer midiMessages;
    midiMessageCollector.removeNextBlockOfMessages(midiMessages, numSamples);
    // Every callback, recording or not, so a lane never holds notes from before a take; renderNextBlock empties
    // the block again once its passes have read it.
    midiInputSources_.drainBlock(midiSourcedBlock_, juce::Time::getMillisecondCounterHiRes(), numSamples);

    // Collect MIDI from active ExternalMidiModules
    // The ExternalMidiModule is just a processor in the graph.
    // It should collect messages in handleIncomingMidiMessage,
    // and then processBlock should output those to its MIDI output port.
    // If we call processBlock on it, we might be clearing its buffer too early.
    // Let's rely on the graph to process all nodes.

    // MIDI messages from collector are already in midiMessages.

    callbackWallMs_ = juce::Time::getMillisecondCounterHiRes();
    hardwareMidi_->beginCallback(callbackWallMs_, numSamples, mainProcessorGraph.getSampleRate());
    renderingDeviceBlock_ = true;
    renderNextBlock(buffer, midiMessages);
    renderingDeviceBlock_ = false;
}

// Returns once every render pass that had already started has finished — the handshake an owner
// needs before destroying anything the audio thread borrows. Both borrowed-pointer setters
// (setMidiCaptureSink / setAutomationRecorder) call it, so once a setter has returned, no audio
// callback can still be inside code that read the OLD pointer. That matters most on the plugin path,
// where the engine (owned by the processor) keeps rendering after the editor and its MainComponent —
// which own the recorder and the capture sink — have been destroyed.
//
// A no-op when nothing is rendering, which is every headless test and the standalone teardown path
// (its device callback is already detached).
void AudioEngine::drainAudioCallbacks() noexcept {
    // MESSAGE THREAD. The other half of ScopedRenderPass's handshake. The caller has already
    // published its new pointer with a seq_cst store, so every pass that STARTS from here on reads
    // the new value; this only has to outlast the passes that had already started, which is exactly
    // what waiting for the finished count to catch up with the started count says. It does NOT wait
    // for the audio thread to go idle — an engine inside a host never does.
    //
    // Bounded on purpose. A device thread wedged inside a callback (or a host that never returns
    // from processBlock) would otherwise hang the message thread during teardown; giving up after
    // the timeout is strictly better than a deadlock. Returns immediately whenever nothing is
    // clocking the graph — a suspended device callback, a headless test, a hosted engine between
    // blocks.
    static constexpr int kDrainTimeoutMs = 2000;
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32)kDrainTimeoutMs;
    const auto target = renderPassesStarted_.load(std::memory_order_seq_cst);

    int spins = 0;
    while (renderPassesFinished_.load(std::memory_order_acquire) < target) {
        if (juce::Time::getMillisecondCounter() > deadline) {
            jassertfalse; // a render pass outlasted the drain: something is holding the audio thread
            return;
        }
        // A block is milliseconds at most, so spinning wins the common case; fall back to sleeping
        // rather than burning a core if the pass really is long (a huge buffer, a stalled host).
        if (++spins < 1000)
            juce::Thread::yield();
        else
            juce::Thread::sleep(1);
    }
}

void AudioEngine::drainRemoteSinkCalls() noexcept {
    // MESSAGE THREAD. setRemoteMessageSink()'s other half for the two call sites outside any render
    // pass (AudioEngineMidi.cpp's MIDI driver thread, AudioEngineHostMode.cpp's hosted pre-render
    // loop) — see ScopedRemoteSinkCall's doc comment in AudioEngine.h for the ordering argument. A
    // plain in-flight count, unlike drainAudioCallbacks()'s started/finished pair: a device thread
    // delivers discrete messages, never a back-to-back stream, so it really does reach 0 between
    // messages rather than needing a "passes already running" snapshot.
    static constexpr int kDrainTimeoutMs = 2000;
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32)kDrainTimeoutMs;

    int spins = 0;
    while (remoteSinkCallsInFlight_.load(std::memory_order_seq_cst) != 0) {
        if (juce::Time::getMillisecondCounter() > deadline) {
            jassertfalse; // a remote sink call outlasted the drain: something is holding a MIDI/audio thread
            return;
        }
        if (++spins < 1000)
            juce::Thread::yield();
        else
            juce::Thread::sleep(1);
    }
}

void AudioEngine::renderNextBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    // Both entry points (the standalone device callback and the hosted processBlock) funnel through here, so this
    // guard covers every read of the borrowed midiCaptureSink_ / automationRecordState_ pointers below — see
    // drainAudioCallbacks(), which is what an owner destroying either of them waits on. processHostBlock holds an
    // outer one too, for its gate; nesting only makes the drain wait for the outer block.
    const ScopedRenderPass renderPassGuard(*this);
    // Armed only in the run-rtsan build: an allocation, lock or I/O below is reported with its call stack.
    const synth::RealtimeScope realtimeScope;

    // Off by default, in which case this is one pass over the whole buffer and the
    // behaviour is byte-identical to what it was before slicing existed. The scratch check is a
    // belt-and-braces fallback: a callback arriving with more channels than prepare() sized for
    // would otherwise have to allocate, and allocating here is not allowed.
    const int numChannels = buffer.getNumChannels();
    const bool canSlice = numChannels > 0 && buffer.getNumSamples() > kAutomationSliceSamples &&
                          static_cast<std::size_t>(numChannels) <= sliceChannelPointers_.size();

    if (automationSlicingEnabled_.load(std::memory_order_relaxed) && canSlice)
        renderSliced(buffer, midiMessages);
    else
        renderPass(buffer, midiMessages);
    // Read: a later render with no device callback before it (hosted, a bounce) must not see these again.
    midiSourcedBlock_.count = 0;

    // Audio Output's Right borrows Left, sample-exact, while Right is unpatched --
    // render-time only, never a graph edge (see refreshNormalling()). Right after the render pass
    // (so it sees exactly what the graph produced) and BEFORE the master-mute clear just below (so
    // muting still silences both legs) and the non-finite scrub further down (so a borrowed sample is
    // scrubbed the same as a real one). Only when the graph declares a second output channel --
    // a multichannel output past the first pair never normals.
    if (mainProcessorGraph.getTotalNumOutputChannels() >= 2 && buffer.getNumChannels() >= 2 &&
        outputRightNormalledFromLeft_.load(std::memory_order_relaxed))
        buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());

    // Zero-fill AFTER the graph has run (and after every slice, not per slice) so sequencers /
    // LFOs / envelopes keep advancing.
    if (masterMuted_.load(std::memory_order_relaxed))
        buffer.clear();
    applyLoadGate(buffer);

    // The Sounds view's preview, summed AFTER the master mute and the load gate so the song's volume, mute and master
    // effects never reach it. A bounce suspends it (BounceGuards.h). Only Main gets it: the outputs past it carry the
    // strips routed there. Before the scrub below, which stays the one place a bad sample is caught.
    soundPreview_.process(buffer,
                          std::min({2, buffer.getNumChannels(), mainProcessorGraph.getTotalNumOutputChannels()}),
                          previewBlockInfo_);

    // The LAST write to `buffer` before either caller hands it to hardware or the host --
    // audioDeviceIOCallbackWithContext's `buffer` aliases the device's own output pointers, and
    // processHostBlock's `buffer` IS the host's buffer, so nothing runs on this data after this
    // returns. Both host modes funnel through renderNextBlock (this function), so this is the one
    // place a guard here cannot be bypassed by graph topology -- unlike a per-module check, it
    // still catches a NaN/Inf sample when MasterModule is bypassed, muted, or absent from the graph
    // entirely (createDefaultPatch's patch has no Master node until a channel splices one in).
    // Scoped to the graph's declared OUTPUT channels only, same reasoning as runFeedbackGuard just
    // above: channels past that count are scratch, not something that reaches a listener.
    scrubNonFiniteOutput(buffer, std::min(buffer.getNumChannels(), mainProcessorGraph.getTotalNumOutputChannels()));
}

// While a project is opening on screen the gate is closed and the output is silent, the graph still running (the same
// spot as the master mute). Once it opens the output ramps from silence to full over kLoadGateRampMs, so a patch that
// starts mid-note does not click in. The gain lives on the audio thread; only the open flag crosses threads.
void AudioEngine::applyLoadGate(juce::AudioBuffer<float>& buffer) noexcept {
    constexpr double kLoadGateRampMs = 15.0;
    if (!loadGateOpen_.load(std::memory_order_acquire)) {
        buffer.clear();
        loadGateGain_ = 0.0f;
        return;
    }
    if (loadGateGain_ >= 1.0f)
        return;
    const double rate = mainProcessorGraph.getSampleRate() > 0.0 ? mainProcessorGraph.getSampleRate() : 44100.0;
    const float step = (float)(1000.0 / (kLoadGateRampMs * rate));
    // The ramp may end mid-block: only its own samples are scaled, the rest of the block is left at full level.
    const int n = std::min(buffer.getNumSamples(), (int)std::ceil((1.0f - loadGateGain_) / step));
    const float end = std::min(1.0f, loadGateGain_ + step * (float)n);
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        buffer.applyGainRamp(ch, 0, n, loadGateGain_, end);
    loadGateGain_ = n < buffer.getNumSamples() ? 1.0f : end;
}

void AudioEngine::renderPass(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages, int inputSampleOffset) {
    // The one clock site: both the standalone device callback and the hosted processBlock funnel
    // through here, so the transport advances exactly once per render pass in either mode. Must run
    // before the graph so every node renders against this pass's position. Gated on the runtime
    // setting too: disabling it mid-session simply freezes the transport in place.
    if (transportEnabled_.load(std::memory_order_relaxed))
        transport.tick(buffer.getNumSamples());

    // The clock hardware synths follow: only a live device block sends it (never a bounce or a hosted block).
    if (renderingDeviceBlock_ && transportEnabled_.load(std::memory_order_relaxed)) {
        const auto& blockInfo = transport.getCurrentBlockInfo();
        const double latencyMs =
            blockInfo.sampleRate > 0.0 ? 1000.0 * getOutputLatencySamples() / blockInfo.sampleRate : 0.0;
        hardwareMidi_->clock().onBlock(blockInfo, callbackWallMs_, inputSampleOffset, latencyMs);
    }

    // Open this pass's timeline snapshot, exactly like the tick, and park it on the
    // transport so every node can reach it through the playhead it already has (see
    // TransportService::setCurrentTimelineSnapshot). Exactly one beginAudioBlock() per RENDER PASS
    // is the epoch-reclamation contract (it used to read "per callback"; with slicing on, a
    // callback is several passes — the contract is unchanged, only the unit is named more
    // precisely, and slicing only makes the epoch advance faster). The borrowed reference must not
    // outlive this pass, which is why the transport's copy is overwritten at the top of the next
    // one. Deliberately NOT gated on transportEnabled_: freezing the transport is a musical
    // decision, and stalling reclamation with it would let retired snapshots pile up for as long as
    // the setting is off.
    const auto& opened = timelineSnapshots.beginAudioBlock();
    // An edit being tried out is for the ears only: a render to a file reads the document's own notes.
    const bool ownNotesOnly = opened.withoutAudition != nullptr && transport.areAuditionsSuspended();
    transport.setCurrentTimelineSnapshot(ownNotesOnly ? opened.withoutAudition.get() : &opened);

    // The second passenger on the same carrier. Unlike the snapshot this pointer is not
    // per-block — the streamer lives as long as the engine does — but it is installed here, beside
    // the snapshot, so the two always arrive together and a node never sees one without the other.
    transport.setAudioClipStreamer(&clipStreamer_);

    // The single MIDI-recording capture point. `midiMessages` here is already the buffer
    // that BOTH standalone (collector drain, see audioDeviceIOCallbackWithContext) and hosted
    // (delivered directly by the host into processHostBlock) modes converge on before the graph
    // ever sees it — the one place every external MIDI message is guaranteed to appear exactly
    // once. This must never read the ExternalMidiModule pushMidiMessage() copies
    // handleIncomingMidiMessage also makes (those flow only inside that module's own processing,
    // never through this buffer) — recording from both paths would double-record any note whose
    // source also has an ExternalMidi node bound to it.
    // Loaded ONCE into a local, here, and used only within this pass — the pointer is borrowed, and
    // the in-flight guard in renderNextBlock is what makes that borrow safe against an owner
    // destroying the recorder (acquire pairs with the setter's publish).
    // The per-device notes ride along, windowed to this pass's slice of the callback.
    if (auto* recorder = midiCaptureSink_.load(std::memory_order_acquire))
        recorder->captureBlock(
            midiMessages, transport.getCurrentBlockInfo(),
            {midiSourcedBlock_.events.data(), midiSourcedBlock_.count, inputSampleOffset, buffer.getNumSamples()});

    // Push this pass's automation values into their bound parameters, after the tick (so the
    // beat position is this pass's) and before the graph (so every node reads the automated value
    // in the same pass it was written).
    // The recorder's audio-visible half rides along so per-lane record modes and in-flight
    // gesture claims are honoured. Null unless an owner installed a recorder.
    // The UI reflection feed rides along too, so a slider can follow automation without a
    // notifying write. Always passed (see getAutomationUiFeed()) — nothing drains it without a
    // GraphEditor around to do so, so a headless render pass just fills a ring nobody reads.
    automationApplier_.applyBlock(automationBindings_.beginAudioBlock(), transport.getCurrentBlockInfo(),
                                  automationRecordState_.load(std::memory_order_acquire), &automationUiFeed_);

    // The macros' snapshot rings, after the lanes that may move them and before anything renders with them.
    macroSnapshots_.beginAudioBlock().play(buffer.getNumSamples());

    // Deliberately OUTSIDE the timeline flag: device input is not a timeline feature.
    // Point the playhead at this pass's slice of the captured input before the graph runs, and
    // take it away immediately after — nothing outside a render pass may read those pointers.
    publishDeviceInputForPass(inputSampleOffset, buffer.getNumSamples());
    // This pass's slice of the same snapshot goes to every input take, anchored where the tap anchors.
    pushInputTakes(inputSampleOffset, buffer.getNumSamples());
    publishInputMonitorContext();

    // Deliberately OUTSIDE the timeline flag for the same reason as the device-input
    // publish above: whether Audio Input's graph output is gated is an input-path property, not a
    // timeline one. Read once per render pass and handed to the carrier BEFORE the graph runs, so
    // every module — and the feedback guard below — agree on the same answer this pass.
    const bool monitoringEnabledThisPass = inputMonitoringEnabled_.load(std::memory_order_relaxed);
    transport.setInputMonitoringEnabledForBlock(monitoringEnabledThisPass);

    // The mixer solo gate, same carrier and same once-per-pass rule: every strip and Master's
    // Direct input read one answer for the whole pass. See refreshSoloGate().
    transport.setMixerSoloActiveForBlock(soloedStripCount_.load(std::memory_order_relaxed) > 0);

    // The project's pan law, same once-per-pass carrier rule -- every MONO ChannelStripModule
    // reads one answer for the whole pass. See setMixerPanLaw().
    transport.setMixerPanLawCompensatedForBlock(mixerPanLaw_.load(std::memory_order_relaxed) ==
                                                synth::MixerPanLaw::Compensated);

    // A live device block may render on the track workers (the app's Render cores setting; never offline, so a
    // bounce stays byte-identical); they fall back here whenever they cannot take the block or the graph's topology
    // changed since their plan was built. A project at rest (stopped, no MIDI, output silent for a moment) also
    // renders here, so the workers sleep instead of waking on every device block: the output is the same bits, and
    // Play, a note or any sound puts the next block back on the workers.
    // Strips routed past Main write their sound into these during the graph; silence them first so a strip that did
    // not render this pass (just removed) leaves nothing behind.
    directOuts_->beginPass(buffer.getNumSamples());
    hardwareMidi_->beginPass(renderingDeviceBlock_);
    const bool blockPlaying = transport.getCurrentBlockInfo().playing;
    const bool blockHasMidi = !midiMessages.isEmpty() || midiSourcedBlock_.count > 0;
    if (!renderingDeviceBlock_ || trackWorkers_->restGate().atRest(blockPlaying, blockHasMidi) ||
        !trackWorkers_->render(buffer, midiMessages, mainProcessorGraph.getPlayHead())) {
        // The graph's own bookkeeping is JUCE's; each module re-arms the sanitizer for its own render
        // (ModuleBase::processBlock).
        const synth::RealtimePause graphIsJuces;
        mainProcessorGraph.processBlock(buffer, midiMessages);
    }

    // What the Hardware modules left in their slots, timed from where this pass's first sample is heard.
    const double msPerSample =
        mainProcessorGraph.getSampleRate() > 0.0 ? 1000.0 / mainProcessorGraph.getSampleRate() : 0.0;
    hardwareMidi_->finishPass(callbackWallMs_ + msPerSample * (inputSampleOffset + getOutputLatencySamples()),
                              msPerSample);

    // Every strip slot records what its channel strip just tapped, anchored where pushInputTakes anchored.
    inputRecorder_.pushStripSlots(buffer.getNumSamples(), transport.getCurrentBlockInfo().blockStartSample,
                                  transport.getCurrentBlockInfo().looping);

    // The output peak the Master column reads once Master has inserts. Latched HERE -- straight after the graph,
    // before the metronome click -- so it is exactly what left the master chain and never includes the click. One
    // store per pass (a sliced pass stores once per slice; the latch keeps the loudest), no allocation, no lock.
    // Right falls back to left for a mono buffer (see docs/mixer/meters.md).
    if (const int numChannels = buffer.getNumChannels(); numChannels > 0 && buffer.getNumSamples() > 0) {
        const int numSamples = buffer.getNumSamples();
        const float left = buffer.getMagnitude(0, 0, numSamples);
        outputMeterLatches_[0].storeBlockPeak(left);
        const float right = numChannels > 1 ? buffer.getMagnitude(1, 0, numSamples) : left;
        outputMeterLatches_[1].storeBlockPeak(right);
        trackWorkers_->restGate().noteBlock(blockPlaying, blockHasMidi, std::max(left, right), numSamples,
                                            transport.getCurrentBlockInfo().sampleRate);
        measureMasterLoudness(buffer, blockPlaying && transportEnabled_.load(std::memory_order_relaxed));
    }

    // The strips routed past Main, straight onto their outputs: after Master's meter (they are not in the main mix)
    // and before the master mute, the load gate and the scrub in renderNextBlock, which treat them as any output.
    directOuts_->mixInto(buffer, mainProcessorGraph.getTotalNumOutputChannels());

    transport.setDeviceInputForBlock(nullptr, 0, 0);

    // The metronome click, generated from the transport and summed POST-graph — after the
    // graph has produced its own output (so the click can never appear in anything the graph itself
    // taps or that a bounce renders from inside the graph — see BounceExporter's force-off guard)
    // and BEFORE renderNextBlock's master-mute zero-fill, which runs after renderPass/renderSliced
    // return. That ordering is deliberate: master mute clears the WHOLE buffer, so it silences the
    // click along with everything else the engine produces, exactly as it silences the graph.
    metronome_.setRecording(recordingEngaged_.load(std::memory_order_relaxed) || inputRecorder_.isAnyCapturing());
    // On Main only: outputs past it carry the strips routed there and nothing else.
    juce::AudioBuffer<float> mainPair(buffer.getArrayOfWritePointers(), std::min(2, buffer.getNumChannels()),
                                      buffer.getNumSamples());
    metronome_.renderClicks(mainPair, transport.getCurrentBlockInfo());

    // The first pass of the callback fixes where a preview loop aligns to; later slices of the same callback keep it.
    if (inputSampleOffset == 0) {
        previewBlockInfo_ = transport.getCurrentBlockInfo();
        previewBlockInfo_.playing = previewBlockInfo_.playing && transportEnabled_.load(std::memory_order_relaxed);
    }

    // The feedback guard. Post-graph (so it sees exactly what would reach the speakers,
    // metronome click included) and pre-master-mute (renderNextBlock's zero-fill runs after this
    // returns) — ungated, like the monitoring flag above.
    runFeedbackGuard(buffer, monitoringEnabledThisPass);
}

// The main pair only: outputs past it are direct outs. renderNextBlock copies the left leg onto a right one with
// nothing wired to it after this, so such a mix is measured as it will be heard, on both sides.
void AudioEngine::measureMasterLoudness(const juce::AudioBuffer<float>& buffer, bool rolling) noexcept {
    const bool stereo = std::min(buffer.getNumChannels(), mainProcessorGraph.getTotalNumOutputChannels()) > 1;
    const float* left = buffer.getReadPointer(0);
    const float* right = !stereo ? nullptr : isOutputRightNormalledFromLeft() ? left : buffer.getReadPointer(1);
    masterLoudness_->process(left, right, buffer.getNumSamples(), transport.getCurrentBlockInfo().sampleRate, rolling);
}

void AudioEngine::runFeedbackGuard(juce::AudioBuffer<float>& buffer, bool monitoringEnabledThisPass) noexcept {
    // Never evaluates while monitoring is disabled — a loud synth alone can never trip it. Reset the
    // run rather than merely skipping: a run that was building up before monitoring was switched off
    // must not survive into whenever it's switched back on.
    if (!monitoringEnabledThisPass) {
        feedbackGuardConsecutiveSamples_ = 0;
        return;
    }

    // Scope the peak scan to the graph's OUTPUT channels (mainProcessorGraph.getTotalNumOutputChannels(),
    // set by setPlayConfigDetails in both host modes) rather than every channel `buffer` carries: a
    // device with more inputs than outputs parks the extra input channels past the output count in
    // this same render buffer (see audioDeviceIOCallbackWithContext), and a hot mic sitting there
    // unconnected to anything is not feedback — it never reaches the speakers.
    const int numChannels = std::min(buffer.getNumChannels(), mainProcessorGraph.getTotalNumOutputChannels());
    const int numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0) {
        feedbackGuardConsecutiveSamples_ = 0;
        return;
    }

    float peak = 0.0f;
    for (int channel = 0; channel < numChannels; ++channel)
        peak = std::max(peak, buffer.getMagnitude(channel, 0, numSamples));

    if (peak < kFeedbackPeakThreshold) {
        feedbackGuardConsecutiveSamples_ = 0;
        return;
    }

    feedbackGuardConsecutiveSamples_ += numSamples;

    const double sampleRate = transport.getSampleRate();
    const double consecutiveSeconds = sampleRate > 0.0 ? (double)feedbackGuardConsecutiveSamples_ / sampleRate : 0.0;
    if (consecutiveSeconds < kFeedbackSustainSeconds)
        return;

    // Tripped. Disable monitoring — the SAME flag AudioInputModule reads next render pass and the
    // one MainComponent's poll will see and stop re-enabling — latch the one-shot report for the UI,
    // and zero THIS block's output immediately rather than waiting for the disabled flag to take
    // effect next render pass (which could be a full device block away). The whole block, not just
    // from some in-block sample: the peak was measured over the whole block, so there is no single
    // sample position to call "the" trip point.
    inputMonitoringEnabled_.store(false, std::memory_order_relaxed);
    audioInputGuardLatched_.store(true, std::memory_order_relaxed);
    feedbackGuardTripped_.store(true, std::memory_order_relaxed);
    buffer.clear();
    feedbackGuardConsecutiveSamples_ = 0;
}

void AudioEngine::renderSliced(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    const int numChannels = buffer.getNumChannels();
    const int totalSamples = buffer.getNumSamples();

    for (int offset = 0; offset < totalSamples; offset += kAutomationSliceSamples) {
        const int sliceLength = std::min(kAutomationSliceSamples, totalSamples - offset);

        for (int channel = 0; channel < numChannels; ++channel)
            sliceChannelPointers_[static_cast<std::size_t>(channel)] = buffer.getWritePointer(channel) + offset;

        // A view, not a copy: this ctor wraps the caller's channel pointers and allocates nothing.
        juce::AudioBuffer<float> sliceView(sliceChannelPointers_.data(), numChannels, sliceLength);

        // Re-base this slice's MIDI to slice-relative positions. clear() keeps the storage
        // ensureSize() reserved in prepare, and the (data, numBytes, position) overload of addEvent
        // avoids constructing a juce::MidiMessage (which would allocate for a sysex).
        sliceMidi_.clear();
        for (const auto metadata : midiMessages) {
            if (metadata.samplePosition >= offset && metadata.samplePosition < offset + sliceLength)
                sliceMidi_.addEvent(metadata.data, metadata.numBytes, metadata.samplePosition - offset);
        }

        renderPass(sliceView, sliceMidi_, offset);
    }
}

void AudioEngine::captureDeviceInput(const float* const* inputChannelData, int numInputChannels,
                                     int numSamples) noexcept {
    deviceInputChannelsThisBlock_ = 0;

    if (inputChannelData == nullptr || numInputChannels <= 0 || numSamples <= 0)
        return;

    // Longer than the snapshot was sized for: publish nothing rather than allocate or copy a
    // truncated block that would make the module render this block's tail as silence.
    if (numSamples > deviceInputSnapshot_.getNumSamples())
        return;

    const int channels =
        std::min({numInputChannels, deviceInputSnapshot_.getNumChannels(), (int)deviceInputPointers_.size()});

    for (int channel = 0; channel < channels; ++channel) {
        const float* src = inputChannelData[channel];
        float* dest = deviceInputSnapshot_.getWritePointer(channel);
        if (src != nullptr)
            std::copy(src, src + numSamples, dest);
        else
            std::fill(dest, dest + numSamples, 0.0f);
    }

    deviceInputChannelsThisBlock_ = channels;
    storeInputPeaks(channels, numSamples);
}

void AudioEngine::publishDeviceInputForPass(int sampleOffset, int numSamples) noexcept {
    const int offset = std::max(0, sampleOffset);
    if (deviceInputChannelsThisBlock_ <= 0 || numSamples <= 0 ||
        offset + numSamples > deviceInputSnapshot_.getNumSamples()) {
        transport.setDeviceInputForBlock(nullptr, 0, 0);
        return;
    }

    for (int channel = 0; channel < deviceInputChannelsThisBlock_; ++channel)
        deviceInputPointers_[(std::size_t)channel] = deviceInputSnapshot_.getReadPointer(channel) + offset;

    transport.setDeviceInputForBlock(deviceInputPointers_.data(), deviceInputChannelsThisBlock_, numSamples);
}
