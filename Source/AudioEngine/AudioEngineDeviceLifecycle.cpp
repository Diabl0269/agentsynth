// Concern: device lifecycle & stream format — construction, initialise/shutdown, the device-callback prepare path
// (audioDeviceAboutToStart/Stopped), and the scratch/format-change hooks they call.

#include "AudioEngine.h"
#include "AudioEngine/AuditionMonitor.h"
#include "AudioEngine/CableProbe.h"
#include "AudioEngine/DirectOutBus.h"
#include "AudioEngine/HardwareMidiOut.h"
#include "AudioEngine/MidiInputChoices.h"
#include "AudioEngine/MidiPortNames.h"
#include "AudioEngine/NoAudioDeviceType.h"
#include "AudioEngine/SilentAudioDevice.h"
#include "AudioEngine/SilentAudioDeviceInputs.h"
#include "AudioEngine/TrackWorkerRender.h"
#include "DeviceInputEnable.h"
#include "DeviceStateInputs.h"
#include "MacroSnapshotLatch.h"
#include "Mixer/MasterLoudness.h"
#include "Modules/ADSRModule.h"
#include "Modules/AudioInputModule.h"
#include "Modules/FX/DelayModule.h"
#include "Modules/FX/DistortionModule.h"
#include "Modules/FX/ReverbModule.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/MidiKeyboardModule.h"
#include "Modules/OscillatorModule.h"
#include "Modules/RecordTapModule.h"
#include "Modules/SequencerModule.h"
#include "Modules/VCAModule.h"
#include "PresetManager.h"
#include "Timeline/MidiRecorder.h"
#include <algorithm>

AudioEngine::AudioEngine(HostMode mode)
    : hostMode_(mode)
    , cableProbe_(std::make_unique<synth::CableProbe>())
    , watchedTap_(std::make_unique<synth::CableTap>())
    , directOuts_(std::make_unique<synth::DirectOutBus>())
    , hardwareMidi_(std::make_shared<synth::HardwareMidiOut>(
          mainProcessorGraph, midiInputSources_,
          [this] {
              std::vector<synth::MidiPortRef> open;
              for (const auto& input : midiInputs)
                  open.push_back({input->getIdentifier(), input->getName()});
              for (const auto& injected : injectedMidiSources_) // an injected source is its own name
                  open.push_back({injected, injected});
              return open;
          }))
    , masterLoudness_(std::make_unique<synth::MasterLoudness>()) {
    midiInputChoices_ = std::make_unique<synth::MidiInputChoices>();
    // Install the transport as the graph's playhead exactly once, here. JUCE's
    // AudioProcessorGraph re-applies graph.getPlayHead() to every node processor on every render
    // pass, so every module — including nodes re-created later by a preset load or an undo restore
    // — sees it through the standard getPlayHead() API. No per-node injection, and nothing to
    // re-wire when the graph's node set changes.
    mainProcessorGraph.setPlayHead(&transport);
    trackWorkers_ = std::make_unique<synth::TrackWorkerRender>();
    auditionMonitor_ = std::make_unique<synth::AuditionMonitor>(
        mainProcessorGraph, [this] { return transport.getPositionSnapshot().playing; });
    // Every node/connection change broadcasts (asynchronously, coalesced); the key-input
    // publication hangs off it so it holds in the app AND the plugin (changeListenerCallback).
    mainProcessorGraph.addChangeListener(this);
    startTimerHz(10);
}

AudioEngine::~AudioEngine() {
    stopTimer();
    auditionMonitor_.reset();
    mainProcessorGraph.removeChangeListener(this);
    shutdown();
}

void AudioEngine::initialise() {
    // Hosted mode: the plugin wrapper owns the audio clock and forwards the host's MIDI, so we
    // skip device/MIDI acquisition entirely and only build the initial patch. prepareForHost()
    // supplies the real sample rate/channel count later, since there is no device to ask.
    if (!isHosted()) {
        if (audioDeviceDisabled_ && !silentAudioDevice_) {
            // Disabled launch: skip initialiseDevices() entirely, so no audio device,
            // no MIDI input, and no mic-permission prompt is ever touched. Take the exact same
            // no-device placeholder the "no usable audio device" branch below falls back to, and
            // reset the MIDI collector the same way initialiseDevices() would for a device-less
            // engine (it asserts on a 0 Hz rate; nothing ever drains it here since a render pass
            // never runs without a device, but keep it in the state every other code path expects).
            mainProcessorGraph.setPlayConfigDetails(0, 2, 44100.0, 512);
            midiMessageCollector.reset(44100.0);
        } else {
            initialiseDevices(silentAudioDevice_ ? nullptr : savedDeviceState_.get());
            // A machine with NO usable audio device (headless Linux, CI) never receives the
            // audioDeviceAboutToStart() that normally configures the graph before the patch is
            // built below. Unconfigured, the "Audio Output" IO node snapshots 0 channels and every
            // connection into it is rejected as out-of-range — silently gutting the default patch.
            // Mirror the hosted placeholder; a device appearing later reconfigures on start.
            if (deviceManager.getCurrentAudioDevice() == nullptr)
                mainProcessorGraph.setPlayConfigDetails(0, 2, 44100.0, 512);
        }
        hardwareMidi_->setPortsAllowed(!audioDeviceDisabled_ && !silentAudioDevice_ && realAudioDevicesAllowed());
    } else {
        // A default-constructed AudioProcessorGraph reports 0 output channels until something
        // sets its channel layout. The graph's "Audio Output" IO node snapshots that count once,
        // the moment it's added below (AudioGraphIOProcessor::setParentGraph) — so any patch
        // connection into it made before the host's first prepareToPlay() would otherwise be
        // rejected as out-of-range and silently dropped. Standalone gets this for free from
        // audioDeviceAboutToStart(), which always runs before the patch is built; mirror it here
        // with the same placeholder (0 in / 2 out) the plugin's BusesProperties declares.
        // prepareForHost() reconciles this with the host's real layout before playback starts.
        mainProcessorGraph.setPlayConfigDetails(0, 2, 44100.0, 512);
    }

    if (!synth::PresetManager::loadDefaultPreset(mainProcessorGraph)) {
        createDefaultPatch(); // Fallback
    }
}

// Hands the engine the device setup an earlier session persisted (a juce::AudioDeviceManager
// "DEVICESETUP" element, as produced by getDeviceManager().createStateXml() and handed to the
// owner through onDeviceStateChanged below). With a state set, initialise() restores it; with none
// — a fresh install, or any install whose user has never touched the Audio tab — initialise() takes
// exactly the path it always took, so audio INPUT stays off until the user opts in. There is no
// migration step for existing users: "no saved state" IS the legacy behaviour.
//
// A setter rather than an initialise(const XmlElement*) overload because both of MainComponent's
// initialise() call sites (the runtime-permission callback and the direct one) would otherwise have
// to carry the argument, and because the engine keeps the state for any later re-initialise.
//
// Repaired with synth::stripUnusedInputDevice() before it is stored, not just on the way
// out (changeListenerCallback below) -- a state saved by an older build of this app, before this
// fix existed, can still be sitting in the user's settings file naming an input device it never
// actually enabled. Repairing it here means the very next launch that loads it is already safe,
// with no separate migration step.
void AudioEngine::setSavedDeviceState(std::unique_ptr<juce::XmlElement> state) {
    if (state != nullptr) {
        synth::stripUnusedInputDevice(*state);
        synth::stripEditorOnlyMidiPorts(*state); // the device manager opens what its state names
    }
    savedDeviceState_ = std::move(state);
}

// False with no saved state at all -- there is nothing to open input on. See
// synth::deviceStateEnablesInput(); this is the accessor MainComponent::initialiseAudioEngine
// gates the mic-permission request on, so a launch that only ever restores an output device never
// asks for microphone access.
bool AudioEngine::savedDeviceStateEnablesInput() const {
    return savedDeviceState_ != nullptr && synth::deviceStateEnablesInput(*savedDeviceState_);
}

// An automation launch (--no-audio-device / AGENTSYNTH_NO_AUDIO_DEVICE) must never trigger
// the macOS mic-permission TCC prompt or fight an agent for the audio hardware, so this has to stop
// initialise() from calling initialiseDevices() at all -- opening a device and then immediately
// closing it would still have shown the prompt. Message-thread only, and must be called before
// initialise(); flipping it afterward has no effect on an already-initialised engine.
// Off, a test engine never receives messages from other processes' virtual sources or the machine's real devices.
// openMidiInput() and ensureMidiDeviceOpen() are unaffected, so a test opens its own source by name.
namespace {
std::atomic<bool> openAllMidiInputs{true};
std::atomic<bool> realAudioDevicesAllowedFlag{true};
} // namespace
void AudioEngine::setOpenAllMidiInputsForTest(bool open) noexcept { openAllMidiInputs.store(open); }
bool AudioEngine::openAllMidiInputsEnabled() noexcept { return openAllMidiInputs.load(); }
// Off, a test engine's device manager only knows a type with no devices (juce::AudioDeviceManager builds the platform's
// real types only while its type list is empty), so initialise() opens no output and a test that plays can never be
// heard. The engine otherwise behaves exactly as on a headless machine. The shipped app never calls the setter.
void AudioEngine::setRealAudioDevicesAllowedForTest(bool allowed) noexcept {
    realAudioDevicesAllowedFlag.store(allowed);
}
bool AudioEngine::realAudioDevicesAllowed() noexcept { return realAudioDevicesAllowedFlag.load(); }
void AudioEngine::setAudioDeviceDisabled(bool disabled) noexcept { audioDeviceDisabled_ = disabled; }
bool AudioEngine::isAudioDeviceDisabled() const noexcept { return audioDeviceDisabled_; }

// The silent device type goes in BEFORE initialise(): a manager that already lists a type never creates the platform
// ones (createDeviceTypesIfNeeded runs only on an empty list), so no CoreAudio/WASAPI object exists in the process.
void AudioEngine::setSilentAudioDevice(bool silent) noexcept { silentAudioDevice_ = silent; }
bool AudioEngine::usesSilentAudioDevice() const noexcept { return silentAudioDevice_; }
void AudioEngine::setSilentDeviceState(std::unique_ptr<juce::XmlElement> state) {
    silentDeviceState_ = std::move(state);
}

void AudioEngine::initialiseDevices(const juce::XmlElement* savedDeviceState) {
    if (!silentAudioDevice_ && !realAudioDevicesAllowed())
        deviceManager.addAudioDeviceType(std::make_unique<synth::NoAudioDeviceType>());
    if (silentAudioDevice_) {
        // Restores only a Silent-typed setup handed to setSilentDeviceState (never the user's real device state), and
        // 0 inputs can never ask for a mic. Its `silentOutputLatency` attribute is not JUCE's: it goes to the type.
        auto type = synth::makeSilentDeviceType(silentDeviceState_.get(), *deviceTransports_);
        if (silentDeviceState_ != nullptr)
            type->setOutputLatency(silentDeviceState_->getIntAttribute("silentOutputLatency", 0));
        deviceManager.addAudioDeviceType(std::move(type));
        if (silentDeviceState_ != nullptr)
            deviceManager.initialise(0, 2, silentDeviceState_.get(), /*selectDefaultDeviceOnFailure*/ true);
        else
            deviceManager.initialiseWithDefaultDevices(0, 2);
    } else if (savedDeviceState != nullptr) {
        // Restore the user's own device setup — which is the only way audio INPUT ever gets
        // enabled, since the Audio tab writes the channel mask into this XML the moment the user
        // ticks an input channel (juce::AudioDeviceSelectorComponent sets useDefaultInputChannels
        // = false, and juce::AudioDeviceManager then persists "audioDeviceInChans").
        //
        // The 0 input channels NEEDED is load-bearing, and deliberately not 2: it is the count JUCE
        // falls back to whenever the saved setup does NOT pin its input channels (a state saved
        // after the user changed only their output device or sample rate) and whenever the saved
        // device can't be opened at all (interface unplugged — selectDefaultDeviceOnFailure below
        // re-runs with these same counts). Asking for 2 there would silently switch a microphone on
        // for a user who never asked for one. It costs nothing when the saved state IS explicit:
        // juce::AudioDeviceManager::setAudioDeviceSetup re-derives the needed count from the mask.
        juce::XmlElement state(*savedDeviceState);
        synth::preferWiredInput(deviceManager, state, inputLayout_.pickedInput(), *deviceTransports_);
        deviceManager.initialise(0, 2, &state, /*selectDefaultDeviceOnFailure*/ true);
    } else {
        // No saved state — a fresh install, or an existing user who has never touched the Audio
        // tab. This is byte-identical to what initialise() has always done (output only, input
        // hard-off), which is what makes this need no migration step: absence of state IS the
        // legacy behaviour, and inputs stay opt-in.
        deviceManager.initialiseWithDefaultDevices(0, 2);
    }

    deviceManager.addAudioCallback(this);
    deviceCallbackAttached_ = true;

    // Persist-on-change: every device/rate/channel change the user makes broadcasts here,
    // and changeListenerCallback hands the new state to whoever installed onDeviceStateChanged.
    deviceManager.addChangeListener(this);

    // Initialise MIDI input collector
    // With no device the setup reports 0 Hz, which MidiMessageCollector::reset asserts on;
    // collected messages are only consumed from render passes, which a device-less engine
    // never runs, so the placeholder rate is inert.
    const double collectorRate = deviceManager.getAudioDeviceSetup().sampleRate;
    midiMessageCollector.reset(collectorRate > 0.0 ? collectorRate : 44100.0);

    // Enable all available MIDI inputs by default
    if (openAllMidiInputsEnabled() && !silentAudioDevice_)
        for (auto& info : availableMidiInputs())
            openMidiInput(info);
}

void AudioEngine::changeListenerCallback(juce::ChangeBroadcaster* source) {
    // The graph's own topology broadcast, in BOTH host modes: republish which Compressor/Gate key
    // inputs have a cable, so plugging or unplugging a key switches the detector. Right-borrows-Left
    // normalling rides the same broadcast for the same reason: a plain canvas cable drag/unplug on Audio
    // Output or a Dual I/O module's input never reaches publishTimeline() (MainComponent's own
    // reconcileTimelineBindingsOnly() deliberately does not publish -- see
    // MainComponentTimeline.cpp), so refreshNormalling() would otherwise see a stale flag and
    // renderNextBlock would overwrite a freshly-patched Right with a copy of Left.
    if (source == &mainProcessorGraph) {
        heardVoiceNodes_.reset();
        trackWorkers_->graphChanged(mainProcessorGraph);
        refreshMacroSnapshots(); // a paste or a new map on the canvas reaches no publishTimeline()
        refreshSidechainKeys();
        refreshNormalling();
        refreshMidiWiring();
        refreshExternalMidiNodes();
        refreshAudioInputGate();
        refreshOutputRouting();
        hardwareMidi_->refresh();
        askForTimelineWhenDrumKitTracksChange();
        return;
    }

    // Only ever subscribed to our own device manager, and only in Standalone mode; both checks are
    // here so a future subscription can't silently start persisting something else's state. The
    // same guard is what makes reconcileMidiInputs() below structurally unreachable in Hosted mode
    // -- HostMode::Hosted never opens hardware MIDI itself (Source/CLAUDE.md).
    if (isHosted() || source != &deviceManager)
        return;

    replaceFallbackBluetoothInput();

    if (onDeviceStateChanged) {
        // createStateXml() itself can come back naming an input device the user never
        // actually enabled (JUCE's updateXml() always writes audioInputDeviceName, and its own
        // default-device fill-in can put a real mic there even for an output-only change) -- strip
        // it here, at the source, so nothing downstream (the persisted settings key, a future
        // restore) ever sees an input name that was never opted into.
        auto state = deviceManager.createStateXml();
        if (state != nullptr)
            synth::stripUnusedInputDevice(*state);
        onDeviceStateChanged(std::move(state));
    }

    // A silent-device engine opens no MIDI input, whatever the manager reports.
    if (silentAudioDevice_)
        return;

    // This broadcast is also JUCE's only signal that the Audio tab's MIDI Input list
    // changed -- a device ticked (or one that reappears after a reconnect) after
    // initialiseDevices()'s one-shot launch loop ran must still reach MIDI Learn/MIDI Remote and
    // general MIDI input. See reconcileMidiInputs() (AudioEngineMidi.cpp) for what "reconcile"
    // does and does not do.
    const bool inputsChanged = reconcileMidiInputs();
    hardwareMidi_->devicesChanged(); // after the inputs: a port's own keys come in on one of them
    if (inputsChanged && onMidiDevicesChanged)
        onMidiDevicesChanged();
}

void AudioEngine::shutdown() {
    // Fire first, before anything below is touched -- this is what makes shutdown() safe
    // to call directly from ANY caller (a test, a future/hosted code path) without the caller
    // having to separately remember to detach UI-owned parameter attachments first. See the
    // member's own doc comment in AudioEngine.h.
    if (onBeforeShutdown)
        onBeforeShutdown();

    if (!isHosted()) {
        deviceManager.removeChangeListener(this);
        deviceManager.removeAudioCallback(this);
        deviceCallbackAttached_ = false;
        hardwareMidi_->releaseAllNotes();
        flushPendingGraphRelease();
#if JUCE_LINUX || JUCE_BSD || JUCE_MAC || JUCE_IOS
        for (auto& input : midiInputs) {
            input->stop();
        }
        midiInputs.clear();
#endif
    }
    // The callback is gone, so no push can race the finalise: every input take's WAV and peaks are written.
    inputRecorder_.stopAll();
    // Hosted mode keeps its inputs closed, so this only matters where a driver thread was delivering; the list holds
    // the nodes alive, so it goes before the graph is cleared.
    {
        std::vector<juce::AudioProcessorGraph::Node::Ptr> released;
        const std::lock_guard<std::mutex> lock(externalMidiNodesLock_);
        released.swap(externalMidiNodes_);
    }
    // The worker plan holds every node too, so it goes before the graph is cleared.
    trackWorkers_->release();
    mainProcessorGraph.clear();

    // Last, after the device callback is gone and the graph is empty: nothing can call
    // beginAudioBlock() any more, which is the precondition reclaimAllUnsafe() demands. The
    // binding tables go too: each holds refcounted Node::Ptrs, so leaving them until the
    // destructor would keep the just-cleared graph's processors alive for no reason.
    timelineSnapshots.reclaimAllUnsafe();
    automationBindings_.reclaimAllUnsafe();
    macroSnapshots_.reclaimAllUnsafe();
    // Same precondition and same place: nothing can render any more, so the streamer's
    // prefetch thread can be stopped and every open reader closed.
    clipStreamer_.releaseAll();
}

void AudioEngine::createDefaultPatch() {
    mainProcessorGraph.clear();
    using AudioGraphIOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;
    // The input side is a real module (max channels fixed, visible jacks following the
    // device) reading the block's captured input off the playhead; the OUTPUT side stays a JUCE IO
    // node, because the graph's output channel count is tied to it.
    auto inputNode = mainProcessorGraph.addNode(std::make_unique<AudioInputModule>());
    auto outputNode =
        mainProcessorGraph.addNode(std::make_unique<AudioGraphIOProcessor>(AudioGraphIOProcessor::audioOutputNode));

    auto sequencerNode = mainProcessorGraph.addNode(std::make_unique<SequencerModule>());
    auto oscillatorNode = mainProcessorGraph.addNode(std::make_unique<OscillatorModule>());
    auto filterNode = mainProcessorGraph.addNode(std::make_unique<FilterModule>());
    auto vcaNode = mainProcessorGraph.addNode(std::make_unique<VCAModule>());
    auto adsrNode = mainProcessorGraph.addNode(std::make_unique<ADSRModule>("Amp Env"));
    auto filterAdsrNode = mainProcessorGraph.addNode(std::make_unique<ADSRModule>("Filter Env"));
    auto lfoNode = mainProcessorGraph.addNode(std::make_unique<LFOModule>());
    auto distortionNode = mainProcessorGraph.addNode(std::make_unique<DistortionModule>());
    auto delayNode = mainProcessorGraph.addNode(std::make_unique<DelayModule>());
    auto reverbNode = mainProcessorGraph.addNode(std::make_unique<ReverbModule>());

    inputNode->properties.set("x", 10.0f);
    inputNode->properties.set("y", 10.0f);
    sequencerNode->properties.set("x", 10.0f);
    sequencerNode->properties.set("y", 80.0f);
    oscillatorNode->properties.set("x", 540.0f);
    oscillatorNode->properties.set("y", 50.0f);
    filterNode->properties.set("x", 830.0f);
    filterNode->properties.set("y", 50.0f);
    vcaNode->properties.set("x", 1120.0f);
    vcaNode->properties.set("y", 50.0f);
    adsrNode->properties.set("x", 540.0f);
    adsrNode->properties.set("y", 450.0f);
    filterAdsrNode->properties.set("x", 830.0f);
    filterAdsrNode->properties.set("y", 450.0f);
    lfoNode->properties.set("x", 10.0f);
    lfoNode->properties.set("y", 560.0f); // clear of the Sequencer card (80 + 454 = 534)
    distortionNode->properties.set("x", 1410.0f);
    distortionNode->properties.set("y", 50.0f);
    delayNode->properties.set("x", 1690.0f);
    delayNode->properties.set("y", 50.0f);
    reverbNode->properties.set("x", 1970.0f);
    reverbNode->properties.set("y", 50.0f);
    outputNode->properties.set("x", 2250.0f);
    outputNode->properties.set("y", 300.0f);

    addModRouting(adsrNode->nodeID, 0, vcaNode->nodeID, 1);
    addModRouting(filterAdsrNode->nodeID, 0, filterNode->nodeID, 1);
    for (int i = 0; i < 4; ++i)
        addEmptyModRouting();

    mainProcessorGraph.addConnection({{sequencerNode->nodeID, juce::AudioProcessorGraph::midiChannelIndex},
                                      {oscillatorNode->nodeID, juce::AudioProcessorGraph::midiChannelIndex}});
    mainProcessorGraph.addConnection({{sequencerNode->nodeID, juce::AudioProcessorGraph::midiChannelIndex},
                                      {adsrNode->nodeID, juce::AudioProcessorGraph::midiChannelIndex}});
    mainProcessorGraph.addConnection({{sequencerNode->nodeID, juce::AudioProcessorGraph::midiChannelIndex},
                                      {filterAdsrNode->nodeID, juce::AudioProcessorGraph::midiChannelIndex}});
    mainProcessorGraph.addConnection({{oscillatorNode->nodeID, 0}, {filterNode->nodeID, 0}});
    mainProcessorGraph.addConnection({{filterNode->nodeID, 0}, {vcaNode->nodeID, 0}});
    mainProcessorGraph.addConnection({{sequencerNode->nodeID, juce::AudioProcessorGraph::midiChannelIndex},
                                      {filterNode->nodeID, juce::AudioProcessorGraph::midiChannelIndex}});
    mainProcessorGraph.addConnection({{vcaNode->nodeID, 0}, {distortionNode->nodeID, 0}});
    mainProcessorGraph.addConnection({{vcaNode->nodeID, 0}, {distortionNode->nodeID, 1}});
    mainProcessorGraph.addConnection({{distortionNode->nodeID, 0}, {delayNode->nodeID, 0}});
    mainProcessorGraph.addConnection({{distortionNode->nodeID, 1}, {delayNode->nodeID, 1}});
    mainProcessorGraph.addConnection({{delayNode->nodeID, 0}, {reverbNode->nodeID, 0}});
    mainProcessorGraph.addConnection({{delayNode->nodeID, 1}, {reverbNode->nodeID, 1}});
    mainProcessorGraph.addConnection({{reverbNode->nodeID, 0}, {outputNode->nodeID, 0}});
    mainProcessorGraph.addConnection({{reverbNode->nodeID, 1}, {outputNode->nodeID, 1}});
}

void AudioEngine::prepareSliceScratch(int numChannels, int blockSize) {
    // Message thread (both prepare paths). Sized with headroom so a host that hands us a wider
    // buffer than it declared still takes the sliced path instead of silently falling back.
    const int channels = std::max(numChannels, 2) + 2;
    sliceChannelPointers_.assign(static_cast<std::size_t>(channels), nullptr);

    // Worst case for one slice is every event in the block landing inside it. juce::MidiBuffer
    // stores 4 bytes of header + the message bytes per event; 16 bytes per event is generous for
    // the note/CC traffic this path sees, and ensureSize is a no-op once the storage is big enough.
    sliceMidi_.clear();
    sliceMidi_.ensureSize(static_cast<std::size_t>(std::max(blockSize, kAutomationSliceSamples)) * 16u);
}

void AudioEngine::handleStreamFormatChange(double newRate, int newBlockSize) {
    // Order matters — see docs/architecture/app-wiring.md#device--sample-rate-changes.
    //
    // 1. TRANSPORT FIRST: every other consumer below, and every module's NEXT processBlock, must see
    //    the new rate consistently once this call returns. TransportService::prepare() keeps the
    //    beat (not the sample) canonical, so the musical position survives untouched; only
    //    the sample-domain mirror of it moves.
    transport.prepare(newRate, newBlockSize);
    midiInputSources_.setSampleRate(newRate);
    onFormatChangeStepForTest(1);

    // 2. METRONOME: a voice ringing across the boundary was computed for the OLD rate (see
    //    Metronome::startClick) and would otherwise continue at the wrong pitch and the wrong
    //    length. See Metronome::resetVoices().
    metronome_.resetVoices();
    soundPreview_.prepare(newRate, newBlockSize);
    onFormatChangeStepForTest(2);

    // 3. STREAMER: hand it the new rate (its rings are in engine-rate frames and each file's
    //    resampling ratio depends on it), which also forces every Track Audio ring to miss until the
    //    prefetch thread has refilled it at the NEW mapping, rather than risk a coincidental hit on
    //    content filled under the OLD one. See AudioClipStreamer::setEngineSampleRate().
    clipStreamer_.setEngineSampleRate(newRate);
    onFormatChangeStepForTest(3);

    // 4. IN-FLIGHT TAKES: neither an audio take's WAV (fixed header rate, written at whatever rate
    //    was active at startCapture()) nor a MIDI take's beat-domain events can honestly span a
    //    format change — an audio take that kept recording across the boundary would mix two actual
    //    sample rates under one header, and there is no clean way to splice that. Rather than try,
    //    flag it here (at the exact moment of the change) so MainComponent's 10 Hz poll finalizes it
    //    through the SAME commit choke points a manual Record-off or a transport stop already use —
    //    see consumeFormatChangedDuringCapture().
    // Input takes are not graph nodes, so they never see a prepareToPlay: they are halted here instead.
    inputRecorder_.latchHaltIfRateDiffers(newRate);
    bool anyCapturing = inputRecorder_.isAnyCapturing();
    for (auto* node : mainProcessorGraph.getNodes()) {
        if (node == nullptr)
            continue;
        if (auto* tap = dynamic_cast<RecordTapModule*>(node->getProcessor())) {
            if (tap->isCapturing()) {
                anyCapturing = true;
                break;
            }
        }
    }
    if (!anyCapturing) {
        if (auto* recorder = midiCaptureSink_.load(std::memory_order_relaxed))
            anyCapturing = recorder->isRecording();
    }
    if (anyCapturing)
        formatChangedDuringCapture_.store(true, std::memory_order_relaxed);
    onFormatChangeStepForTest(4);
}

void AudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device) {
    if (device) {
        const juce::BigInteger activeInputs = device->getActiveInputChannels();
        const juce::BigInteger activeOutputs = device->getActiveOutputChannels();
        const int numInputChannels = activeInputs.countNumberOfSetBits();
        const int numOutputChannels = activeOutputs.countNumberOfSetBits();
        const double sampleRate = device->getCurrentSampleRate();
        const int blockSize = device->getCurrentBufferSizeSamples();

        // A restart that changes nothing about the format keeps the prepared graph: re-preparing every module would
        // reset voices and click. Only the work that hangs off the device object runs again.
        if (graphReleasePending_ && preparedFormat_.matches(sampleRate, blockSize, activeInputs, activeOutputs)) {
            graphReleasePending_ = false;
            pendingReleaseTicks_ = 0;
            deviceInputChannelCount_.store(std::max(0, numInputChannels), std::memory_order_relaxed);
            mapActiveInputs(activeInputs);
            inputDeviceHash_.store(deviceManager.getAudioDeviceSetup().inputDeviceName.hashCode(),
                                   std::memory_order_relaxed);
            deviceInputLatencySamples_.store(device->getInputLatencyInSamples(), std::memory_order_relaxed);
            deviceOutputLatencySamples_.store(device->getOutputLatencyInSamples(), std::memory_order_relaxed);
            trackWorkers_->prepare(mainProcessorGraph, device->getWorkgroup(), sampleRate, blockSize,
                                   (int)deviceChannelPointers_.size());
            noteDeviceOutputs(device);
            refreshOutputRouting();
            return;
        }
        flushPendingGraphRelease();

        mainProcessorGraph.setPlayConfigDetails(numInputChannels, numOutputChannels, sampleRate, blockSize);
        // Before the graph: nodes read the playhead from their first prepared block onwards, so the
        // transport must already be on the device's sample rate when they do. This also
        // resets the metronome, invalidates the clip streamer and flags any in-flight take.
        handleStreamFormatChange(sampleRate, blockSize);
        // Both scratches are sized against max(in, out) — that is the channel count the
        // render buffer has once the device's input is copied into it, so sizing either on the
        // output count alone would make a 2-in/1-out device fall out of the sliced path (and, for
        // the device scratch, force an allocation in the callback).
        prepareDeviceScratch(numInputChannels, numOutputChannels, blockSize);
        prepareSliceScratch(std::max(numInputChannels, numOutputChannels), blockSize);
        prepareDeviceInputSnapshot(numInputChannels, blockSize);
        mapActiveInputs(activeInputs);
        inputDeviceHash_.store(deviceManager.getAudioDeviceSetup().inputDeviceName.hashCode(),
                               std::memory_order_relaxed);
        deviceInputLatencySamples_.store(device->getInputLatencyInSamples(), std::memory_order_relaxed);
        deviceOutputLatencySamples_.store(device->getOutputLatencyInSamples(), std::memory_order_relaxed);
        mainProcessorGraph.prepareToPlay(sampleRate, blockSize);
        trackWorkers_->prepare(mainProcessorGraph, device->getWorkgroup(), sampleRate, blockSize,
                               (int)deviceChannelPointers_.size());
        preparedFormat_ = {true, sampleRate, blockSize, activeInputs, activeOutputs};
        // Before the first block: a strip routed past Main must already point at the outputs this device opened.
        noteDeviceOutputs(device);
        refreshOutputRouting();
    }
}

void AudioEngine::prepareDeviceScratch(int numInputChannels, int numOutputChannels, int blockSize) {
    // Message thread (or whichever thread JUCE prepares the device on) — never the callback. Two
    // spare channels of headroom for the same reason prepareSliceScratch keeps them: a device that
    // hands us a wider block than it declared must not push the callback into allocating.
    const int channels = std::max({numInputChannels, numOutputChannels, 2}) + 2;
    deviceChannelPointers_.assign(static_cast<std::size_t>(channels), nullptr);

    // Sized to hold EVERY channel, not just the ones past the output count: a device may also hand
    // the callback a null pointer for an output channel, and that channel then needs scratch too.
    deviceScratch_.setSize(channels, std::max(blockSize, 1), /*keepExistingContent*/ false,
                           /*clearExtraSpace*/ true, /*avoidReallocating*/ false);
    deviceScratch_.clear();
}

void AudioEngine::prepareDeviceInputSnapshot(int numInputChannels, int blockSize) {
    // Message thread (both prepare paths) — never the callback. Always the full channel width, so
    // a device change that ADDS inputs never has to resize anything from the audio thread; only
    // the per-block "how many did we capture" count varies. Two blocks' worth of length is the same
    // headroom the other scratches keep, for a device or host that overruns what it declared.
    deviceInputSnapshot_.setSize(synth::TransportService::kMaxDeviceInputChannels, std::max(blockSize, 1) * 2,
                                 /*keepExistingContent*/ false, /*clearExtraSpace*/ true,
                                 /*avoidReallocating*/ false);
    deviceInputSnapshot_.clear();
    deviceInputChannelsThisBlock_ = 0;
    deviceInputPointers_.fill(nullptr);
    deviceInputChannelCount_.store(std::max(0, numInputChannels), std::memory_order_relaxed);
    // The host (and any caller without a device) delivers its inputs in order; a device overrides this with its
    // own active-channel mask right after.
    juce::BigInteger inOrder;
    if (numInputChannels > 0)
        inOrder.setRange(0, numInputChannels, true);
    mapActiveInputs(inOrder);
}

// The graph is not released here: CoreAudio restarts a device with no format change as stop then start, and releasing
// would reset every module's voices for nothing. The release waits for the next start (which skips it when the format
// is equal), a bounce suspend, shutdown, or the timer's flush.
void AudioEngine::audioDeviceStopped() {
    deviceInputLatencySamples_.store(0, std::memory_order_relaxed);
    deviceOutputLatencySamples_.store(0, std::memory_order_relaxed);
    deviceInputChannelCount_.store(0, std::memory_order_relaxed);
    deviceInputChannelsThisBlock_ = 0;
    trackWorkers_->release();
    hardwareMidi_->releaseAllNotes(); // no block will come to end them
    masterLoudness_->outputStopped();
    if (preparedFormat_.valid) {
        graphReleasePending_ = true;
        pendingReleaseTicks_ = 0;
    } else {
        mainProcessorGraph.releaseResources();
    }
}

bool AudioEngine::PreparedFormat::matches(double rate, int block, const juce::BigInteger& inputs,
                                          const juce::BigInteger& outputs) const {
    return valid && rate == sampleRate && block == blockSize && inputs == activeInputs && outputs == activeOutputs;
}

// The single point where a deferred release happens.
void AudioEngine::flushPendingGraphRelease() {
    pendingReleaseTicks_ = 0;
    if (!graphReleasePending_)
        return;
    graphReleasePending_ = false;
    preparedFormat_.valid = false;
    mainProcessorGraph.releaseResources();
}
