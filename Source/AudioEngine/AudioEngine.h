#pragma once

#include "AudioEngine/AudioInputLayoutStore.h"
#include "AudioEngine/InputTakeRecorder.h"
#include "AudioEngine/MidiInputSources.h"
#include "AudioEngine/ModulationRoutingTypes.h"
#include "Mixer/MixerPanLaw.h"
#include "Mixer/PeakMeterLatch.h"
#include "Modules/ModuleBase.h"
#include "SoundBrowser/SoundPreviewPlayer.h"
#include "Timeline/AudioClipStreamer.h"
#include "Timeline/AutomationApplier.h"
#include "Timeline/EpochExchange.h"
#include "Timeline/TimelineSnapshotExchange.h"
#include "Timeline/TrackAudioInput.h"
#include "Transport/Metronome.h"
#include "Transport/TransportService.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <vector>

namespace synth::audio {
struct Transports; // AudioEngine/AudioBluetooth.h
std::shared_ptr<Transports> makeTransports();
} // namespace synth::audio

namespace synth {
class AuditionMonitor;     // Forward declaration (Source/AudioEngine/AuditionMonitor.h)
class CableProbe;          // Forward declaration (Source/AudioEngine/CableProbe.h)
struct CableTap;           // Forward declaration (Source/AudioEngine/CableProbe.h)
class TrackWorkerRender;   // Forward declaration (Source/AudioEngine/TrackWorkerRender.h)
class MidiRecorder;        // Forward declaration (Source/Timeline/MidiRecorder.h)
class TimelineDoc;         // Forward declaration (Source/Timeline/TimelineDoc/TimelineDoc.h)
class DirectOutBus;        // Forward declaration (Source/AudioEngine/DirectOutBus.h)
class MidiClockOut;        // Forward declaration (Source/AudioEngine/MidiClockOut.h)
class HardwareMidiOut;     // Forward declaration (Source/AudioEngine/HardwareMidiOut.h)
class MasterLoudness;      // Forward declaration (Source/Mixer/MasterLoudness.h)
class MidiInputChoices;    // Forward declaration (Source/AudioEngine/MidiInputChoices.h)
struct OutputPair;         // Forward declaration (Source/Mixer/OutputPair.h)
struct MacroSnapshotLatch; // Forward declaration (Source/AudioEngine/MacroSnapshotLatch.h)
class PluginScanService;   // Forward declaration (Source/Plugin/Hosting/PluginScanService.h)

namespace midi {
class RemoteMessageSink; // Forward declaration (Source/MidiRemote/RemoteEngine/RemoteMessageSink.h)
} // namespace midi
} // namespace synth

class AudioEngine
    : public juce::AudioIODeviceCallback
    , public juce::MidiInputCallback
    , public juce::ChangeListener
    , private juce::Timer {
public:
    // How the graph is driven.
    //   Standalone — AudioEngine owns an AudioDeviceManager, opens the default output device and
    //                every available MIDI input, and clocks the graph from the device callback.
    //   Hosted     — a plugin wrapper (AgentSynthAudioProcessor) owns the clock. initialise()
    //                touches neither the device manager nor MIDI inputs; the host calls
    //                prepareForHost / processHostBlock / releaseFromHost instead. Opening an audio
    //                device from inside a plugin would fight the host for the hardware, and opening
    //                MIDI inputs directly would double-trigger notes the host already forwards.
    enum class HostMode { Standalone, Hosted };

    explicit AudioEngine(HostMode mode = HostMode::Standalone);
    ~AudioEngine() override;

    void initialise();
    void shutdown();

    // ---- Persisted device state (Standalone only) ----
    // MESSAGE THREAD, before initialise(). Hands the engine the device setup an earlier session
    // persisted; see the .cpp definition for the restore-path and no-saved-state argument.
    void setSavedDeviceState(std::unique_ptr<juce::XmlElement> state);
    bool hasSavedDeviceState() const noexcept { return savedDeviceState_ != nullptr; }

    // False when there is no saved state. See the .cpp definition.
    bool savedDeviceStateEnablesInput() const;

    // Standalone only; call before initialise(). Skips opening any audio/MIDI device (automation launch).
    void setAudioDeviceDisabled(bool disabled) noexcept;
    // Test seam, process-wide: off, initialiseDevices() opens no MIDI input.
    static void setOpenAllMidiInputsForTest(bool open) noexcept;
    static bool openAllMidiInputsEnabled() noexcept;
    // Test seam, process-wide, default true: off, initialiseDevices() gives the device manager a type with no
    // devices, so the engine runs as on a machine with no audio hardware and never opens a real output.
    static void setRealAudioDevicesAllowedForTest(bool allowed) noexcept;
    static bool realAudioDevicesAllowed() noexcept;
    bool isAudioDeviceDisabled() const noexcept;
    // Standalone only; call before initialise(). Renders through SilentAudioDevice on a real audio thread and opens
    // no platform device or MIDI input; takes precedence over setAudioDeviceDisabled.
    void setSilentAudioDevice(bool silent) noexcept;
    bool usesSilentAudioDevice() const noexcept;
    // Message thread, before initialise(). A silent launch restores this DEVICESETUP (rate, block size, the
    // `silentOutputLatency` attribute); without one it opens the defaults. Only a Silent-typed state belongs here.
    void setSilentDeviceState(std::unique_ptr<juce::XmlElement> state);

    // MESSAGE THREAD, installed by the OWNER (MainComponent on the standalone path) before
    // initialise(). Called whenever the AudioDeviceManager reports a change — the user picking a
    // device, a sample rate, or ticking an input channel in the Audio tab — with the manager's
    // fresh state to persist. The engine deliberately knows nothing about ApplicationProperties:
    // Core never touches settings, so the owner does the storing.
    //
    // The payload may be null: juce::AudioDeviceManager only produces a DEVICESETUP element once a
    // setup has been chosen EXPLICITLY (its startup defaults are not "explicit"), which is exactly
    // what keeps an untouched install on the legacy defaults path above. Owners must null-check.
    std::function<void(std::unique_ptr<juce::XmlElement>)> onDeviceStateChanged;

    // MESSAGE THREAD. Fires when reconcileMidiInputs() changes what's open; never in Hosted mode.
    std::function<void()> onMidiDevicesChanged;

    // MESSAGE THREAD. A cable changed which tracks play a Drum Kit: the owner calls publishTimeline().
    std::function<void()> onDrumKitTracksChanged;

    // MESSAGE THREAD, installed by the OWNER before initialise(). Fires as the very first thing
    // shutdown() does, before mainProcessorGraph.clear() frees every node and its
    // AudioProcessorParameters. This is the seam the UI owner uses to detach live parameter
    // attachments (e.g. GraphEditor's ModuleComponents -- a ThresholdControlComponent's
    // SliderParameterAttachment holds a raw AudioProcessorParameter pointer) BEFORE those
    // parameters go away, so shutdown() is safe to call directly from any caller -- a test, or a
    // future/hosted code path -- without that caller having to separately remember to detach UI
    // first (a heap-use-after-free reached exactly this way, calling shutdown() on an
    // externally-owned Hosted-mode engine while a MainComponent built around it was still alive).
    // Parallel to GraphEditor::onBeforeDetachAllModuleComponents (Source/UI/Graph/GraphEditor/
    // GraphEditorCanvas.cpp), which plays the same role one layer up the call chain.
    std::function<void()> onBeforeShutdown;

    void changeListenerCallback(juce::ChangeBroadcaster* source) override;

    HostMode getHostMode() const noexcept { return hostMode_; }
    bool isHosted() const noexcept { return hostMode_ == HostMode::Hosted; }

    // ---- Hosted-mode driving API (no-ops / unused in Standalone mode) ----
    // Mirror of the AudioIODeviceCallback trio, but fed by the plugin wrapper's
    // prepareToPlay / processBlock / releaseResources.
    void prepareForHost(double sampleRate, int blockSize, int numInputChannels, int numOutputChannels);
    void processHostBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages);
    void releaseFromHost();

    // MESSAGE THREAD, nothing else clocking the graph. The same three for an offline render: they work while
    // suspendDeviceCallback() holds the host off. synth::OfflineTransportDriver is the caller.
    void prepareOffline(double sampleRate, int blockSize, int numInputChannels, int numOutputChannels);
    void processOfflineBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages);
    void releaseOffline();

    // MESSAGE THREAD. The scan service of the plugin instance this engine belongs to; null when standalone. Borrowed:
    // it must outlive the engine. The engine only carries it, for the editor built on this engine.
    void setPluginScanService(synth::PluginScanService* service) noexcept { pluginScanService_ = service; }
    synth::PluginScanService* getPluginScanService() const noexcept { return pluginScanService_; }

    // ---- Taking the graph off its clock ----
    // True exactly while this engine is registered as an AudioIODeviceCallback on its own
    // AudioDeviceManager — i.e. between initialise() and shutdown() in Standalone mode, minus any
    // window a caller has explicitly suspended. Always false in Hosted mode (the host owns the
    // clock and this engine never registers anywhere).
    //
    // The reason it exists: "is something else clocking this graph right now?" is the precondition
    // every offline renderer needs, and HostMode alone can't answer it — a Standalone engine whose
    // callback has been detached is just as quiescent as a Hosted one. See
    // synth::OfflineTransportDriver and synth::BounceExporter.
    bool isReceivingDeviceCallbacks() const noexcept { return deviceCallbackAttached_; }

    // MESSAGE THREAD. Takes the graph off its clock, the device or (Hosted) the host, whose blocks are then silent;
    // false when it was not running or is already suspended. Whoever suspends owns re-preparing the graph for
    // whatever it renders next. See the .cpp definition.
    bool suspendDeviceCallback();

    // MESSAGE THREAD. Undoes suspendDeviceCallback() and re-prepares; see the .cpp definition.
    void resumeDeviceCallback();

    // ---- External MIDI interlock (Standalone only) ----
    // suspendDeviceCallback() detaches the AUDIO callback only: a hardware MIDI input keeps
    // calling handleIncomingMidiMessage from its own driver thread throughout a bounce, with no
    // device callback to detach it from. Stopping the underlying juce::MidiInput objects instead
    // would only narrow that race against a callback already in flight, not close it, and would
    // toggle real hardware ports mid-render for no benefit — so the interlock is a flag
    // handleIncomingMidiMessage checks itself, on whatever thread calls it. See
    // synth::BounceSession, which pairs this with suspendDeviceCallback/resumeDeviceCallback for
    // the duration of a render. ANY THREAD may read isExternalMidiSuspended(); only the message
    // thread calls the setters.
    bool isExternalMidiSuspended() const noexcept { return externalMidiSuspended_.load(std::memory_order_acquire); }
    void suspendExternalMidi() noexcept { externalMidiSuspended_.store(true, std::memory_order_release); }
    void resumeExternalMidi() noexcept { externalMidiSuspended_.store(false, std::memory_order_release); }

    // Voice count / mute API (docs/architecture/audio-engine.md#audioengine)
    struct VoiceInfo {
        int activeVoices = 0;
        int maxVoices = 0;
    };
    VoiceInfo getActiveVoiceInfo() const;
    int getDisplayVoiceCount() const;

    void setMasterMute(bool muted) noexcept;
    bool isMasterMuted() const noexcept;
    /** The project-open gate, apart from the user's mute: closed, the output is silent; opening ramps it in. Any
     *  thread; open by default (docs/architecture/audio-engine.md#project-load-gate). */
    void setLoadGateOpen(bool open) noexcept;
    bool isLoadGateOpen() const noexcept;

    // The project's mixer pan law; see the .cpp definition and docs/mixer/mixer.md#pan-law.
    void setMixerPanLaw(synth::MixerPanLaw law) noexcept;
    synth::MixerPanLaw getMixerPanLaw() const noexcept;

    // ---- Input monitoring gate + feedback guard ----
    // ANY THREAD (message-thread writes from MainComponent's poll; the audio thread also writes it,
    // on a guard trip). Published to the transport carrier once per render pass — see
    // TransportService::setInputMonitoringEnabledForBlock — which is what AudioInputModule actually
    // reads; nothing downstream of the graph ever reads this atomic directly. See
    // docs/architecture/audio-engine.md#input-monitoring--feedback-guard.
    void setInputMonitoringEnabled(bool enabled) noexcept;
    bool isInputMonitoringEnabled() const noexcept;

    // ---- Mixer solo gate (docs/mixer/mixer.md#solo-is-a-render-time-gate) ----
    // MESSAGE THREAD. The engine owns "how many ChannelStrips are soloed?"; setChannelStripSoloed()
    // is the one call a UI should make. See the .cpp definitions for the recount/mask-publish
    // ordering argument.
    void refreshSoloGate();
    /** Ties the macros' snapshot maps to their members; also runs on the graph's change broadcast. */
    void refreshMacroSnapshots();
    bool setChannelStripSoloed(juce::AudioProcessorGraph::NodeID node, bool soloed);
    int getSoloedStripCount() const noexcept { return soloedStripCount_.load(std::memory_order_relaxed); }

    // ---- Output pairs (docs/mixer/output-pairs.md). MESSAGE THREAD. ----
    /** The UI's one call: sets the strip's pair (not an undo step on its own), turns the pair's device outputs on when
     *  they are off, and re-routes. False when `node` is not a Channel Strip. */
    bool setStripOutputPair(juce::AudioProcessorGraph::NodeID node, const synth::OutputPair& pair);
    /** The outputs the open device offers, Main first; Main alone with no device and in the plugin. */
    std::vector<synth::OutputPair> availableOutputPairs() const;
    /** Whether `pair` plays where it says right now; false means the strip falls back to Main. */
    bool isOutputPairLive(const synth::OutputPair& pair) const;
    /** Whether both of `pair`'s device outputs are turned on. False in the plugin or when the device lacks them. */
    bool isDeviceOutputPairOn(const synth::OutputPair& pair) const;
    /** False when turning `pair` off would leave the device with no output on. */
    bool canTurnOffDeviceOutputPair(const synth::OutputPair& pair) const;
    /** Turns `pair`'s device outputs on or off (restarts the device). False when refused or nothing changed. */
    bool setDeviceOutputPairOn(const synth::OutputPair& pair, bool on);
    /** False in the plugin, whose host owns a fixed output layout. */
    bool canRouteOutputPairs() const noexcept { return !isHosted(); }
    /** Re-reads every strip's pair against the device and arms or disarms its direct out. */
    void refreshOutputRouting();
    const synth::DirectOutBus& getDirectOutsForTest() const noexcept { return *directOuts_; }

    // MESSAGE THREAD. Re-publishes which modules have a cable on a Sidechain (Key) input.
    void refreshSidechainKeys();

    // MESSAGE THREAD. Switches frozen tracks' chains off and feeds their strips the rendered copy
    // (docs/timeline/freeze.md).
    void refreshFrozenTracks(const synth::TimelineDoc& doc);
    bool frozenTracksApplied_ = false; // some module is switched off by a freeze; message thread only

    // MESSAGE THREAD. Sampler MIDI-fed flags and Drum Kit pad links; see AudioEngineTimelinePublish.cpp.
    void refreshMidiWiring();
    // MESSAGE THREAD. Re-collects the nodes the MIDI driver thread delivers into.
    void refreshExternalMidiNodes();

    // ---- Right-borrows-Left normalling (docs/architecture/audio-engine.md#normalling-fro324) ------------
    // MESSAGE THREAD. See AudioEngineTimelinePublish.cpp for every call site.
    void refreshNormalling();
    bool isOutputRightNormalledFromLeft() const noexcept {
        return outputRightNormalledFromLeft_.load(std::memory_order_relaxed);
    }

    // The level leaving the WHOLE graph -- post-graph, pre-metronome -- for the Master column once it has inserts (a
    // post-fader limiter's ceiling shows here, not in MasterModule's own pre-insert latch). Consume-on-read per
    // MeterReader, like MasterModule::takeMeterPeak; leg 0 = Left, 1 = Right. Any thread (see docs/mixer/meters.md).
    float takeOutputMeterPeak(synth::MeterReader reader, int leg) noexcept {
        return outputMeterLatches_[leg == 1 ? 1 : 0].takePeak(reader);
    }
    // The loudness (LUFS) of that same signal, always from this one place; see docs/mixer/loudness.md.
    synth::MasterLoudness& getMasterLoudness() const noexcept { return *masterLoudness_; }

    // The feedback guard's one-shot report: true if the guard tripped since the last call, false
    // otherwise. See the .cpp definition for the consume-exactly-once contract.
    bool consumeFeedbackGuardTripped() noexcept;

    // The one-shot report that a device/sample-rate change happened while a take (audio or
    // MIDI) was rolling — same exchange-back-to-false contract as consumeFeedbackGuardTripped(), so
    // MainComponent's 10 Hz poll consumes it exactly once and finalizes whatever take was in flight
    // through the SAME commit choke points a manual Record-off or a transport stop already use (a
    // take must never span a format change — see handleStreamFormatChange()).
    bool consumeFormatChangedDuringCapture() noexcept {
        return formatChangedDuringCapture_.exchange(false, std::memory_order_relaxed);
    }

    // Thresholds the feedback guard trips on. A block's peak sample magnitude (over the graph's
    // OUTPUT channels only, post-graph) staying at or above kFeedbackPeakThreshold for a running
    // total of kFeedbackSustainSeconds — measured in elapsed SAMPLES, not block count, so the timing
    // is block-size-agnostic — disables monitoring, latches the tripped flag above, and zeroes that
    // block's output immediately. Never evaluated while monitoring is disabled. See renderPass /
    // runFeedbackGuard and docs/architecture/audio-engine.md#input-monitoring--feedback-guard.
    static constexpr float kFeedbackPeakThreshold = 0.97f;
    static constexpr double kFeedbackSustainSeconds = 0.25;

    // Lets the transport be frozen/resumed at runtime — see renderNextBlock(). Default true
    // (today's ticking behaviour) so a caller that never touches this setting is unaffected.
    void setTransportEnabled(bool enabled) noexcept;
    bool isTransportEnabled() const noexcept;

    void audioDeviceIOCallbackWithContext(const float* const* inputChannelData, int numInputChannels,
                                          float* const* outputChannelData, int numOutputChannels, int numSamples,
                                          const juce::AudioIODeviceCallbackContext& context) override;

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    void handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message) override;
    // MIDI driver thread, or the audio thread from processHostBlock. `source` is optional and used
    // only for the ExternalMidiModule name match. Rationale: AudioEngineMidi.cpp.
    void handleIncomingMidiMessageFromSource(const juce::String& sourceKey, const juce::MidiMessage& message,
                                             juce::MidiInput* source = nullptr);

    juce::AudioProcessorGraph& getGraph() { return mainProcessorGraph; }
    juce::AudioDeviceManager& getDeviceManager() { return deviceManager; }

    // The one clock. Installed as the graph's AudioPlayHead in the constructor and ticked once per
    // callback in renderNextBlock; message-thread callers use play()/stop()/locateBeat()/... and
    // any thread may read getPositionSnapshot().
    synth::TransportService& getTransport() noexcept { return transport; }
    const synth::TransportService& getTransport() const noexcept { return transport; }

    // The click generator, summed POST-graph in renderPass (see the class comment there and
    // docs/architecture/audio-engine.md#metronome--count-in. Message-thread callers use setEnabled/
    // setForcedOn/isEnabled/isForcedOn; the audio thread only ever calls renderClicks(), from inside
    // renderPass.
    synth::Metronome& getMetronome() noexcept { return metronome_; }
    // The MIDI clock sent to hardware outputs (docs/control/midi-clock.md). Message thread: setPorts/reopen; the audio
    // thread only calls onBlock, from renderPass during a live device block.
    synth::MidiClockOut& getMidiClock() noexcept;
    synth::HardwareMidiOut& getHardwareMidi() noexcept { return *hardwareMidi_; } // the ports a Hardware module uses
    const synth::Metronome& getMetronome() const noexcept { return metronome_; }

    // The Sounds view's preview, summed after the master at the end of renderNextBlock (see the class comment
    // there and docs/architecture/audio-engine.md#sound-preview). Message-thread callers use play/stop/setGainDb;
    // the audio thread only ever calls process(), from renderNextBlock.
    synth::soundbrowser::SoundPreviewPlayer& getSoundPreview() noexcept { return soundPreview_; }
    // Makes a key-scale audition heard through a muted or solo-silenced sound (message thread; AuditionMonitor.h).
    synth::AuditionMonitor& getAuditionMonitor() noexcept { return *auditionMonitor_; }
    const synth::soundbrowser::SoundPreviewPlayer& getSoundPreview() const noexcept { return soundPreview_; }

    // The timeline's message-thread -> audio-thread hand-off. The message thread publishes
    // snapshots here (and may reap on a timer); the engine opens exactly one audio block on it per
    // callback, alongside the transport tick, so the reclamation epoch advances in lockstep with
    // the clock. Track In modules read the published snapshot through this accessor.
    synth::TimelineSnapshotExchange& getTimelineSnapshots() noexcept { return timelineSnapshots; }
    const synth::TimelineSnapshotExchange& getTimelineSnapshots() const noexcept { return timelineSnapshots; }

    // The disk-streaming service behind "Track Audio" clip playback. Owned by the engine (it
    // outlives any one snapshot, unlike the exchange's payloads), kept in step with the published
    // timeline by publishTimeline(), and handed to the modules through the playhead in renderPass.
    // Exposed mainly so MainComponent can set its asset roots and tests can drive its pump.
    synth::AudioClipStreamer& getAudioClipStreamer() noexcept { return clipStreamer_; }
    const synth::AudioClipStreamer& getAudioClipStreamer() const noexcept { return clipStreamer_; }

    // The automation binding table's hand-off — the resolved "lane -> live parameter" list
    // the applier walks each block. Published by publishTimeline() below; exposed mainly so tests
    // can inspect what resolved.
    synth::EpochExchange<synth::AutomationBindingTable>& getAutomationBindings() noexcept {
        return automationBindings_;
    }
    const synth::EpochExchange<synth::AutomationBindingTable>& getAutomationBindings() const noexcept {
        return automationBindings_;
    }

    // The audio -> UI reflection ring. AutomationApplier::applyBlock (renderPass, audio
    // thread) pushes into it; GraphEditor's 30 Hz timer drains it on the message thread to move
    // sliders without looping back through a parameter write. Always present so callers never
    // need to null-check it — if nothing drains it, it simply stays empty.
    synth::AutomationUiFeed& getAutomationUiFeed() noexcept { return automationUiFeed_; }
    const synth::AutomationUiFeed& getAutomationUiFeed() const noexcept { return automationUiFeed_; }

    // MESSAGE THREAD: the one call that hands a TimelineDoc to the audio thread. Callers MUST
    // re-call this after any graph change that adds, removes or replaces nodes (undo / redo, patch
    // apply, preset load, a module delete). Re-calling it with an unchanged doc is cheap and always
    // correct. See the .cpp definition for the publish-ordering argument.
    void publishTimeline(const synth::TimelineDoc& doc);
    /** MESSAGE THREAD: while `edit` lives, every publishTimeline() plays the doc as `edit` leaves a copy of it. The doc
     *  is untouched and no render to a file contains it. The caller publishes after setting it, and after letting go.
     */
    void setTimelineAudition(std::weak_ptr<const std::function<void(synth::TimelineDoc&)>> edit) {
        timelineAudition_ = std::move(edit);
    }

    // Runs the per-block sequence once per 64-sample slice instead of once per callback, so
    // block-rate automation becomes control-rate automation. Default OFF and not audio-neutral —
    // see the .cpp definition before flipping it for a patch.
    void setAutomationSlicingEnabled(bool enabled) noexcept;
    bool isAutomationSlicingEnabled() const noexcept;

    // MESSAGE THREAD. Renders live device blocks on `workers` extra threads, one job per track; 0 (the default) is
    // off. Offline renders (bounce, hosted) always stay single-thread.
    void setTrackWorkerCount(int workers);
    int getTrackWorkerCount() const noexcept;
    // MESSAGE THREAD. True while a device block would render on the workers (switch on and a usable plan).
    bool isTrackWorkerRenderActive() const noexcept;
    // MESSAGE THREAD. Idle workers poll this long before sleeping, from the next device start or count change.
    void setTrackWorkerIdleSpinMicros(int micros) noexcept;
    int getTrackWorkerPlansBuilt() const noexcept;
    // Any thread. How many device blocks have rendered on the workers so far (a project at rest renders on one core).
    std::uint64_t getTrackWorkerBlocksRendered() const noexcept;

    // MESSAGE THREAD. Returns once every render pass that had already started has finished — the
    // handshake an owner needs before destroying anything the audio thread borrows. Bounded (a
    // wedged device thread degrades into "carry on" rather than hanging teardown). Never call it
    // from the audio thread — it would wait on itself. See the .cpp definition.
    void drainAudioCallbacks() noexcept;

    // MESSAGE THREAD. Aims the one cable probe at a cable's own output channels and keeps the module it leaves awake;
    // call it on every UI tick while the cable is looked at (a repeat for the same cable is a few loads, a new one
    // waits out the running block). False, and nothing watched, when the node is gone or is no ModuleBase.
    bool watchCable(const synth::CableTap& tap);
    void unwatchCable() noexcept;
    synth::CableProbe& getCableProbe() noexcept { return *cableProbe_; } // its ring() is the live signal

    // MESSAGE THREAD. setRemoteMessageSink()'s other half for the two ScopedRemoteSinkCall sites
    // outside any render pass — see the .cpp definition for the full ordering argument. Bounded
    // exactly like drainAudioCallbacks(), for the same reason.
    void drainRemoteSinkCalls() noexcept;

    // Registers the sink that records external MIDI into timeline clips. Null by default —
    // capture is then a no-op. The recorder is called from exactly one site, renderPass's
    // MIDI-capture step, against the SAME buffer the graph itself renders — the collector-
    // drained (standalone) or host-delivered (hosted) stream, never the ExternalMidiModule push-path
    // copies handleIncomingMidiMessage also makes. See docs/architecture/audio-engine.md#audioengine.
    //
    // Publishes the new pointer FIRST and then drains, so this returns with the audio thread
    // provably done with the old one — see drainAudioCallbacks(). seq_cst rather than relaxed
    // because this store and the drain's load of the pass counter are one half of a Dekker-style
    // handshake with renderNextBlock's own increment.
    void setMidiCaptureSink(synth::MidiRecorder* sink) noexcept {
        midiCaptureSink_.store(sink, std::memory_order_seq_cst);
        drainAudioCallbacks();
    }

    // Registers the automation recorder whose gesture claims and global record arm the
    // applier consults each block (see AutomationApplier::applyBlock). Borrowed, never owned — the
    // same contract as setMidiCaptureSink, including the publish-then-drain handshake: the owner
    // must null this before destroying the recorder, and this call is what makes "before" true for
    // the audio thread too. Null by default, in which case every lane plays back by its mode alone
    // with no claims to yield to. Only the AUDIO-VISIBLE half of the recorder is stored, so the
    // audio thread can never reach its doc, its undo manager or its capture buffers.
    void setAutomationRecorder(synth::AutomationRecorder* recorder) noexcept {
        automationRecordState_.store(recorder != nullptr ? &recorder->getAudioState() : nullptr,
                                     std::memory_order_seq_cst);
        drainAudioCallbacks();
    }

    // Borrowed, never owned; null by default. Message thread. The owner MUST clear this to nullptr
    // before destroying the sink — this call's drain is what makes that safe for the audio thread
    // (docs/control/midi-remote.md#are-mapped-messages-consumed-or-also-forwarded-to-the-graph). Unlike the two setters
    // above, drainAudioCallbacks() alone isn't enough — see ScopedRemoteSinkCall and drainRemoteSinkCalls().
    void setRemoteMessageSink(synth::midi::RemoteMessageSink* sink) noexcept {
        remoteMessageSink_.store(sink, std::memory_order_seq_cst);
        drainAudioCallbacks();
        drainRemoteSinkCalls();
    }

    // Total latency the graph reports for itself, in samples. This is report-only latency
    // aggregation: juce::AudioProcessorGraph already compensates parallel paths internally, so we
    // only surface the total (for the UI / host to display or pass on) — we do NOT compensate.
    int getGraphLatencySamples() const noexcept { return mainProcessorGraph.getLatencySamples(); }

    // The OUTPUT DEVICE's latency, in samples — the buffering between the graph writing a block and
    // that block leaving the speakers. Report-only, exactly like getGraphLatencySamples above: we
    // never compensate for it, we only surface it (the drawn playhead is offset by it so the line
    // matches what is being HEARD).
    //
    // Like getInputLatencySamples() below, this reads a value CACHED at audioDeviceAboutToStart:
    // it is the latency of the stream that is actually RUNNING —
    // an engine whose callback is detached is not being clocked by any device, so reporting the
    // device manager's idle number would be a lie — and caching is what makes it assertable
    // headlessly against a fake device.
    //
    // 0 in Hosted mode (the host owns the device) and 0 whenever no device has started — e.g. every
    // headless test that never calls audioDeviceAboutToStart.
    int getOutputLatencySamples() const noexcept {
        if (isHosted())
            return 0;
        return deviceOutputLatencySamples_.load(std::memory_order_relaxed);
    }

    // The INPUT DEVICE's latency, in samples — the buffering between a sample arriving at the
    // hardware input and the graph seeing it. Report-only, exactly like the two above; consumed
    // when aligning recorded input against the timeline.
    //
    // Cached at audioDeviceAboutToStart, cleared at audioDeviceStopped — see the output sibling
    // above for the argument. 0 in Hosted mode and 0 whenever no device has started.
    int getInputLatencySamples() const noexcept {
        if (isHosted())
            return 0;
        return deviceInputLatencySamples_.load(std::memory_order_relaxed);
    }

    // The ROUND-TRIP latency an audio take has to be shifted back by, in samples —
    //
    //     input device + graph + output device
    //
    // and the reason it is that sum rather than just the input's, which is the whole argument
    // behind recording alignment:
    //
    //   a musician plays against what they HEAR. A click (or a backing track) sitting at timeline
    //   sample G leaves the speakers `output` samples after the graph rendered it, so the performer
    //   hears grid-position G at wall-clock G + output and plays their note THEN. That note travels
    //   back through the input device and reaches our callback a further `input` samples later, plus
    //   whatever latency the graph itself reports between the input node and the tap. So a note
    //   MEANT for timeline sample G is captured at timeline sample G + input + graph + output, and
    //   the take must be shifted back by exactly that to land where it was played.
    //
    // Report-only aggregation, like each of its three terms: nothing here compensates anything. The
    // one consumer is the take-commit math (synth::computeTakePlacement), plus the status bar's
    // "RT" readout. Note that this is deliberately NOT what the drawn playhead uses — that one
    // offsets by the OUTPUT latency alone, because it answers a different question ("where is the
    // audio the user is hearing right now?"). See docs/architecture/audio-engine.md#transportservice-the-one-clock.
    int getRecordingLatencySamples() const noexcept {
        return getInputLatencySamples() + getGraphLatencySamples() + getOutputLatencySamples();
    }

    // Introspection for tests: the dimensions audioDeviceAboutToStart sized the device
    // callback's scratch to. The callback must never allocate, so the scratch has to cover the
    // widest/longest block the device can deliver BEFORE the first one arrives — see
    // Tests/Engine/AudioInputTests.cpp.
    struct DeviceScratchInfo {
        int numChannelPointers = 0; // channel-pointer array the render buffer is built from
        int numScratchChannels = 0; // spare writable channels (inputs past the output count)
        int numScratchSamples = 0;
    };
    DeviceScratchInfo getDeviceScratchInfo() const noexcept {
        return {static_cast<int>(deviceChannelPointers_.size()), deviceScratch_.getNumChannels(),
                deviceScratch_.getNumSamples()};
    }

    // How many INPUT channels the graph is currently prepared for — the device's active
    // input count in Standalone mode, the host's declared input count in Hosted mode, and 0 before
    // either prepare path has run (every headless test, and any install whose user has not opted
    // into an input device). Cached at prepare time on whichever thread prepares, read from the
    // message thread, so it is atomic exactly like getInputLatencySamples()'s cache.
    //
    // The audio thread does NOT consult this — it publishes the real per-block channel count
    // through the playhead (TransportService::setDeviceInputForBlock). This is the message-thread
    // half: it is what lets the UI resize an Audio Input card the moment the device changes,
    // instead of waiting for the audio thread to render a block with the new layout.
    int getDeviceInputChannelCount() const noexcept { return deviceInputChannelCount_.load(std::memory_order_relaxed); }

    // ---- Recording from the input (AudioEngineInputRecording.cpp) ----
    // What the UI needs to offer an input; `deviceName` is the one enableDeviceInputs() would open while inputs are
    // off.
    using AudioInputInfo = synth::AudioInputStatus;
    // MESSAGE THREAD.
    AudioInputInfo getAudioInputInfo();
    // Any thread. Whether 0-based input `channel` is turned on and reaches the engine's input snapshot.
    bool isInputChannelActive(int channel) const noexcept;
    // MESSAGE THREAD. The loudest sample on 0-based input `channel` since the last read; resets it.
    float readInputPeak(int channel) noexcept;
    // MESSAGE THREAD, Standalone only (a no-op Hosted). Asks for microphone access, then turns on every input
    // of the chosen device (at most 8); the change persists through onDeviceStateChanged.
    void enableDeviceInputs();
    // MESSAGE THREAD, Standalone only. Turns `numJacks` jacks from `firstJack` on or off (microphone access is asked
    // first when turning on); the rest of the setup stays.
    void setDeviceInputsUsed(int firstJack, int numJacks, bool used);
    // Pairs and names per interface (docs/layout/settings-preferences.md#the-audio-tab); the owner saves it.
    synth::AudioInputLayoutStore& getInputLayoutStore() noexcept { return inputLayout_; }
    // How devices are connected: CoreAudio, or the fake inputs of an automation launch.
    synth::audio::Transports& getDeviceTransports() noexcept { return *deviceTransports_; }
    // MESSAGE THREAD. Records the interface that is open now as used (a first sighting gets an empty entry).
    void noteOpenInterface();
    // MESSAGE THREAD, Standalone only. Call for a setup the user chose, never for a change the system made.
    void rememberOpenDeviceSettings();
    // Takes recorded straight from the input; their WAVs are finalised by shutdown().
    synth::InputTakeRecorder& getInputRecorder() noexcept { return inputRecorder_; }

    // ---- Track input monitoring (AudioEngineTrackMonitoring.cpp) ----
    // ANY THREAD. Record is on (a take rolling, or waiting for Play): an Auto-monitoring track keeps playing its input
    // while the transport rolls. Set it before asking the transport to play, or the first blocks drop the input.
    void setRecordingEngaged(bool engaged) noexcept { recordingEngaged_.store(engaged, std::memory_order_relaxed); }
    // MESSAGE THREAD. Calls `onTrip(trackId)` once per track whose monitoring feedback guard tripped since the last
    // call.
    template <typename OnTrip>
    void consumeMonitorGuardTrips(OnTrip&& onTrip) {
        monitorGuardReports_.consume(onTrip);
    }
    // MESSAGE THREAD. Re-derives the Audio Input module's monitoring gate from the patch; publishTimeline calls it.
    void refreshAudioInputGate();

    // Value types shared with the graph UI; defined in ModulationRoutingTypes.h so UI headers can
    // hold them without including this header.
    using ModRoutingInfo = ::ModRoutingInfo;
    using ModulationDisplayInfo = ::ModulationDisplayInfo;
    using RoutingKind = ::ModulationRoutingKind;
    using ModulationRouting = ::ModulationRouting;

    std::vector<ModulationRouting> getModulationRoutings() const;
    std::vector<ModRoutingInfo> getActiveModRoutings() const;
    std::vector<ModulationDisplayInfo> getModulationDisplayInfo() const;
    std::vector<ModulationDisplayInfo> getModulationDisplayInfo(const std::vector<ModulationRouting>& routings) const;
    void refreshModulationDisplayValues(std::vector<ModulationDisplayInfo>& infos) const; // values only, no walk
    /** Inserts an attenuverter between source and destination. Returns the new attenuverter's
     *  NodeID (invalid on failure) so callers that rebuild a routing can carry the old
     *  attenuverter's amount across; callers that just want the wire can ignore it. */
    juce::AudioProcessorGraph::NodeID addModRouting(juce::AudioProcessorGraph::NodeID sourceNodeID,
                                                    int sourceChannelIndex,
                                                    juce::AudioProcessorGraph::NodeID destNodeID, int destChannelIndex);
    void addEmptyModRouting();
    void removeModRouting(juce::AudioProcessorGraph::NodeID attenuverterNodeID);
    /** Frees every hosted plugin modulation slot that no longer has a cable. Message thread. */
    void releaseUnconnectedHostedModSlots();
    void toggleModBypass(juce::AudioProcessorGraph::NodeID attenuverterNodeID);
    bool isModBypassed(juce::AudioProcessorGraph::NodeID attenuverterNodeID) const;
    void updateModuleNames(const std::set<juce::AudioProcessorGraph::NodeID>* only = nullptr);
    void ensureMidiDeviceOpen(const juce::String& deviceName);
    // Device *names*; a no-op in Hosted mode. Caller picks which, this only opens them.
    void openMidiDevicesForRemote(const std::vector<juce::String>& deviceNames);
    // Device *identifiers* (the MIDI Remote source key), never names. Empty in Hosted mode.
    std::vector<juce::String> getOpenMidiInputIdentifiers() const;
    // MESSAGE THREAD, test mode's midiInject only: lists `identifier` with the open inputs from now on, so MIDI
    // Remote hears what is injected under it as it would a real device.
    void addInjectedMidiSource(const juce::String& identifier);
    // MESSAGE THREAD. The MIDI inputs this machine has now, for pickers; empty in Hosted mode.
    juce::Array<juce::MidiDeviceInfo> getAvailableMidiInputs() const;
    // Which device each recorded note came from; lanes are handed out on the message thread.
    synth::MidiInputSources& getMidiInputSources() noexcept { return midiInputSources_; }
    // MESSAGE THREAD. Settings > Audio's MIDI input switches: every input is on until switched off here.
    bool isMidiInputOn(const juce::MidiDeviceInfo& info) const;
    void setMidiInputOn(const juce::MidiDeviceInfo& info, bool on);
    synth::MidiInputChoices& getMidiInputChoices() noexcept { return *midiInputChoices_; }
    /** Only grows: counts the blocks with signal on 0-based device input `channel`. Any thread. */
    std::uint32_t getInputSignalCount(int channel) const noexcept;

protected:
    // TEST SEAM (message thread): devices JUCE currently sees as connected. See AudioEngineMidi.cpp.
    virtual juce::Array<juce::MidiDeviceInfo> availableMidiInputs() const;

    // MESSAGE THREAD. Opens `info` into midiInputs unless already open; returns whether it did.
    bool openMidiInput(const juce::MidiDeviceInfo& info);

    // TEST SEAM, and the ONE place initialise() touches real hardware in Standalone mode:
    // it opens the audio device (from `savedDeviceState` when there is one, from JUCE's defaults
    // when there isn't), attaches this engine as the device callback, subscribes to device-state
    // changes and opens every available MIDI input. A test subclass overrides it to assert WHICH
    // branch initialise() chose without any of the side effects — no device is opened, no MIDI
    // input is grabbed, and the engine is left unattached (isReceivingDeviceCallbacks() stays
    // false), which is precisely the state a headless test wants.
    virtual void initialiseDevices(const juce::XmlElement* savedDeviceState);

    // TEST SEAM: called once per step inside handleStreamFormatChange(), in the order those
    // steps actually run (1 = after transport.prepare(), 2 = after metronome_.resetVoices(), 3 =
    // after clipStreamer_.invalidateAllStreams(), 4 = after the in-flight-take check). A no-op in
    // production — nothing calls it, so the optimizer removes it entirely — a test subclass
    // overrides it to record what it observes (e.g. the transport's rate) at each step, which is
    // what pins the ORDER those steps run in without instrumenting the production logic itself. See
    // Tests/Engine/DeviceChangeTests.cpp's HookOrderPinned.
    virtual void onFormatChangeStepForTest(int step) { juce::ignoreUnused(step); }

private:
    const HostMode hostMode_;

    juce::AudioDeviceManager deviceManager;
    // Declared before the graph on purpose: the graph holds a raw AudioPlayHead pointer to the
    // transport, and members are destroyed in reverse declaration order, so the graph goes first.
    synth::TransportService transport;
    // The click generator. Independent of the graph (it only reads a BlockTimeInfo and writes
    // into the caller's buffer), so its declaration order relative to the graph carries no lifetime
    // constraint — placed here because it is conceptually paired with the transport it clicks from.
    synth::Metronome metronome_;
    // The sound preview and the first pass's transport position of the current callback, which it aligns loops to.
    synth::soundbrowser::SoundPreviewPlayer soundPreview_;
    synth::BlockTimeInfo previewBlockInfo_{};
    // Declared before the graph for the same reason as the transport: timeline modules read
    // the exchange from the engine, and reverse-order destruction must take the graph's nodes down
    // first. Its own destructor reclaims everything published.
    synth::TimelineSnapshotExchange timelineSnapshots;
    std::weak_ptr<const std::function<void(synth::TimelineDoc&)>> timelineAudition_;
    // Declared before the graph for the same reverse-destruction-order reason, and with one
    // extra consequence worth naming: a published binding table holds refcounted Node::Ptrs, so a
    // table outliving the graph would keep those nodes' processors alive until it is freed. That is
    // safe (a juce::AudioProcessorGraph::Node references nothing back), and shutdown() reclaims the
    // exchange explicitly anyway, so it never happens in practice.
    synth::EpochExchange<synth::AutomationBindingTable> automationBindings_;
    synth::EpochExchange<synth::MacroSnapshotLatch> macroSnapshots_;
    bool hasMacroSnapshots_ = false; // message thread: the last published latch had maps
    // Declared before the graph for the same reverse-destruction-order reason as the
    // transport and the exchanges: nodes read it through the playhead while they render, so the
    // graph's nodes must be gone before it is. Its own destructor stops the prefetch thread and
    // frees every reader.
    synth::AudioClipStreamer clipStreamer_;
    synth::AutomationApplier automationApplier_;
    // Pre-allocated at construction (see AutomationUiFeed::kCapacity) — never grows, never
    // allocates from the audio thread.
    synth::AutomationUiFeed automationUiFeed_;
    std::unique_ptr<synth::CableProbe> cableProbe_; // before the graph: a module it was aimed at keeps its address
    std::unique_ptr<synth::CableTap> watchedTap_;   // message thread, with watchedRate_: what the probe is aimed at
    double watchedRate_ = 0.0;
    juce::AudioProcessorGraph mainProcessorGraph;
    std::unique_ptr<synth::AuditionMonitor> auditionMonitor_; // after the graph: it goes first
    std::unique_ptr<synth::TrackWorkerRender> trackWorkers_;  // after the graph: it holds node references
    bool renderingDeviceBlock_ = false;                       // audio thread only: inside the device callback
    juce::AudioProcessorPlayer processorPlayer;

    // Message-thread only (initialise / shutdown / suspendDeviceCallback / resumeDeviceCallback),
    // read on the message thread by offline renderers. Never touched from the audio thread, so a
    // plain bool is the whole story.
    bool deviceCallbackAttached_ = false;

    std::atomic<bool> masterMuted_{false};
    std::atomic<bool> loadGateOpen_{true};
    float loadGateGain_ = 1.0f; // audio thread only: where the opening ramp has got to
    void applyLoadGate(juce::AudioBuffer<float>& buffer) noexcept;
    std::atomic<synth::MixerPanLaw> mixerPanLaw_{synth::MixerPanLaw::Balance}; // See setMixerPanLaw()
    std::atomic<bool> transportEnabled_{true};
    // Message-thread writes (MainComponent's poll) and audio-thread writes (the guard, on a
    // trip); read on the audio thread each render pass to publish to the transport carrier, and on
    // the message thread by isInputMonitoringEnabled(). Default false: with nothing ever calling
    // setInputMonitoringEnabled(true), this is exactly today's silent-input behaviour.
    std::atomic<bool> inputMonitoringEnabled_{false};
    // Soloed ChannelStrip count. Message-thread writes (refreshSoloGate / setChannelStripSoloed),
    // audio-thread reads (renderPass). See refreshSoloGate().
    std::atomic<int> soloedStripCount_{0};
    std::set<juce::String> drumKitTracks_; // message thread: as of the last publishTimeline()
    void askForTimelineWhenDrumKitTracksChange();

    void timerCallback() override;
    std::unique_ptr<synth::DirectOutBus> directOuts_;      // made in the constructor, never null
    std::shared_ptr<synth::HardwareMidiOut> hardwareMidi_; // made in the constructor, never null
    double callbackWallMs_ = 0.0;          // audio thread: wall time at the start of this device callback
    int deviceOutputNames_ = 0;            // message thread: the device's physical outputs, active or not
    juce::BigInteger deviceActiveOutputs_; // message thread: the ones open now, in the order the callback gets them
    std::uint64_t outputRoutingSignature_ = 0;
    std::uint64_t openedForRoutingSerial_ = 0; // the strip pairs whose outputs were last opened
    void openOutputsTheStripsChose();
    std::uint64_t currentOutputRoutingSignature() const;
    void noteDeviceOutputs(juce::AudioIODevice* device);
    bool openDeviceOutputs(const std::vector<synth::OutputPair>& pairs);
    // What refreshNormalling last saw of the sources' silence. Message thread only.
    std::uint64_t silentSourcesSignature_ = 0;
    mutable std::optional<std::set<juce::uint32>> heardVoiceNodes_; // message thread; empty after a graph change

    // Whether Audio Output's Right currently borrows Left. Message-thread writes
    // (refreshNormalling), audio-thread reads (renderNextBlock, right after the render pass). See
    // refreshNormalling().
    std::atomic<bool> outputRightNormalledFromLeft_{false};
    // Set true by the guard (audio thread) on a trip; consumed (and reset) by
    // consumeFeedbackGuardTripped() (message thread poll).
    std::atomic<bool> feedbackGuardTripped_{false};
    // Set true by handleStreamFormatChange() (the prepare path) when a take was capturing at
    // the moment of the change; consumed (and reset) by consumeFormatChangedDuringCapture() (message
    // thread poll).
    std::atomic<bool> formatChangedDuringCapture_{false};
    // AUDIO THREAD ONLY: the guard's running "how many consecutive samples has the block
    // peak stayed >= kFeedbackPeakThreshold" counter, in samples so its timing is block-size-
    // agnostic. Reset to 0 whenever a block falls under the threshold, monitoring is disabled, or
    // the guard trips.
    std::int64_t feedbackGuardConsecutiveSamples_ = 0;
    // Off by default — see setAutomationSlicingEnabled().
    std::atomic<bool> automationSlicingEnabled_{false};
    // Off by default — see suspendExternalMidi()/isExternalMidiSuspended().
    std::atomic<bool> externalMidiSuspended_{false};
    // Borrowed, never owned. Set by setMidiCaptureSink(); read once per callback in
    // renderNextBlock. Null default means capture is a no-op with no caller having to check.
    std::atomic<synth::MidiRecorder*> midiCaptureSink_{nullptr};
    // Borrowed, never owned. Set by setAutomationRecorder(); read once per render pass and
    // handed straight to the applier. Null default means "no recorder", not "no automation".
    std::atomic<const synth::AutomationRecordState*> automationRecordState_{nullptr};
    // RAII: marks one remoteMessageSink_ call in flight from construction (before the pointer load)
    // through destruction (after handleMessage returns) — see the ordering argument at its use site
    // in AudioEngineMidi.cpp. Used there and in AudioEngineHostMode.cpp.
    struct ScopedRemoteSinkCall {
        explicit ScopedRemoteSinkCall(std::atomic<int>& inFlight) noexcept
            : inFlight_(inFlight) {
            inFlight_.fetch_add(1, std::memory_order_seq_cst);
        }
        ~ScopedRemoteSinkCall() { inFlight_.fetch_sub(1, std::memory_order_seq_cst); }
        ScopedRemoteSinkCall(const ScopedRemoteSinkCall&) = delete;
        ScopedRemoteSinkCall& operator=(const ScopedRemoteSinkCall&) = delete;

        std::atomic<int>& inFlight_;
    };

    // Borrowed, never owned. Read on the MIDI driver thread or the audio thread; null = idle.
    std::atomic<synth::midi::RemoteMessageSink*> remoteMessageSink_{nullptr};
    // ScopedRemoteSinkCall's in-flight count; drainRemoteSinkCalls() waits for this to reach 0
    // after setRemoteMessageSink() clears the pointer.
    std::atomic<int> remoteSinkCallsInFlight_{0};
    // Render passes entered / left, bumped on the way into and out of renderNextBlock so the gap
    // between them is exactly the window in which the two borrowed pointers above are read and
    // used. Monotonic rather than an in-flight count because an engine inside a host renders
    // back-to-back and is never observably idle — see drainAudioCallbacks(), their only consumer.
    std::atomic<std::uint64_t> renderPassesStarted_{0};
    std::atomic<std::uint64_t> renderPassesFinished_{0};

    // Any thread; counts one pass in and out for drainAudioCallbacks(). No allocation, no lock. seq_cst on the way in,
    // or the pass could read a borrowed pointer (or the host gate) before the draining thread can see it started.
    struct ScopedRenderPass {
        explicit ScopedRenderPass(AudioEngine& engine) noexcept
            : finished_(engine.renderPassesFinished_) {
            engine.renderPassesStarted_.fetch_add(1, std::memory_order_seq_cst);
        }
        ~ScopedRenderPass() { finished_.fetch_add(1, std::memory_order_release); }
        ScopedRenderPass(const ScopedRenderPass&) = delete;
        ScopedRenderPass& operator=(const ScopedRenderPass&) = delete;

    private:
        std::atomic<std::uint64_t>& finished_;
    };

    // Hosted only. While the gate is closed the host's prepare and release are kept here instead of applied; the
    // request and the gate's writes are under the lock, which the audio thread never takes.
    struct HostRequest {
        enum class Kind { None, Prepare, Release };
        Kind kind = Kind::None;
        double sampleRate = 0.0;
        int blockSize = 0;
        int numInputs = 0;
        int numOutputs = 0;
        int serial = 0;
    };
    bool deferHostRequest(HostRequest request);
    bool closeHostGate();
    void reopenHostGate();
    std::atomic<bool> hostGateClosed_{false};
    std::mutex hostRequestLock_;
    HostRequest hostRequest_;
    synth::PluginScanService* pluginScanService_ = nullptr;

    void createDefaultPatch();

    // The one consolidated prepare-path hook, called from BOTH audioDeviceAboutToStart and
    // prepareForHost whenever the engine's sample rate or block size changes. See
    // docs/architecture/app-wiring.md#device--sample-rate-changes for the full order argument;
    // summary: transport FIRST (every other consumer, and every module's next processBlock, must
    // see the new rate consistently), then the metronome's voice pool, then the clip streamer's
    // ring invalidation, then the in-flight-take check that sets formatChangedDuringCapture_. Does
    // NOT touch the channel-count-dependent scratch/latency-cache/input-snapshot prep — those stay
    // separate calls in each of the two call sites because their sizes come from arguments this
    // function does not take (numInputChannels/numOutputChannels).
    void handleStreamFormatChange(double newRate, int newBlockSize);

    // The one place the graph is actually clocked. Both the standalone device callback and the
    // hosted processBlock funnel through here so master-mute semantics (zero-fill AFTER the graph
    // runs, so sequencers / LFOs / envelopes keep advancing) can never drift between the two.
    void renderNextBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages);

    // One complete render pass over `buffer`: transport tick, timeline snapshot open, MIDI capture,
    // automation apply, then the graph. With slicing off this runs once per callback over the whole
    // buffer; with slicing on it runs once per 64-sample slice. Everything the "once per callback"
    // contracts used to say is really "once per render pass" — that is what this function is.
    //
    // `inputSampleOffset` is where this pass starts inside the callback's captured device input
    // (0 unless slicing is on), so an Audio Input module reads THIS slice's samples rather than
    // replaying the first slice for the whole block.
    void renderPass(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages, int inputSampleOffset = 0);

    // renderPass() per kAutomationSliceSamples-sample slice, over views into
    // `buffer` and per-slice MIDI re-based to slice-relative sample positions. Allocation-free —
    // the channel-pointer array and the MIDI scratch are sized in prepare (see prepareSliceScratch).
    void renderSliced(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages);

    // Sizes the slicing scratch for a given channel count / block size. Called from both prepare
    // paths (audioDeviceAboutToStart, prepareForHost) — never from the audio callback.
    void prepareSliceScratch(int numChannels, int blockSize);

    // Control-rate slice length. 64 samples is ~1.45 ms at 44.1 kHz — finer than any knob gesture
    // and coarse enough that the per-slice graph-traversal overhead stays bounded.
    static constexpr int kAutomationSliceSamples = 64;

    // The device setup restored by initialise(), or null for "use JUCE's defaults, inputs
    // off". Message thread only (setSavedDeviceState / initialise).
    std::unique_ptr<juce::XmlElement> savedDeviceState_;

    // Message thread only (setAudioDeviceDisabled / initialise).
    bool audioDeviceDisabled_ = false;

    // Message thread only (setSilentAudioDevice / initialise).
    bool silentAudioDevice_ = false;
    std::unique_ptr<juce::XmlElement> silentDeviceState_;

    // Device-callback scratch, both sized in audioDeviceAboutToStart and never resized from
    // the audio thread. `deviceChannelPointers_` backs the juce::AudioBuffer the callback renders
    // through (max(in, out) channels — see audioDeviceIOCallbackWithContext for why that buffer is
    // not simply the device's output pointers); `deviceScratch_` provides writable storage for the
    // channels the device's outputs don't cover, i.e. a device with more inputs than outputs.
    std::vector<float*> deviceChannelPointers_;
    juce::AudioBuffer<float> deviceScratch_;

    // Cached at audioDeviceAboutToStart, cleared at audioDeviceStopped. Written from
    // whichever thread JUCE prepares the device on, read by anyone — hence atomic. See
    // getInputLatencySamples().
    std::atomic<int> deviceInputLatencySamples_{0};
    // The output sibling of the above, cached at the same two sites for the same reasons.
    // See getOutputLatencySamples().
    std::atomic<int> deviceOutputLatencySamples_{0};

    // Sizes the device-callback scratch above. Called from audioDeviceAboutToStart only — the
    // hosted path renders into the host's own buffer and needs none of this.
    void prepareDeviceScratch(int numInputChannels, int numOutputChannels, int blockSize);

    // ---- The block's device-input snapshot ----
    // The device's (or host's) input, copied ONCE per callback into storage the graph never
    // touches, and handed to the modules through the playhead. It cannot be the render buffer:
    // the graph renders in place over exactly those channels, so a module reading them mid-graph
    // would see partly-rendered output. Both host modes take the same copy, so "Audio Input"
    // behaves identically standalone and in a plugin.
    //
    // Sized in both prepare paths, never from the audio thread. A block longer than the snapshot
    // (a device or host exceeding the block size it declared) publishes NO input for that block
    // rather than allocating — the module then renders silence, which is the same degraded-but-safe
    // posture as the device scratch above.
    juce::AudioBuffer<float> deviceInputSnapshot_;
    // Refilled per render pass (offset into the snapshot when slicing is on) and handed to the
    // transport. Fixed size, so publishing allocates nothing.
    std::array<const float*, synth::TransportService::kMaxDeviceInputChannels> deviceInputPointers_{};
    // Audio thread only: how many snapshot channels this callback actually captured.
    int deviceInputChannelsThisBlock_ = 0;
    // Message-thread mirror of the prepared input channel count. See getDeviceInputChannelCount().
    std::atomic<int> deviceInputChannelCount_{0};

    void prepareDeviceInputSnapshot(int numInputChannels, int blockSize);

    // Message thread only: a device stop leaves the graph prepared until a start, suspend, shutdown or timer flush.
    struct PreparedFormat {
        bool valid = false;
        double sampleRate = 0.0;
        int blockSize = 0;
        juce::BigInteger activeInputs;
        juce::BigInteger activeOutputs;
        bool matches(double rate, int block, const juce::BigInteger& inputs, const juce::BigInteger& outputs) const;
    };
    PreparedFormat preparedFormat_;
    bool graphReleasePending_ = false;
    int pendingReleaseTicks_ = 0;
    static constexpr int kPendingReleaseTicks = 5;
    void flushPendingGraphRelease(); // releases the graph now if a release is pending

    // Input-take state; see AudioEngineInputRecording.cpp. The channel map turns a device input number into its
    // index in the (packed, active-only) input snapshot, -1 when that input is off.
    synth::InputTakeRecorder inputRecorder_;
    std::array<std::atomic<int>, synth::InputTakeRecorder::kMaxInputChannels> inputChannelToSnapshot_{};
    std::array<std::atomic<float>, synth::TransportService::kMaxDeviceInputChannels> inputPeaks_{};
    std::array<std::atomic<std::uint32_t>, synth::TransportService::kMaxDeviceInputChannels> inputSignalCounts_{};
    std::array<const float*, synth::InputTakeRecorder::kMaxInputChannels> inputTakePointers_{};
    std::map<juce::String, int> deviceInputCountCache_; // message thread only
    synth::AudioInputLayoutStore inputLayout_;
    const std::shared_ptr<synth::audio::Transports> deviceTransports_ = synth::audio::makeTransports();
    void mapActiveInputs(const juce::BigInteger& activeInputs) noexcept;
    std::atomic<bool> recordingEngaged_{false};
    std::atomic<int> inputDeviceHash_{0}; // hashCode() of the open input device's name, 0 when Hosted
    synth::MonitorGuardReports monitorGuardReports_;
    std::atomic<bool> audioInputGuardLatched_{false}; // the guard tripped while Audio Input was wired
    void publishInputMonitorContext() noexcept;
    void pushInputTakes(int sampleOffset, int numSamples) noexcept;
    void storeInputPeaks(int channels, int numSamples) noexcept;
    int countDeviceInputs(const juce::String& deviceName);
    juce::String applyInputEnabledSetup();
    void replaceFallbackBluetoothInput();
    // AUDIO THREAD, once per callback, BEFORE the graph runs: fills deviceInputSnapshot_ and its channel count.
    void captureDeviceInput(const float* const* inputChannelData, int numInputChannels, int numSamples) noexcept;
    // AUDIO THREAD, once per render pass. Points the transport at this pass's slice of the capture.
    void publishDeviceInputForPass(int sampleOffset, int numSamples) noexcept;

    // Audio thread stores once per graph pass (AudioEngineRenderPass.cpp); see takeOutputMeterPeak().
    std::array<synth::PeakMeterLatch, 2> outputMeterLatches_;
    const std::unique_ptr<synth::MasterLoudness> masterLoudness_; // fed right beside them; never null
    void measureMasterLoudness(const juce::AudioBuffer<float>& buffer, bool rolling) noexcept;

    // Called from renderPass, post-graph and pre-master-mute, ungated: an input-path safety feature.
    // `monitoringEnabledThisPass` is the value renderPass just published, so guard and module agree in one pass.
    void runFeedbackGuard(juce::AudioBuffer<float>& buffer, bool monitoringEnabledThisPass) noexcept;

    // Preallocated slicing scratch: the channel pointers back each slice's AudioBuffer view, and clear() keeps
    // the MIDI buffer's ensureSize()'d storage.
    std::vector<float*> sliceChannelPointers_;
    juce::MidiBuffer sliceMidi_;
    // Scratch for processHostBlock's remote pass; see AudioEngineHostMode.cpp. Never reallocates.
    juce::MidiBuffer remoteHostScratchMidi_;

    juce::MidiMessageCollector midiMessageCollector;
    synth::MidiInputSources midiInputSources_;
    synth::MidiInputSources::Block midiSourcedBlock_; // this device callback's per-device notes, audio thread only
    std::vector<std::unique_ptr<juce::MidiInput>> midiInputs;
    std::vector<juce::String> injectedMidiSources_; // test mode only: identifiers midiInject has used
    // Taken by driver threads and the message thread, never the audio thread.
    std::mutex externalMidiNodesLock_;
    std::vector<juce::AudioProcessorGraph::Node::Ptr> externalMidiNodes_;

    // MESSAGE THREAD, Standalone only. Returns whether the open set changed.
    bool reconcileMidiInputs();
    void logFirstMidiMessages();                                // timer: one line per device per session
    std::unique_ptr<synth::MidiInputChoices> midiInputChoices_; // by pointer: keeps its header out of this one

    JUCE_DECLARE_WEAK_REFERENCEABLE(AudioEngine)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioEngine)
};
