# Audio engine & transport

The realtime core: `AudioEngine`'s render pass and device lifecycle, and `TransportService` — the one clock every timeline-aware module reads.

Part of the architecture docs — start at [`architecture.md`](architecture.md) for the
layer map, signal flow and the index of the other topic docs.

## AudioEngine

`Source/AudioEngine/AudioEngine.h/.cpp`

Manages audio device I/O (via `juce::AudioIODeviceCallback`), the `juce::AudioProcessorGraph`, and modulation-matrix routing. Key responsibilities:

- **Audio callback** — `audioDeviceIOCallbackWithContext` drives `mainProcessorGraph.processBlock`, then applies master-mute zero-fill **after** `processBlock` so sequencers, LFOs, and envelopes keep advancing even while muted. `masterMuted_` is `std::atomic<bool>`. Last, unconditionally, `renderNextBlock` scrubs any remaining non-finite sample (NaN/Inf) to `0.0f` in place across the graph's declared output channels — the one point both host modes always funnel through, so it catches a runaway patch or an upstream divide-by-zero regardless of whether `MasterModule` is even in the graph (the default patch has none) or is bypassed/muted; see `scrubNonFiniteOutput` in `AudioEngineRenderPass.cpp`.
- **Audio input** — the callback renders through **one** buffer of `max(numIn, numOut)` channels, and the device's input is **copied into it before the graph runs**. That copy is not an optimisation to remove: a `juce::AudioProcessor` renders in place, so channels `[0, numIn)` (what a `juce::AudioGraphIOProcessor(audioInputNode)` reads, if a patch still holds one) and channels `[0, numOut)` (what its *Audio Output* node writes) are **the same memory** — the input block is `const` and the graph is about to overwrite those channels with its result. The *Audio Input* **module** does not read this buffer at all; it reads the separate snapshot described below. Channels the device's outputs don't cover (a device with more inputs than outputs, or an output pointer the device hands us as null) come from `deviceScratch_`; it and the channel-pointer array are sized in `audioDeviceAboutToStart` (`prepareDeviceScratch`, on `max(in, out)` — `prepareSliceScratch` is sized the same way for the same reason), so the callback never allocates. If a block ever arrives wider or longer than prepare sized for, the callback serves the output channels alone rather than allocating. This is `juce::AudioProcessorPlayer`'s pattern; `AudioEngine::getDeviceScratchInfo()` exposes the sizing so `Tests/Engine/AudioInputTests.cpp` can assert it. Live input makes a mic → speaker loop *possible*, but only once the user patches the Audio Input node onward — this copy itself stays unconditional (it is the capture path, not the safety mechanism); see [Input monitoring & feedback guard](#input-monitoring--feedback-guard) for what actually gates it.
- **The per-block device-input context** — how the *Audio Input* module actually gets those samples, and the one part of the input path that is **not** the render buffer:
  - Each callback the engine copies the input a **second** time, into `deviceInputSnapshot_` — storage the graph never renders over — and `renderPass` parks pointers into it on the playhead (`TransportService::setDeviceInputForBlock`), clearing them again the moment `processBlock` returns. `AudioInputModule` downcasts `getPlayHead()` and copies from there. This is the same "the playhead is the only handle every module already has" carrier the timeline snapshot uses; device input reaching modules through it is unrelated to the timeline feature proper — it is not a timeline feature.
  - The second copy is the whole point. The copy into the render buffer exists so the graph's `max(numIn, numOut)` channels start out holding the input; the graph then **overwrites those very channels** with its result, so a node running mid-graph would read partly-rendered output where the input used to be. Hosted mode has the identical problem in a sharper form — the host hands us one buffer that is both its input and its output — so `processHostBlock` takes the same snapshot before `renderNextBlock`, and the module behaves the same in both modes (`AudioInputModuleTest.HostedInputFlows`).
  - Sized in **both** prepare paths (`prepareDeviceInputSnapshot`, `TransportService::kMaxDeviceInputChannels` = 8 channels × twice the block size), never from the audio thread. A block longer than that publishes **no** input rather than allocating or truncating — the module renders silence for it, the same degraded-but-safe posture as `deviceScratch_`. With automation slicing on, `renderPass` takes an `inputSampleOffset` so each 64-sample slice publishes *its* slice of the capture instead of replaying the block's first one.
  - `AudioEngine::getDeviceInputChannelCount()` is the message-thread half: the input channel count the graph is currently prepared for (0 before either prepare path has run). `GraphEditor::refreshIoModulesAfterDeviceChange()` pushes it into every Audio Input module on a device change so the card's jacks resize immediately instead of one rendered block later. See [Audio Input](../modules/modules.md#audio-input).
  - **No-playhead caveat.** A module reads the transport only through `getPlayHead()`; when nothing has installed one — a bare unit test constructing the module directly, or a foreign host that never calls `setPlayHead` — the module finds no transport and renders silence rather than crashing.
- **Recording from the input** (`AudioEngineInputRecording.cpp`) — what an audio track's device-input take and its level meter read:
  - JUCE hands the callback only the **active** inputs, packed; `mapActiveInputs` (both prepare paths) keeps `inputChannelToSnapshot_`, device input number -> packed snapshot index (-1 when off). Every reader goes through it: input takes, the input peaks and track monitoring, so they always agree on which channel is "In 3".
  - `synth::InputTakeRecorder` (`getInputRecorder()`, 16 slots, each a `synth::TakeCaptureWriter` plus an atomic channel choice) is fed every render pass's slice of the snapshot with the transport anchor the Rec Tap uses. A chosen channel the device does not deliver records silence. A format change halts its slots like the tap (`consumeFormatChangedDuringCapture`). A slot may instead be a strip slot (`startStripSlot`): it owns a stereo buffer (`kStripBufferFrames` frames) allocated once in the constructor and never reallocated, which a `ChannelStripModule` live tap (`setLiveTapBuffer`) fills during the graph pass; `pushStripSlots` runs right after `mainProcessorGraph.processBlock`, records the buffer and clears it. Because the buffer never moves the live tap may be armed while the graph renders (unlike the stem tap). The tap sits after the strip's fader, pan and mute but before the solo gate, so soloing the recording track never silences its source. An input take is placed with the full `getRecordingLatencySamples()` (input + graph + output), because the playback the player heard went through the graph.
  - `readInputPeak(channel)` reads and resets a per-input peak updated in `captureDeviceInput` (0 for an input that is off); the routing pane's meter reads it.
  - `getAudioInputInfo()` (device name, its input count, the active count and mask, hosted) is what the routing pane and the record path judge an input by (`synth::isAudioInputConnected`). `enableDeviceInputs()` (Standalone only) asks for microphone access and turns on every input of the device (at most 8), picking the device with the [Bluetooth-last chooser](../layout/settings-preferences.md#the-audio-tab); Settings' Audio tab offers up to 8 inputs too.
- **Device state persistence** — inputs are **opt-in**, and the opt-in is the persisted device setup:
  - *Out:* in Standalone mode the engine registers as a `juce::ChangeListener` on its `AudioDeviceManager` and, on every change, hands `deviceManager.createStateXml()` to the owner-installed `onDeviceStateChanged` callback. The engine stays `ApplicationProperties`-free — Core never touches settings — so `MainComponent` (owning path only; the plugin's host owns the device) stores the string under `"audioDeviceState"` and calls `saveIfNeeded`. The payload is legitimately **null** until the user has explicitly chosen a setup: JUCE does not treat its own startup defaults as explicit, so an untouched install persists nothing.
  - *In:* `MainComponent::initialiseCommon` parses that string and calls `audioEngine.setSavedDeviceState(...)` **before** `initialise()`. With a state, `initialise()` restores it via `deviceManager.initialise(0, 2, savedState, selectDefaultDeviceOnFailure=true)`; with none it takes exactly the old `initialiseWithDefaultDevices(0, 2)` path, which is why there is no migration step — *absent state is the legacy behaviour*. The **0** input channels *needed* is load-bearing and deliberately not 2: JUCE falls back to that count whenever the saved setup doesn't pin its input channels (saved after changing only the output device) and whenever the saved device can't be opened at all, so asking for 2 would silently switch a microphone on for a user who never asked. It costs nothing when the state *is* explicit — `setAudioDeviceSetup` re-derives the needed count from the saved channel mask, which the Audio tab writes the moment the user ticks an input channel. macOS also needs `MICROPHONE_PERMISSION_ENABLED` on the app target (top-level `CMakeLists.txt`), since the OS kills any process that opens an input stream without `NSMicrophoneUsageDescription`.
  - **FRO27 — a saved state never names an input device it didn't enable.** `juce::AudioDeviceManager::updateXml()` always writes an `audioInputDeviceName`, and JUCE can fill that with a real default microphone even for a change that only ever touched the output device — so a user who picked output only could still end up with a state naming a mic, which the next launch would then open. `synth::stripUnusedInputDevice` (`Source/AudioEngine/DeviceStateInputs.h`) removes an input device name (and folds the legacy combined `audioDeviceName` attribute into `audioOutputDeviceName`) whenever `synth::deviceStateEnablesInput` says the state's own `audioDeviceInChans` mask has no channel on. `AudioEngine` applies it on **both** ends: `setSavedDeviceState` repairs whatever was already on disk before storing it (so an older build's already-saved state gets fixed on load, with no separate migration step), and `changeListenerCallback` repairs `createStateXml()`'s output before it ever reaches `onDeviceStateChanged` — so a broken name can never even get persisted going forward. `AudioEngine::savedDeviceStateEnablesInput()` exposes the same check for the mic-permission gate below.
  - **FRO27 — the mic-permission request itself is gated on that same check.** `MainComponent::initialiseAudioEngine()` only takes the `juce::RuntimePermissions::request(recordAudio, ...)` branch when the permission is required, not yet granted, **and** `audioEngine.savedDeviceStateEnablesInput()` — an output-only launch (no saved state, or a saved state that only ever picked an output device) never asks for microphone access at all; if the user later ticks an input channel in the Audio tab, macOS prompts for it on its own once that input stream actually opens. And when the request IS made, a denial no longer stops audio output: both the granted and denied paths now run the exact same `audioEngine.initialise()` bring-up sequence (a shared local lambda in `MainComponentSetup.cpp`) — a denial only means `AudioInputModule` renders silence for the input it was never allowed to open, not that the engine (and its output) never starts.
  - *Test seam:* `AudioEngine::initialiseDevices(const juce::XmlElement*)` is a protected virtual holding **everything** in `initialise()` that touches hardware (device open, callback attach, change-listener subscribe, MIDI inputs). A test subclass overrides it to assert which branch was chosen with none of the side effects.
- **MIDI inputs** - see [MIDI inputs](#midi-inputs).
- **Device latency** — `getInputLatencySamples()` and `getOutputLatencySamples()` are symmetric siblings: both read a value **cached at `audioDeviceAboutToStart`** (cleared at `audioDeviceStopped`) rather than asking the device manager. That's the latency of the stream actually *running* — an engine whose callback is detached is not being clocked by any device, and JUCE re-runs `audioDeviceAboutToStart` on every device change or restart so the cache can't go stale while it is attached — and caching is what makes both assertable headlessly against a fake device. 0 in Hosted mode and 0 when no device has started. `getRecordingLatencySamples()` sums them with the graph's: see [Latency alignment](app-wiring.md#latency-alignment).
- **Module lifecycle** — dynamic addition/removal of modules and connections in the graph.
- **Preset load/save** — delegates to `PresetManager`.
- **Modulation-matrix view** — `getModulationRoutings()` returns a `std::vector<ModulationRouting>` derived on demand from the live graph. Never serialized. `RoutingKind` values: `AttenuverterChain`, `DirectCV`, `PolyBus`. `getActiveModRoutings()` and `getModulationDisplayInfo()` are thin adapters over it.
- **Voice count / mute API** — `getDisplayVoiceCount()`, `setMasterMute(bool)`, `isMasterMuted()`.
- **Host modes** — `HostMode::Standalone` (default) vs `HostMode::Hosted` (used by the audio-plugin wrapper). Both funnel through one private `renderNextBlock` (which delegates to `renderPass`, once per callback or once per slice) so master-mute semantics can't drift between them. See [Plugin Layer](plugin-layer.md) below.
- **Equal-format device restart** — `audioDeviceStopped()` defers `mainProcessorGraph.releaseResources()` and records the prepared format (rate, block size, active input and output channel masks). A following `audioDeviceAboutToStart()` with an equal format keeps the graph prepared (no module prepare, no voice reset; only latencies, the input map and the track workers are refreshed); a changed format releases and re-prepares as before. The release also happens at `suspendDeviceCallback()`, `shutdown()`, or after about half a second on the 10 Hz timer. See [device / sample-rate changes](app-wiring.md#device--sample-rate-changes).
- **Device-callback attachment** — `isReceivingDeviceCallbacks()` / `suspendDeviceCallback()` / `resumeDeviceCallback()`. "Is something else clocking this graph right now?" is the precondition every offline renderer needs, and the host mode alone can't answer it — a Standalone engine whose callback has been detached is quiescent, and a Hosted one is not while its host plays. In Hosted mode suspending closes a gate instead: the host gets silence, its prepare and release requests wait, and resuming applies the latest of them. Standalone suspending mirrors exactly how `initialise()` attached the callback; JUCE calls `audioDeviceStopped()` on the way out (so the caller owns re-preparing the graph) and `audioDeviceAboutToStart()` on the way back in (so re-attaching re-prepares at the *device's* rate on its own). Used by [Bounce/export](#bounceexport).
- **Transport** — the engine owns a `synth::TransportService` (`getTransport()`) and installs it as the graph's playhead once, in the constructor (`mainProcessorGraph.setPlayHead(&transport)`); JUCE re-applies it to every node on every render pass, so nodes re-created by a preset load or an undo restore need no re-injection. `transport.tick(numSamples)` runs as the first thing in `AudioEngine::renderPass` — before the graph — so it happens exactly once per **render pass** in both host modes (one pass per callback normally; one per 64-sample slice when control-rate slicing is enabled, which advances the transport in smaller steps but by the same total), and `transport.prepare(...)` runs before the graph's `prepareToPlay` in both `audioDeviceAboutToStart` and `prepareForHost`. `getGraphLatencySamples()` **reports** the graph's aggregate latency (JUCE's graph already compensates parallel paths internally); the engine adds no compensation of its own. `getOutputLatencySamples()` reports the open output device's buffering the same way — 0 in Hosted mode (the host owns the device) and 0 when no device has started; the playhead subtracts it so the drawn line matches what is *heard* (see [`docs/timeline/playhead.md`](../timeline/playhead.md#latency-offset)), and `getRecordingLatencySamples()` folds it into the round trip a recorded take is shifted back by.
- **Timeline snapshots** — the engine also owns a `synth::TimelineSnapshotExchange` (`getTimelineSnapshots()`) and opens exactly one block on it per render pass, immediately after the tick, so the snapshot reclamation epoch advances in lockstep with the clock. `shutdown()` calls `reclaimAllUnsafe()` last, once nothing can read it. See [TimelineSnapshot](timeline.md#timelinesnapshot-the-audio-threads-view-of-the-timeline).
- **Automation** — alongside the snapshot exchange the engine owns an `EpochExchange<AutomationBindingTable>` (`getAutomationBindings()`) and an `AutomationApplier`. `publishTimeline(doc)` is the single message-thread entry point that feeds both; `renderPass` applies one pass' worth of automation between the MIDI capture point and `graph.processBlock`. `setAutomationSlicingEnabled(bool)` (default **off**) turns the whole per-block sequence into a per-64-sample-slice sequence. `setAutomationRecorder(AutomationRecorder*)` (null by default) hands the applier the recorder's audio-visible half — the per-lane record modes and the in-flight gesture claims it must yield to. The engine also owns a `synth::AutomationUiFeed` (`getAutomationUiFeed()`), passed into every `applyBlock` call so automation-driven writes can reach the UI without a notifying parameter write. See [Automation applier](timeline.md#automationapplier-writing-automation-into-live-parameters), [Automation recorder](timeline.md#automationrecorder-record-modes-and-gesture-capture) and [UI reflection](timeline.md#ui-reflection-automated-parameter-changes-shown-in-the-ui-without-a-feedback-loop).
- **Controllers sink** — `AudioEngine::setRemoteMessageSink(synth::midi::RemoteMessageSink*)` stores a `std::atomic<RemoteMessageSink*>` (null by default) with the same borrowed-pointer handshake as `setMidiCaptureSink`: publish, then `drainAudioCallbacks()`, and the owner clears it before the engine is destroyed. `handleIncomingMidiMessage` consults it **before** the `ExternalMidiModule` fan-out and before the `midiMessageCollector` push; a message the sink reports as consumed goes nowhere else, so a CC bound to a knob never lands in a recording take or an External MIDI node (see the Controllers docs). The source key is the `juce::MidiInput`'s **identifier** (not its name — the name is what the `ExternalMidiModule` binding matches on, and the two are deliberately different keys). `handleIncomingMidiMessageFromSource(key, message)` is the real implementation and the `juce::MidiInputCallback` override is a thin forwarder, so a test can drive the whole path without a hardware device. In `HostMode::Hosted` the same sink is called per message from `processHostBlock`'s input buffer — on the **audio thread** — and consumed messages are filtered out into a pre-allocated scratch `juce::MidiBuffer` before `renderNextBlock`; the sink is built for that (no lock, no allocation).
- **MIDI recording** — `synth::MidiRecorder` (`Source/Timeline/MidiRecorder.h/.cpp`) records external MIDI into a new timeline clip as one undo step. `AudioEngine::setMidiCaptureSink(MidiRecorder*)` stores a `std::atomic<MidiRecorder*>` (null by default); `AudioEngine::renderPass` calls `recorder->captureBlock(midiMessages, transport.getCurrentBlockInfo())` unconditionally, right after the snapshot is opened and just before the automation applier. This is the **single** capture point, and deliberately so: `handleIncomingMidiMessage` forwards every external MIDI message to two places — a direct `pushMidiMessage()` into any bound `ExternalMidiModule`, and `midiMessageCollector`, which is what `midiMessages` here actually is (collector-drained in standalone mode, delivered directly by the host in hosted mode). Recording from the `ExternalMidiModule` push-path copies too would double-record any note whose source also has an ExternalMidi node bound to it — those copies stay internal to that module's own `processBlock` and never reach this buffer, so capturing only here is what makes "recorded once, from the single collector-merged stream" true. `captureBlock` is lock-free and allocation-free: it pushes a POD `{beat, pitch, velocity, channel, isNoteOn}` (plus the loop end and loop pass) per NoteOn/NoteOff, and one position mark per block (no note: the take's beat and loop pass, dropped without the overrun flag when the ring is full), into a fixed 4096-slot `synth::SpscRing` ring (a TSan-clean release/acquire SPSC ring; `juce::AbstractFifo` is not) (dropping and setting an atomic overrun flag if full, never blocking); `drainLive` (message thread, every poll and playhead frame while recording) moves the ring into the take's event list, which the lane draws live; `stopAndCommit` drains the rest into the same list, pairs NoteOn/NoteOff by `(pitch, channel)`, and commits a single new "Take" clip via `AppUndoManager::recordTimelineChange` ([transport](../timeline/transport.md#notes-appear-while-a-midi-take-records)). See [`docs/control/midi-input.md`](../control/midi-input.md) for the two-paths detail this taps into. A take can also record per input: `captureBlock` takes a third argument, the device callback's per-device notes from `MidiInputSources`, windowed to the pass, and the ring's events carry the target they belong to ([transport](../timeline/transport.md#recording-from-one-input)).
- Requires `#include <bit>` for `std::popcount` (C++20).

### Automation launch (the silent device)

`Source/AutomationLaunch.h/.cpp` (`synth::isNoAudioDeviceLaunch`) — an automation-driving agent
(computer-use, CI) can't dismiss a macOS microphone-permission (TCC) prompt, so the standalone app
offers a launch mode that never opens a platform audio device or the engine's MIDI inputs, so the prompt
can never fire. Controller ports (`openMidiRemoteDevices()`) still open as usual; MIDI
raises no permission prompt. Triggered by the command-line flag `--no-audio-device` or the
environment variable `AGENTSYNTH_NO_AUDIO_DEVICE` set to `1`/`true`/`yes` (trimmed, case-
insensitive) — `MainComponent::initialiseAudioEngine()` checks both once, up front.

- **What it skips.** `AudioEngine::setAudioDeviceDisabled(true)`, called before `initialise()`,
  makes `initialise()` skip `initialiseDevices()` entirely, the one place Standalone mode ever
  opens hardware: no device, no audio thread. MainComponent no longer uses it for an automation
  launch (below); it stays for tests that render by hand.
- **The silent device.** An automation launch calls `AudioEngine::setSilentAudioDevice(true)`
  instead (before `initialise()`; `usesSilentAudioDevice()` reads it back, and it wins over the
  disabled switch). `initialiseDevices()` then adds `synth::SilentAudioDeviceType` to the
  `AudioDeviceManager` first and calls `initialiseWithDefaultDevices(0, 2)`, unless a Silent-typed
  saved setup was handed to `setSilentDeviceState()` (below), which it restores with
  `deviceManager.initialise(0, 2, state, true)` instead. JUCE creates the platform device types only while its type list is empty, so none is
  ever created and the process holds no real audio device. `SilentAudioIODevice`
  (`Source/AudioEngine/SilentAudioDevice.*`) is stereo output with two inputs ("Test input 1" and "2", off until the app turns them on, silent until test mode's `testInput` feeds one, see [test-mode](../development/test-mode.md#test-input)) Besides the two test inputs a scenario may add [fake silent microphones](../development/test-mode.md) (`SilentAudioDeviceInputs.*`); it runs at 44.1/48/88.2/96 kHz, 64 to 2048
  blocks (512 default; any value opens at the nearest offered one), an output latency (0 by
  default, `setOutputLatency()`, the `silentOutputLatency` attribute of a restored setup; the engine
  caches it at the next start, as with a driver); its own high-priority thread calls the engine's callback
  once per block at the wall clock's pace (re-basing the clock instead of bursting when more than
  one block late), discards the samples, and counts blocks (`blocksRendered()`). The engine attaches as to any device, so
  voices, meters, the transport snapshot, the metronome and the CPU readout are fed by a real audio
  thread. The engine opens no MIDI input; a launch with `--no-audio-device` but without `--automation` still
  opens the saved MIDI Remote devices (`MainComponent::openMidiRemoteDevices`), only `--automation` skips that.
- **Saved device state is left alone.** The persisted `"audioDeviceState"` settings key is read on
  this launch only when it is a `DEVICESETUP` whose `deviceType` is `Silent` (a test scenario's
  `settings: {audio: ...}` writes one: `<DEVICESETUP deviceType="Silent" audioDeviceRate="48000"
  audioDeviceBufferSize="256" silentOutputLatency="480"/>`); any other type, the user's real device,
  is never read into the engine, and the key is never overwritten: the silent device really opens and
  broadcasts, so `onDeviceStateChanged` skips its write when `usesSilentAudioDevice()` — the next
  normal launch still restores whatever device the user actually had configured. No input
  channel is requested, so no microphone prompt can be reached.
- **The Output card** (`MainComponent::computeOutputDeviceInfoText`) reads
  `"Silent output (automation launch)"` instead of a device name, so this mode is visible in the UI.

## MIDI inputs

Every connected input is used unless switched off in Settings > Audio. `initialiseDevices()` opens what is there at launch; a device plugged in or powered on later is opened by `reconcileMidiInputs()` (`Source/AudioEngine/AudioEngineMidi.cpp`), which `changeListenerCallback` runs on the device manager's broadcast (`juce::AudioDeviceManager` watches the OS device list itself and broadcasts on a plug or unplug). It also closes an input that has vanished or been switched off; what to open and close is the pure `synth::planMidiInputs`. The switched-off list is `synth::MidiInputChoices`, saved by the app under `midiInputsOff` and loaded before `initialise()`, because the device manager only records the inputs that are on and so cannot tell "never touched" from "switched off"; `openMidiInput` checks it, so no path (launch, hotplug, a MIDI Remote profile) reopens a switched-off input. The plugin opens none. `onMidiDevicesChanged` fires only when the open set changed, and refreshes MIDI Learn/Controllers and the routing pane. What arrives is counted per device and channel in `MidiInputSources` (atomics only) for [the track headers' input dot](../timeline/tracks.md#the-input-dot), and each device's first message of a session is logged from the engine's timer. *Test seam:* `availableMidiInputs()` is a protected virtual a test subclass overrides.

## TransportService (the one clock)

`Source/Transport/TransportService.h/.cpp`, `Source/Transport/TempoMap.h`, `Source/Transport/BlockTimeInfo.h`

The timeline's transport spine: play state, sample position, BPM, time signature, and loop bounds (in beats), headless-testable with no device dependency.

- **Beats are canonical.** All musical-time conversion goes through the two-method `TempoMap` seam (`beatFromSample`/`sampleFromBeat`), implemented by `PiecewiseTempoMap` over the song's tempo and meter changes ([`transport.md`](../timeline/transport.md#tempo-and-time-signature-changes)). A BPM change preserves the beat position and re-derives the sample position; so does a sample-rate change (`prepare`).
- **Command FIFO, never a lock.** The message thread posts POD commands (`play`/`stop`/`locateBeat`/`setLoop`/`setBpm`/`setTimeSignature`) through a lock-free SPSC `juce::AbstractFifo`, drained in posting order at the top of `tick()`. Posts are non-blocking and return `false` when the FIFO is full (dropped, caller may re-post). Commands take effect at sample 0 of the next block.
- **`tick(numSamples)` once per callback** computes an immutable POD `BlockTimeInfo` (block start/end ppq, loop-wrap sample offset, bpm, time sig, play/loop state) describing the block *before* the graph renders it, then advances the position, wrapping at the loop end (a wrap landing exactly on the block boundary reports `loopWrapSample == -1` and sets `wrapsAtBlockEnd` instead: the next block starts at the loop start, so there is nothing to split, but a consumer holding state per pass must release it; tiny loops wrap by modulo). Zero allocation on the audio path.
- **It is a `juce::AudioPlayHead`.** The engine installs it with `graph.setPlayHead(...)`; `juce::AudioProcessorGraph` re-applies the playhead to every node processor on every render pass, so every module — however created (fresh drop, preset load, undo restore) — reads the transport via the standard `getPlayHead()->getPosition()` API with no per-node injection bookkeeping. Sample-accurate consumers on the audio thread use `getCurrentBlockInfo()` instead. `AudioEngine` is the owner that wires this up: it calls `setPlayHead(&transport)` in its constructor, `transport.prepare(...)` ahead of the graph's `prepareToPlay`, and `transport.tick(...)` as the first statement of `renderPass` — the single site both Standalone and Hosted modes clock the graph from.
- **Cross-thread reads** (UI playhead, status bar) go through `getPositionSnapshot()`, a seqlock over individual atomics — consistent multi-field reads, no locks, no tearing. The snapshot reflects the start of the current block (what's audible now).
- **The playhead also carries this block's `TimelineSnapshot`.** `setCurrentTimelineSnapshot` / `getCurrentTimelineSnapshot` park a *borrowed* pointer on the transport; `AudioEngine::renderPass` sets it from `timelineSnapshots.beginAudioBlock()` immediately after `tick(...)`. The playhead is the only thing every module already has a handle to, so this is how a module reaches the timeline without per-node injection: downcast `getPlayHead()` to `synth::TransportService*` and read `getCurrentBlockInfo()` and the snapshot together, off one object. Two rules, both load-bearing: the pointer is **written and read on the audio thread only** (hence a plain pointer, no atomic), and it is **valid for the current block only** — caching it in a module member and reading it next block is a use-after-free, since the exchange frees a superseded snapshot two callbacks after retiring it. It is legitimately null (nothing published yet, a bare transport in a unit test), so every reader null-checks.
- **Permanent, unconditional integration.** The playhead install, the engine's per-block tick, and the sequencer sync dispatch are ordinary, always-compiled engine code — there is no build-time flag and no alternate configuration to keep in sync. `AudioEngine::setTransportEnabled` is a separate, purely runtime API (no persisted setting drives it; nothing calls it outside `AudioEngineTransportTests.cpp`) that freezes/resumes the transport without a rebuild.
- **Offline rendering** — `synth::OfflineTransportDriver` (`Source/Transport/OfflineTransportDriver.h/.cpp`) clocks an `AudioEngine`'s graph at a fixed sample rate / block size with **no audio device**: it drives the engine through `prepareOffline` / `processOfflineBlock` (what `prepareForHost` / `processHostBlock` run, without the host gate) and offers `renderBlocks(n)` and `renderToBeat(beat)`, the latter rendering whole blocks until the just-rendered block's `endPpq` reaches the target, so it may overshoot by up to one block and returns an empty buffer rather than spinning if the target isn't ahead of a *playing* transport. `streamBlocks` / `streamToBeat` are the same two loops with **nothing accumulated** — the per-block `BlockCallback` is the only way to see the audio and the return value is a block count; that is what bounce/export renders through, since handing it a contiguous buffer of a ten-minute take (~230 MB at 48 kHz stereo) would be pure waste. `renderBlocks`/`renderToBeat` are implemented on top of the streaming pair, so there is exactly one loop per shape. Both streaming calls take an optional pre-block `BlockGate`: a predicate consulted *before* each block that ends the loop without rendering it — the seam a consumer both cancels through and blocks in (bounce/export waits there for `AudioClipStreamer`). The precondition is **"nothing else is clocking this graph"**, asserted as `!engine.isReceivingDeviceCallbacks()` — a live engine satisfies it after `AudioEngine::suspendDeviceCallback()`, in either host mode. Its constructor releases the graph before `prepareOffline`, so every pass re-prepares every module and starts from fresh state (oscillator phases, last note), not from what the previous pass left: the graph prepares only nodes that are not already prepared, and without the release a render at the rate the graph already has would differ from a later bounce of the same bars. This is the headless harness every engine-level timeline test uses. Allocation happens once per accumulating render call on the message thread; the per-block path allocates nothing.

### Bounce/export

`Source/Transport/BounceExporter.h/.cpp` — `synth::BounceExporter::bounce(engine, outFile, BounceOptions, progress)` renders a beat range of the **current patch** to a WAV file, faster than realtime, through the same graph the app plays through. Message thread, blocking. There is no second offline-only signal path to keep in sync: the loop is `OfflineTransportDriver`, the clock is the app's own `TransportService` driven through its normal stop/locate/play commands, and the modules are the live nodes. The only difference from playback is that nobody is waiting for a device — there are no sleeps and no device on the path, it just renders. (Order of magnitude: `BounceExporterTest.EnergyWhereNotesAre` builds its patch, bounces 4 seconds of audio and reads the file back in well under 100 ms.)

- **Device suspension.** A Standalone engine with a live device is detached for the duration via `AudioEngine::suspendDeviceCallback()` (the exact inverse of `initialise()`'s `addAudioCallback`), so nothing else clocks the graph while the render owns it. JUCE calls `audioDeviceStopped()` on the way out and `audioDeviceAboutToStart()` on the way back in, so **re-attaching re-prepares the graph and the transport at the device's rate by itself** — `resumeDeviceCallback()` must not do that by hand. A Hosted engine cannot be detached from its host, so the same call answers the host with silence instead, waits for the block already running, and `resumeDeviceCallback()` re-prepares for the format the host last asked for. `AudioEngine::isReceivingDeviceCallbacks()` is the tracked bool behind all of this and the property the driver asserts on.
- **Choreography.** Save the position snapshot (position, play state, loop state) and the graph's prepare format → suspend the device *and* external MIDI delivery (`AudioEngine::suspendDeviceCallback()` + `suspendExternalMidi()`, the latter via `synth::ExternalMidiSuspendGuard`, `Source/Transport/BounceGuards.h` — shared with `StemSession`, see [Stem export](#stem-export) below) → construct the driver (which re-prepares the graph at the render format) → `stop()`, `setLoop(..., enabled=false)` (a bounce renders the range **linearly**; a live loop would make "render until `endBeat`" unreachable), `locateBeat(startBeat)`, `play()` → render one block on its own, then `streamToBeat(endBeat)`. The lone first block is load-bearing: `streamToBeat` decides whether the target is ahead of the playhead by reading the *cross-thread position snapshot*, which the queued locate has not reached yet, so bouncing bars 1–2 while the playhead sits at bar 40 would otherwise bail out instantly. It is not a throwaway — a command takes effect at sample 0 of the block that drains it, so that block *is* the first block of the range.
- **Loudness.** A `MasterLoudnessSuspendGuard` keeps the render out of the mixer's live numbers, and the session measures the file's own integrated loudness as it writes (`BounceResult::integratedLufs`, shown on the dialog's finished page): [loudness](../mixer/loudness.md#the-exported-file).
- **Length.** Whole blocks only: `ceil(rangeSamples / blockSize) × blockSize`, up to one block past `endBeat`, plus `ceil(tailSeconds × sampleRate / blockSize)` tail blocks. The mix leaves the graph late by its longest latent path, so the file drops that many samples from the front (`synth::PathLatency::atAudioOutput`) and as many are rendered past the tail; the length stays the same.
- **Tail semantics.** The tail is rendered with the transport **stopped**, so time-locked sources (clips, sequencers) fall silent while reverbs and delays ring out. That is the difference between a tail and simply bouncing a longer range.
- **Restore.** External MIDI delivery resumed first (before the device, so nothing depends on ordering between the two), loop state restored, playhead located back to where it was, and left **stopped** — bouncing from a playing transport leaves you stopped at the prior position, which is what every DAW does. Transport commands only take effect on a tick and nothing is going to tick the engine again, so the restore renders one throwaway block to make them real; that is what lets a caller read the restored position straight after `bounce()` returns. The prepare format goes back too (the device's on re-attach, otherwise the previous hosted format).
- **Streamed audio clips.** A bounce outruns `AudioClipStreamer`'s prefetch thread by orders of magnitude, and constructing the driver re-prepares the engine, which runs `invalidateAllStreams()` — so with no handshake every Track Audio clip would start with a silent head and drop out at the disk's whim. Each block therefore waits, **before it is rendered**, on `AudioClipStreamer::waitUntilPrimed(beat, bpm, sampleRate, framesAhead, timeoutMs)`: it steers every open stream to the frame that clip will be asked for at `beat` (through `synth::sourceFrameForClipBeat`, the one beat→file-frame mapping playback also uses) and blocks until each ring covers it. The beat comes from the last block's `BlockTimeInfo::endPpq`, not from the position snapshot, which lags a block behind. Cheap once primed; a wait that times out counts one `BounceResult::streamDropouts` and renders anyway, so a starved disk is *reported*, never silently mixed in. With the prefetch thread paused for a test the priming call fills synchronously on the calling thread, which is what keeps offline renders deterministic and sleep-free.
- **Cancellation.** The progress callback returns `false` to cancel. Two things end the render: the callback posts `transport.stop()` (a stopped transport reaches no beat, so `streamToBeat` gives up one block later), and the driver's pre-block `BlockGate` refuses the next block outright. The gate is what stops the **tail**, which renders with the transport already stopped and would otherwise run to its full length with nobody writing the blocks.
- **Atomicity.** The render goes to a sibling `juce::TemporaryFile` and is moved into place only on success, so a failed or cancelled bounce never leaves a truncated file and never touches a file that was already there. An unwritable or nonexistent destination fails when the stream is opened — before a sample is rendered.
- **Determinism.** Two bounces of the same project are byte-identical. Nothing on the render path reads the wall clock (that is what driving the graph from the transport rather than a device bought), voice allocation is deterministic, and block boundaries are a function of the options alone. The qualifier is *the same project*, not *the same session*: bouncing twice in a row from one live engine starts the second render from whatever DSP state the first left behind (free-running oscillator phase, an un-decayed delay line), because `prepareToPlay` resets rates and ramps but not phase.
- **Non-render-safe modules.** Every offline block is handed an **empty** `juce::MidiBuffer`, and the engine's `midiMessageCollector` is never drained offline (no device callback is running to drain it). Live-input modules therefore contribute silence to a bounce **by definition, not by accident** — External MIDI, and any future hardware-input module, have nothing to emit. `ExternalMidiModule` is the one module that doesn't wait for that path: it keeps its own collector fed straight from `handleIncomingMidiMessage`, which a real MIDI driver thread calls independently of the device callback `suspendDeviceCallback()` detaches. `AudioEngine::suspendExternalMidi()`/`resumeExternalMidi()` (an atomic flag checked at the top of `handleIncomingMidiMessage`, not a `juce::MidiInput::stop()`/`start()` — the latter only narrows the race against a callback already in flight, it doesn't close it) closes this the same way `suspendDeviceCallback` closes the audio side; `BounceSession` (and `StemSession`, see [Stem export](#stem-export) below) pairs the two behind one shared RAII guard (`synth::ExternalMidiSuspendGuard`, `Source/Transport/BounceGuards.h`) so a note physically played while a render is running is dropped. The one residual gap: a message the driver thread had already queued a moment before the interlock engaged can still drain into `ExternalMidiModule` on the render's first block — `juce::MidiMessageCollector` has no message-thread flush in its contract, so this is narrowed, not eliminated.
- **The metronome** is summed *after* the graph (see the subsection below), which keeps it out of any in-graph tap by construction — but a bounce captures exactly that post-graph buffer, so `bounce()` forces it off explicitly (`synth::MetronomeForceOffGuard`, `Source/Transport/BounceGuards.h`) rather than relying on the summing point alone.
- **Formats.** WAV, AIFF, FLAC or MP3 (`BounceOptions::format`), 16 / 24-bit integer PCM, or 32 = IEEE-float **WAV only** — neither `juce::AiffAudioFormat` nor `juce::FlacAudioFormat` has a float variant, so `validate()` rejects `Aiff`/`Flac` + 32-bit before a file is touched rather than let `createWriterFor` fail later with a generic message. A 32-bit WAV bounce (`WavAudioFormatWriter` sets `usesFloatingPointData` for 32-bit) is a bit-exact copy of what the graph produced, with no clipping and no dither decision to make. The format-to-JUCE mapping (`fileExtensionFor`, `createAudioFormatFor` in `BounceExporter.h`) is shared by `BounceSession`, `StemSession` and the Export Audio dialog, so a new format is added in one place. **MP3** is encoded by the user's own `lame` executable, not a bundled encoder: `JUCE_USE_LAME_AUDIO_FORMAT=1` (in `cmake/JuceModules.cmake`) enables `juce::LAMEEncoderAudioFormat`, and `synth::findLameExecutable()` (`Source/Transport/LameLocator.h`) looks in `PATH` plus `/opt/homebrew/bin`, `/usr/local/bin` and `/usr/bin` (`lame.exe` on `PATH` on Windows). Without it the dialog's MP3 choice is shown disabled as "MP3 (needs lame)" with a tooltip ("Install lame to export MP3, e.g. brew install lame"), and `validateBounceOptions()` rejects `Mp3` with a message if a caller asks anyway. The dialog offers 128 / 192 / 256 / 320 kbps CBR (`kMp3BitratesKbps`, mapped to the LAME format's quality-option index by `lameQualityIndexForBitrate`) in place of the bit-depth control (the two rows cross-fade in one slot), and `bitDepth` is ignored (the encoder is fed 16-bit PCM). The LAME writer only runs `lame` when it is closed, and a failed run leaves an empty file with no error from JUCE, so `BounceSession`/`StemSession` check the temp file is non-empty after closing the writers (`encodedOutputIsMissing`) and report "MP3 encoding failed" instead of success. `sampleRate` is free to differ from the device's.
- **The choreography lives in `BounceSession` (`Source/Transport/BounceSession.h/.cpp`), not in `bounce()` itself.** `bounce()` is `BounceSession` driven to completion in one call — construct, then `stepRange`/`stepTail` in a loop with an unbounded chunk size, then `finish()`. This is what lets the exact same render loop back both the synchronous, test-covered path and the chunked one below, with no second copy to drift.
- **Arrangement length.** `TimelineDoc::getArrangementEndBeat()` is `max(clip.startBeat + clip.lengthBeats)` across every track's clips, 0.0 with none — the "whole arrangement" default the Export Audio dialog offers. It is deliberately blind to automation lanes and markers, which have no audible length of their own.

### Stem export

`Source/Transport/StemExporter.h/.cpp` (see [`docs/mixer/stem-export.md`](../mixer/stem-export.md)) — `synth::StemExporter::exportStems(engine, destinationFolder, BounceOptions, progress)` is stem export's counterpart to `bounce()`: ONE render pass through the exact same offline path (`OfflineTransportDriver`, the app's own `TransportService`), writing one audio file per mixer channel strip instead of one file for the whole mix. Message thread, blocking, same options/progress/cancel contract as `bounce()`.

- **The tap.** `ChannelStripModule::setStemTapBuffer(buffer)` arms a non-owning pointer to a caller-preallocated stereo buffer, null outside an export. Armed, the strip copies its FINAL output — post gain, pan, mute *and* solo, i.e. exactly what it hands to `Master` — into the tap at the end of *every* `processBlock` exit path (bypass, mute, solo-gated silence, normal), via one `finishBlock` helper the branches all funnel through. No allocation, no locks: an atomic pointer load/store and, when armed, one `copyFrom` per leg. `StemSession` preallocates one tap buffer per strip, sized to the render's block size, before arming any of them, and disarms every one on the way out (success, cancel, or setup failure) — a subsequent normal render never writes into memory the session already freed.
- **The choreography lives in `StemSession` (`Source/Transport/StemSession.h/.cpp`), a deliberate sibling of `BounceSession` rather than one class generalised over "one writer vs N".** Both classes' shapes are identical — validate → suspend device+external-MIDI → construct the driver (reprepares the graph) → stop/unloop/locate/play → stream blocks → restore — and the genuinely shared pieces (`synth::validateBounceOptions`, declared in `BounceExporter.h`; the metronome/external-MIDI RAII guards, `Source/Transport/BounceGuards.h`) are factored out so neither duplicates them. `BounceExporter`'s own behaviour and test suite are unchanged by this. Where `BounceSession` owns one `juce::AudioFormatWriter` and writes the graph's own rendered block, `StemSession` owns a `std::vector` of writers (one per strip) and, after each block, writes every strip's tap buffer to its own writer — the mix itself is never written anywhere.
- **Enumeration and naming.** Strips are found by scanning the graph for `ChannelStripModule` nodes (`synth::collectStemStrips`), ordered by ascending node id — the "else node id" stable-order fallback [`docs/mixer/stem-export.md`](../mixer/stem-export.md) allows, since `Source/Transport` has no dependency on the timeline/track model. Files are named `"NN - <strip name>.<ext>"`; `<strip name>` is the node's own `getName()` (there is no user-editable per-strip display name today), so distinct strips read as `"01 - Channel Strip.wav"`, `"02 - Channel Strip.wav"`, etc. — the `NN` prefix alone already makes every name unique.
- **No strips.** `StemExporter::hasChannelStrips(engine)` is a cheap pre-flight scan `MainComponent::promptExportStems` calls before even opening the dialog, so a patch with nothing to export gets `StemExporter::kNoChannelsMessage` ("No mixer channels yet - use Create channels in the mixer first.") immediately; `StemSession`'s own setup fails with the identical message as a defense-in-depth backstop for any other caller.
- **Freeze reuses it too** (`StemSessionOptions::tapStripInput`), and `AudioEngine::refreshFrozenTracks` switches a frozen track's chain off and feeds its strip the rendered copy on every publish: [`docs/timeline/freeze.md`](../timeline/freeze.md).
- **Render to audio track reuses this path.** `StemSessionOptions` (filter, tap before the solo gate, un-mute) narrows a `StemSession` run by `StemRunner` on the message thread (`MainComponentRenderToAudio`), so it suspends the device callback, **external MIDI** and the **sound preview** exactly as an export does (the same `BounceGuards.h` guards), sets and clears `isBounceInProgress_` (autosave, recording and graph edits are blocked the same way) and is refused while recording or another render runs. See [`docs/timeline/render-to-audio.md`](../timeline/render-to-audio.md) and [`docs/mixer/stem-export.md#render-options`](../mixer/stem-export.md#render-options).
- **Atomicity.** Every stem renders to its own sibling `juce::TemporaryFile`; all of them are moved into place only once *every* one of them finished writing successfully. A failed or cancelled export leaves no stem files behind and never touches a file that was already in the destination folder — the folder itself is created (if missing) only after the strip scan succeeds, so a no-strips failure never creates it.
- **The two design decisions that make "the stems sum back to the pre-Master mix" true in every case** (muted/soloed strips still write a file — the tap sits after the strip's own gating, so a silenced strip's stem is silence, never an absent file; `Master`'s Direct input is not a stem, since Direct is not a channel), plus the caveat that both assume every enumerated strip is actually routed into Master's Mix bus (an orphaned or differently-wired strip still gets a stem, and that stem is outside the sum identity), are recorded in [`docs/mixer/stem-export.md`](../mixer/stem-export.md), not repeated here.
- **`StemRunner` (`Source/Transport/StemRunner.h/.cpp`)** is `StemSession`'s chunked, timer-driven twin — `BounceRunner`'s counterpart, same shape, same reason (see the next subsection). `MainComponent::promptExportStems` opens `ExportAudioDialog` in its stems mode (destination is a folder, not a file) and drives a `StemRunner` from it exactly the way `promptExportAudio` drives a `BounceRunner`, sharing `isBounceInProgress_` with Export Audio (the offline render path is exclusive regardless of which of the two is running) and the same `exportDialog_` progress polling in `timerCallback()`.

### Export MIDI

**File > Export MIDI...** sits after Export Stems in the File menu and shares its `Exports/` default folder, but has no render path: `MainComponent::promptExportMidi` reads bpm, time signature and the loop range from the transport snapshot and hands them to `MidiClipFile::exportArrangement`, which writes the timeline document directly. It is therefore not gated on `isBounceInProgress_`. Layout, muting and range-trim rules are in [`docs/timeline/clips.md`](../timeline/clips.md#exporting-the-arrangement).

### Export Audio dialog and BounceRunner — chunked, not threaded

The Export Audio dialog (`Source/UI/Chrome/ExportAudioDialog.h/.cpp`, wired up by `MainComponent::promptExportAudio`) needs a responsive progress bar and a Cancel button that actually works, but `bounce()`'s "message thread, blocking" contract above is load-bearing, not incidental — `AudioEngine::suspendDeviceCallback`/`resumeDeviceCallback`/`prepareForHost` are message-thread only, and `OfflineTransportDriver`'s constructor calls `prepareForHost` too. Running the render on a second thread would call every one of those off the message thread.

The fix is **`synth::BounceRunner`** (`Source/Transport/BounceRunner.h/.cpp`): it drives the *same* `BounceSession` a synchronous `bounce()` would, but from a repeating `juce::Timer` instead of one blocking call — each tick renders a small chunk (64 blocks by default) via `stepRange`/`stepTail`, then returns, letting the message thread's own event loop run in between. There is no second thread anywhere in this path; `BounceSession` never leaves the message thread, so every one of its message-thread-only calls stays exactly where the invariant above requires. At 64 blocks/tick on a 10 ms timer that is on the order of 70x realtime — chunking costs nothing anyone would notice.

This has two consequences a synchronous bounce never had to worry about:

- **The message thread's own timer keeps running mid-render.** `MainComponent::isBounceInProgress_` is what used to be true "for free" (a blocked message thread cannot fire its own timer) and now has to be tracked explicitly. `maybeAutosave()` checks it exactly like `isRecordingActive()`; `guardUnsavedChanges()` (New Patch/Open/Load preset/Quit) checks it too and refuses rather than mutating or replacing the graph out from under a live render.
- **The progress window must be genuinely modal**, not merely visible — `promptExportAudio()` calls `enterModalState(true, ...)` on the launched `DialogWindow`, so the rest of the app cannot be interacted with while a bounce is in flight even though the message thread is technically free to do so. `MainComponent::exportDialog_` (a `SafePointer`) is what `timerCallback()` polls (`BounceRunner::getProgress()`) into the dialog's progress bar, on the app's existing 10 Hz driver rather than a second timer just for this — and it is a SafePointer specifically so a `BounceRunner` completion firing after the window somehow closed early degrades to a no-op instead of a dangling call; `isBounceInProgress_`/`bounceRunner_` are cleared unconditionally in that same callback either way, so the command is never permanently locked out.

`promptExportAudio()` re-publishes the timeline (`publishTimelineAndRebindRecorder()`) unconditionally right before every render rather than gating on "was it ever published" — `AudioEngine::publishTimeline`'s own contract says re-calling it with an unchanged doc is cheap and always correct, which makes a stale-automation-binding bug impossible instead of merely detected.

**Destination defaults and the file-name field.** `promptExportAudio()`/`promptExportPatchOnly()` both resolve their starting folder through `resolveExportSubdirectory(currentBundleDir_, subFolderName)`: a real, saved bundle gets `<bundleDir>/Exports` or `<bundleDir>/Patches` (created on demand), an unsaved project falls back to the same `ProjectBundle::getDefaultProjectsDirectory()` root every other save/open dialog uses. Neither subfolder is a `ProjectBundle`-reserved name — unlike `Audio/`/`Peaks/` they carry no asset-integrity contract, and `AssetManager::cleanUnusedAssets` never walks past `Audio/`, so nesting them inside the bundle is safe. `ExportAudioDialog` shows the unsaved case as a one-line, non-blocking tip ("save first") rather than refusing — exporting into an unsaved project's `Music/AgentSynth` root is a legal, permanent choice, not an error state. The dialog's own file-name field defaults to `currentPatchName_` (not a fixed "Bounce"), is user-editable, and is kept separate from the folder picker (`chooseDestinationFolder()`, directory-only) so the two rows can never disagree about what the export is actually called. A destination that already exists on Export triggers a three-way prompt (Overwrite / Save as Copy — appends " 2", " 3", ... before the extension / Cancel) rather than a plain overwrite-or-cancel.

Two smaller fixes ride along with the destination defaults above: `ExportAudioDialog` now overrides `paint()` to fill `findColour(juce::ResizableWindow::backgroundColourId)` (see [`Source/UI/CLAUDE.md`](../../Source/UI/CLAUDE.md)) — without it the window showed through as the OS's default light background regardless of theme, since a plain `juce::Component` paints nothing on its own. And the tail control now has a Seconds/Bars toggle (4/4 assumption, the same one the metronome's downbeat detection uses — this app has no time-signature concept anywhere else) backed by a small `ExpandingRangeSlider` subclass whose text box grows the slider's range instead of clamping a typed value away. Cmd+Shift+E (`"exportAudio"` in `ShortcutManager`) opens the dialog — see [`shortcuts.md`](../control/shortcuts.md).

**The loop range as a range source, decoupled from the loop arm.** The dialog's "Range" row offers two radio options — *Whole arrangement*
(`TimelineDoc::getArrangementEndBeat()`) and *Current loop range* — and the loop locators became the second of these. The locators are the
range source, not a live-loop property: `PositionSnapshot` carries `loopStartPpq`/`loopEndPpq` independently of the `looping` flag (a
`setLoop(start, end, false)` writes all three), so a merely *disengaged* loop still names a real span. The *Current loop range* option is
offered whenever that region is non-degenerate (`loopEndPpq > loopStartPpq`), whether or not looping is armed — `promptExportAudio()` decides it from
the snapshot's region alone, and `ExportAudioDialog` never sees an arm flag (its `hasLoopRange` constructor argument is the decision, not the flag).
There is deliberately no auto-fallback to the whole arrangement and no separate "locators unset" state to detect: `TransportService` always carries a
valid `[start, end)` (its own default is `[0, 4)`), so only a *collapsed* region (`end <= start`) disables the option. The exporter needs no change:
it already renders whatever `[startBeat, endBeat)` the caller hands in and unloops for the duration, so an armed and a disengaged region at the same
locators bounce byte-identically — pinned by `BounceExporterTest.LoopRangeWithLoopDisabledBouncesTheLoopSpan` and
`ArmedLoopBouncesByteIdenticallyToADisengagedOne`.

### Metronome + count-in

`Source/Transport/Metronome.h/.cpp` (`synth::Metronome`) — a click generator that is a pure audio-thread synth, not a graph module: `AudioEngine` owns one (`metronome_`, exposed via `getMetronome()`) and calls `renderClicks(buffer, transport.getCurrentBlockInfo())` directly from `renderPass`, **after** `mainProcessorGraph.processBlock` and **before** `renderNextBlock`'s master-mute zero-fill.

- **Why post-graph, and why the ordering matters.** Nothing inside the graph — no module, no future in-graph recording tap — can ever see the click, because it is summed into the buffer only after the graph has already finished with it. Master mute clears the *whole* buffer after this call runs, so it silences the click along with everything else the engine produces — deliberate, mirroring how master mute already treats the graph's own output. A bounce (`BounceExporter::bounce`) is the one place this "post-graph" property is *not* automatically enough: a bounce captures exactly the post-graph buffer, which is the click's insertion point, so it cannot rely on the summing order to keep the click out — see below.
- **Beat-crossing scan.** Mirrors `TimelineMidiSourceModule`'s loop-wrap-aware scan exactly: a block that doesn't cross the loop end is one beat range `[startPpq, endPpq)`; one that does is two — `[startPpq, loopEndPpq)` at offsets `[0, loopWrapSample)`, then `[loopStartPpq, ...)` for the remainder. Every integer beat inside a range fires a click (a range beginning exactly on an integer, e.g. transport start, still fires — no beat is ever skipped or double-fired across two blocks that tile exactly). A beat is a **downbeat** (bar start) when `fmod(beat, beatsPerBar) == 0` (`beatsPerBar = timeSigNumerator * 4 / timeSigDenominator`, the same "a beat is always a quarter note" convention `TimelineTransportBar`/`TransportService::getPosition()` use) — 1600 Hz / amplitude 0.35, vs. 1050 Hz / amplitude 0.25 for every other beat, each an exponentially-decaying sine burst to −60 dB over ~4 ms.
- **Clicks span block boundaries.** A fixed pool of 4 voices (`{samplesRemaining, phase, phaseInc, amp, decayMul}`) persists across calls rather than resetting per block, so a click starting 5 samples before a block ends continues into the next call with no phase or amplitude discontinuity (`MetronomeTests.cpp`'s `ClickSpansBlockBoundary` proves this by comparing a two-call split render against an uninterrupted single-call render of the identical click). Overflow (a 5th click while all 4 still ring) steals the voice with the **fewest samples remaining** — every voice starts with an identical countdown, so that is the one that has rung the longest. Zero allocation, zero locks, zero logging.
- **Enabled vs. forced-on.** `setEnabled`/`isEnabled` is the user-facing toggle (message thread writes, audio thread reads, both relaxed atomics). `setForcedOn`/`isForcedOn` is OR'd with it — the count-in pre-roll (below) forces the click audible through the pre-roll bars regardless of the user's own toggle. With **neither** set, `renderClicks` is a complete no-op: it does not touch the buffer and does not advance any voice state, so a disabled metronome costs two atomic loads and nothing else (`DisabledMetronomeIsSilentAndFree`).
- **Options.** `MetronomeOptions` (`Transport/MetronomeOptions.h`): click volume, `ClickSound` (Beep is the original sine; Wood adds a second partial and rings 12 ms; Tick mixes in deterministic noise for 2 ms; Soft is a low sine ringing 15 ms), accent on the first beat, only while recording and a half-beat click. They are relaxed atomics set by `setOptions` from the transport bar (persisted app settings, not graph parameters); volume is read as each click starts. `setRecording` (fed each block in `renderPass` from `recordingEngaged_` or an input take capturing) is only read with "only while recording": the click plays when `forcedOn || (enabled && (!onlyWhileRecording || recording))`, so the count-in's forced click bypasses it, and with the toggle off a count-in of 1 or 2 bars is a count-in-only click. Half-beat clicks (60 % of a plain beat, never a downbeat) step the scan by 0.5 beat in both `scanRange` and `scanBars`.
- **Bounce force-off.** `Source/Transport/BounceGuards.h`'s `synth::MetronomeForceOffGuard` (RAII, shared by `BounceSession` and `StemSession`) saves `isEnabled()`/`isForcedOn()`, forces both off, and restores them in its destructor — unwound on every exit path (success, cancellation, every early-return failure), constructed right after the session obtains its `transport`/`graph` references so it is alive for the rest of the render. This is the explicit mechanism the post-graph-summing paragraph above says is needed: summing order alone keeps the click out of anything *inside* the graph, but an offline render reads the post-graph buffer, so nothing structural saves it there.
- **Count-in choreography.** A persisted setting, `"timelineCountInBars"` (0/1/2, default 0, restored/persisted by `TimelineTransportBar` alongside `"timelineMetronomeEnabled"`), read by `MainComponent`'s `onRecordToggled` handler (the record flow) at the moment Record is clicked:
  - **Stopped, count-in > 0:** `punchInBeat = current ppq`; `preRollStart = max(0, punchInBeat − countInBars × beatsPerBar)`; `transport.locateBeat(preRollStart)`; `metronome.setForcedOn(true)`; `transport.play()`; `midiRecorder.startRecording(armedTrack, punchInBeat)` — the SAME `punchInBeat` is both the recorder's bookkeeping value and (see below) its audio-thread filter threshold.
  - **Already playing, or count-in off:** no pre-roll, no forced-on — `punchInBeat` is simply the current position, matching the transport's original "record implies roll" behaviour exactly (`RecordWhilePlayingSkipsCountIn`).
  - **Clearing forced-on.** `MainComponent`'s existing 10 Hz poll clears `setForcedOn(false)` once `position.ppq >= midiRecorder.getPunchInBeat()` (gated on `midiRecorder.isRecording()`, idempotent once already false). `commitMidiRecording()` also clears it unconditionally on every stop (explicit or auto-committed) — a take that was never in a pre-roll simply clears an already-false flag.
- **Punch range.** The audio thread is unaware of a punch range's end: `punchInBeat` stays the only value captureBlock reads. The range is applied on the message thread when the take is previewed or committed ([punch](../timeline/punch.md)); no new value crosses to the audio thread.
- **The punch-in filter.** `MidiRecorder::captureBlock` drops any event played before the take first reached `punchInBeat` (a relaxed `std::atomic<double>`, written by `startRecording` before `recording` flips true and never mutated again until the next `startRecording`); once an audio block has reached it (`punchReached_`) nothing is dropped, so a loop pass after the first records from the loop start — this is what makes a count-in's pre-roll audible (the performer hears the click and can play along) but never committed to the take. `startRecording`'s `punchInBeat` parameter therefore does double duty: informational bookkeeping for every existing caller that passes "now" (the filter is then a no-op, which is why no pre-existing test needed updating when the filter was added), and the actual audio-thread cutoff for the count-in's pre-roll callers.
- **UI.** `TimelineTransportBar` gains a metronome toggle (a drawn "quarter note" `juce::Path`/`juce::Rectangle` glyph, no assets — see [`docs/timeline/transport.md`](../timeline/transport.md#metronome-and-count-in)) with a corner menu whose options popover holds the 3-item count-in ("Off"/"1 bar"/"2 bars"), both persisting themselves via the bar's own `setApplicationProperties` (the same restore/persist-on-change idiom `TimelinePanelComponent` uses for its snap combo) rather than routing through the panel, which has no other reason to know either setting exists.

### Sound preview

`Source/SoundBrowser/SoundPreviewPlayer.h/.cpp` (`synth::soundbrowser::SoundPreviewPlayer`) plays the one sound the Sounds view is previewing. `AudioEngine` owns it (`soundPreview_`, `getSoundPreview()`), and it is **not** a graph module: it is summed in `renderNextBlock`, the funnel the standalone device callback and the hosted `processHostBlock` (plugin processBlock, bounce, stems) both go through.

- **The summing point.** After the master mute and the load gate, before `scrubNonFiniteOutput`. So the song's volume, mute and master effects never touch it (a muted master still lets a preview through, at the preview's own gain), and a NaN from a bad file still cannot reach the device or the host. In plugin mode it lands in the plugin's output buffer, since that buffer is what `processHostBlock` fills.
- **Rendered sounds.** `playRendered(buffer)` plays a buffer the caller already rendered (the key pickers' default scale sound, `Source/SoundBrowser/KeyAuditionSound.h`) through the same FIFO and clip ownership as a decoded file: Stop, then Play, with at most `kMaxHeldClips` clips held; the audio thread only reads it. The buffer is rendered at `getSampleRate()`, stereo, with its own envelope per note. Playing one cancels a decode in flight, and the Sounds view's preview and the key audition cut each other.
- **Own gain.** `setGainDb` (-60 to +6 dB, -60 is silence, default -6) ramps linearly across each block, so a slider drag never zips.
- **Decode off the audio thread.** `play(file, alignToBar)` returns a request id and posts a stop for the sound that plays. A decoder thread reads the file (first 60 s), converts it to the device rate and hands the finished buffer over through a small `AbstractFifo` of commands (many producers under a mutex, one consumer: the audio thread). The audio thread only reads finished buffers, never allocates, locks or opens a file; a clip freed on the message thread waits until the audio thread's sequence number has passed it (`liveFloor_`). A request replaced before it finished decoding never plays.
- **Fades.** A cut is a 5 ms fade out; every start is a 1 ms fade in.
- **Loops start on the bar.** With `alignToBar` and the transport playing, the start is deferred to the next bar line: the sample offset is `llround` of the beats to that line over beats per sample, from the block's `BlockTimeInfo` (the first pass of the callback, so automation slicing does not change it); a loop wrap before the line defers it again. Stopped transport: the sound starts at once. The loop-start preview does not stretch the song's clock: `play(file, alignToBar, LoopTarget)` has the decoder thread time-stretch (and, with Match key, pitch-shift) the finished buffer to the song's tempo and key before it is posted, so the audio thread still reads a plain buffer and `process` allocates nothing ([loops match the song](../layout/sound-browser.md#loops-match-the-song)). A loop with no known tempo plays as recorded.
- **Never in an export.** `MetronomeForceOffGuard` (`Source/Transport/BounceGuards.h`) also stops the preview and calls `setSuspended(true)` for the length of a bounce or stem export, so nothing of it reaches the file and a decode that finishes mid-export is dropped.
- **Tests.** `Tests/SoundBrowser/SoundPreviewPlayerTests.cpp` renders offline and measures: peak within 0.5 dB of the slider's gain after a muted master, the largest sample step over a cut, the first sample of a loop (exactly the next bar, slicing on and off), the plugin processor's `processBlock`, zero allocations in `process`, and silence in a bounce.

### Input monitoring & feedback guard

Two things play the device input live, each with its own gate and its own guard:

- **An audio track's own input**, through its Track Audio node, when the track's [Monitor mode](../timeline/tracks.md#monitoring) says so. Per pass, right after the device input is published, `AudioEngine::publishInputMonitorContext` (`AudioEngineTrackMonitoring.cpp`) parks a `TransportService::InputMonitorContext` on the carrier: the device-input-to-snapshot map (the one input takes read), whether Record is engaged (`setRecordingEngaged`, set synchronously by the Record press so Auto never drops the input between Play and the poll starting the takes, OR any input take capturing), the open input device's name hash (0 when hosted) and the guard's report slots. The track's monitor mode and input come from the `TimelineSnapshot` (`TrackInfo::monitorMode`, `inputFirstChannel`, `inputNumChannels`, `inputDeviceHash`), so nothing crosses threads except through the EpochExchange. `synth::TrackInputMonitor`, owned by the node, decides with `synth::monitorHearsInput`, refuses an input picked on another device (the hash), and adds the input into the node's output. While the input is heard the node's own clips are not mixed in (`wouldHear`; see [Monitoring](../timeline/tracks.md#monitoring)).
- **The per-track feedback guard.** The monitor measures its own input's peak each block; at or above `kMonitorGuardPeakThreshold` (0.97) for `kMonitorGuardSustainSeconds` (0.25 s, a consecutive-samples run) it latches that track's monitoring off, skips the tripping block, and files the track id in `synth::MonitorGuardReports` (16 lock-free slots; a track already waiting is not filed twice). The rising edge of the track's armed flag clears the latch. `MainComponent`'s 10 Hz poll drains the reports (`consumeMonitorGuardTrips`) and shows "Vox input muted - sustained clipping". Other tracks keep monitoring.
- **The hand-patched Audio Input module**, described below. Its gate is now set from the patch alone (`refreshAudioInputGate`: on while an Audio Input node has a cable out, re-derived on every `publishTimeline`, graph change and plugin publish), not from the armed tracks; the engine-wide guard below is its backstop.

Live device input reaching the graph makes a mic → speaker loop *possible* the moment a user patches *Audio Input* onward — a resonant filter or a delay with feedback turned up is a genuinely dangerous loop, not a hypothetical one. Two mechanisms, both **ungated** (input-path safety, not a timeline feature):

- **The monitoring gate.** `AudioEngine::setInputMonitoringEnabled(bool)` / `isInputMonitoringEnabled()` is an `std::atomic<bool>` (default **false**), published once per render pass to the transport carrier — `TransportService::setInputMonitoringEnabledForBlock`/`isInputMonitoringEnabledForBlock()`, the same "the playhead is the one handle every module already has" pattern the device-input snapshot and the timeline snapshot use. `AudioInputModule::processBlock` reads the carrier (never the engine atomic directly) and **clears its own output** when it reads false — the engine's device-input *capture* (`captureDeviceInput`) is completely unaffected, so a track recording straight off the device input still works even with monitoring off; only what this module hands the rest of the graph is gated. Recording *taps the graph*, so "monitoring enabled" **is** the record path for input chains — gating anything upstream of the module would break recording, not just monitoring.
- **The feedback guard.** `AudioEngine::runFeedbackGuard`, called from `renderPass` **post-graph, pre-master-mute** — right beside the metronome click, after it sums in, so the guard sees exactly what would reach the speakers. Only evaluated while monitoring is enabled (a loud synth alone, or a loud device input the user never wired anywhere, can never trip it): each render pass it takes the peak sample magnitude across the graph's **output** channels only (`mainProcessorGraph.getTotalNumOutputChannels()` — a device with more inputs than outputs parks the extra input channels past the output count in the same render buffer, and a hot mic sitting there unconnected to anything is not feedback) and accumulates a **consecutive-samples** run (not a block count, so the timing is block-size-agnostic — control-rate slicing evaluates the same total elapsed samples in smaller steps) for every pass whose peak is at or above `kFeedbackPeakThreshold` (**0.97**), resetting the run to 0 the moment a pass falls under it. Once the run's elapsed time reaches `kFeedbackSustainSeconds` (**0.25 s**), the guard: disables monitoring (the *same* flag the gate above reads), latches `feedbackGuardTripped_` for the UI, and **zeroes that render pass's entire output immediately** — it does not wait for the disabled flag to take effect on the next pass, which could be a whole device block away. It cannot pin an exact in-block trip sample (the peak is measured over the whole pass), so it clears the whole pass rather than guessing an offset. The run also resets whenever monitoring is off, so a loud stretch that happened before monitoring was enabled can never count toward a trip the moment it's switched on.
- **UI surfacing + the reset rule.** A trip also latches `audioInputGuardLatched_` in the engine, which keeps `refreshAudioInputGate` from re-opening the gate while the patch stays as it is. The latch clears only when no Audio Input node is wired any more: unwiring it and wiring it again is the explicit reset gesture; simply leaving it wired after a trip must not silently re-enable monitoring. `MainComponent`'s 10 Hz poll consumes `consumeFeedbackGuardTripped()` (an atomic exchange, **exactly once** per trip) and shows `statusBar.showMessage("Input muted - sustained clipping (feedback protection)")`. Nothing in the poll turns monitoring on any more.
- **Thresholds are public `constexpr` on `AudioEngine`** (`kFeedbackPeakThreshold`, `kFeedbackSustainSeconds`) rather than buried in the `.cpp`, so a test asserting the guard's timing does not have to duplicate the numbers by hand. 0.9 and 0.95-amplitude signals both sit under the 0.97 peak margin and must never trip however long or bursty they run (`FeedbackGuardTest.FalsePositiveCorpus`); a 3-block loud transient is far short of the 0.25 s sustain margin (`BriefTransientDoesNotTrip`).

### Live hum monitor

A MIDI track whose input is a device channel (`Track::hasVoiceInput`) follows the voice. Each render pass,
`AudioEngine::renderPass` runs `LiveHumMonitor::runPass` after the device input and monitor context are published
and before MIDI capture. For every voice track in the snapshot that `monitorHearsInput` says hears its input, or
that is armed while a take records (Monitor Off still records, like an Audio track), and whose input is on the open
device, it feeds the input to that track's `LiveHumFollower` (a YIN `PitchTracker`
plus a causal note state machine: a note starts after a few steady voiced frames, changes with hysteresis, ends
after a short gap). The note on/off events, with sample offsets, go two places:

- the `VoiceNoteTable` on the transport carrier (`setVoiceNotesForBlock`), which that track's Track In node merges
  into its own MIDI output (`synth::TrackInVoice`, channel 1), so its instrument plays about 0.1 s behind the voice
  (only while the monitor hears the input; a record-only take has no entry, so the node is silent and releases);
- the callback's sourced MIDI block on the track's own lane `voice:<trackId>`, so a take on that track records them.

Stopping (disarm, monitor Off while not recording, input None, track removed, snap setting changed, Track In bypassed, muted or
unbound) releases the sounding note exactly once. With `voiceSnap` and a song key, pitches snap to the key's
scale; otherwise they are kept at the exact pitch. Notes held 0.15 s or more feed per-track key weights
(`suggestedVoiceKey` after about a second). The audio path never allocates: slots, tables and the tracker buffer
are sized in `prepare`/`reset`.

**The take's frames.** The follower's notes only drive what you hear; the clip a voice track records is built from a
second `PitchTracker` per slot with Convert to MIDI's own `PitchTrackerSettings` (window 1024, clarity 0.75, 40 dB
relative gate). While the track is armed, the transport plays and recording is engaged (Monitor On or Off), each pass
pushes the track's input to it and appends its frames (100 per second, up to 600 s like Convert's analysed audio) to a
store sized in `prepare()`. The first pass of a take resets the tracker and the count and stores the take's start beat
and tempo. The store is a seqlock: `takeSerial` is odd while a take resets, `takeCount` (release) publishes the frames.

**The hand-off.** `MidiRecorder` targets for voice tracks carry `voice = true`; `MainComponent` installs a
`VoiceTakeSource` at record start (`MainComponentConvertToMelody::voiceTakeSource`). At `stopAndCommit` (message
thread) it calls `LiveHumMonitor::claimTakeFrames` (acquire on the count, a copy, a serial check, once per take), then
`voiceTakeMelody` = `framesToMelody` (the take-wide level gate, `cutNotes`, `notesToMelody`, the same chain
`humToMelody` runs for Convert to MIDI) with the track's Notes setting, the song key and the grid, shifted earlier by
`getRecordingLatencySamples()` read at record start like an audio take. Those notes replace the live lane's notes for
that target; when no take is available the live lane's notes are recorded as before. Thread contract: only the audio
thread writes the store, only at a take's start and by appending beyond the published count; it does not touch
frames `[0, count)` again until the next take starts, which needs the transport to roll with recording engaged, and
that comes after `stopAndCommit` returned. A start that races a pending commit bumps the serial and the copy fails
instead of tearing. A take recorded across a loop wrap keeps one continuous time line.

### Mixer solo gate

Solo on a `Channel Strip` is a **render-time gate, never a parameter write** ([`docs/mixer/mixer.md#solo-is-a-render-time-gate`](../mixer/mixer.md#solo-is-a-render-time-gate)). Each strip keeps its own `soloed_` flag (an atomic, persisted only in trusted extra state); the engine owns `soloedStripCount_`, "how many strips are soloed?", and publishes `count > 0` once per render pass through the same carrier as the monitoring gate above — `TransportService::setMixerSoloActiveForBlock` / `isMixerSoloActiveForBlock()`, set in `renderPass` before the graph runs. While it is set, every non-soloed strip (bypassed or not) and `Master`'s Direct input output silence.

- **The count is recounted on the message thread by scanning the graph** (`AudioEngine::refreshSoloGate`), never incremented/decremented by hand. It runs inside `publishTimeline`, which every graph change already has to reach (see [App wiring](app-wiring.md#app-wiring--who-owns-the-timeline-and-every-hook-that-keeps-it-in-step)'s hook inventory), so a deleted, replaced or undone soloed strip can never leave the mix stuck silent. The plugin's `setStateInformation` replaces the graph without publishing, so it calls `refreshSoloGate()` itself. **A new path that changes the graph without reaching `publishTimeline` must do the same.**
- **`AudioEngine::setChannelStripSoloed(nodeId, bool)`** is the one call a UI makes: it flips the strip's flag and recounts, ordered so no render pass ever sees the gate closed with nothing soloed (solo raises the flag first; un-solo drops the count first).
- **Offline renders honour solo today.** A bounce drives the same `renderPass` (via `OfflineTransportDriver` -> `processHostBlock`), so a soloed strip silences the rest of an exported mix exactly as it does live. Stem export must decide whether a render forces the gate open, the way the metronome is forced off.
- **Known quirks, inherent to extra-state persistence**: a solo toggle does not move the undo edit serial (no dirty flag, no autosave on its own), and because solo rides in the graph snapshot, undoing an unrelated earlier graph edit restores the solo state that snapshot held.

### Audition monitor

A key picker's scale is heard through a muted sound or while another is soloed. `AudioEngine::getAuditionMonitor()` (`synth::AuditionMonitor`, message thread) flags the node the run plays through and every node downstream of it (`ConnectionIndex`, forward over every cable): `ModuleBase::setAuditionAudible` makes `ModuleOutputStage::muteParamForRender` read the Mute parameter as off, so the normal mute fade runs, and `ChannelStripModule::audibleLegsThisBlock` and `MasterModule::isDirectGatedThisBlock` ignore the solo gate. Nothing is written to a parameter or to a solo flag, so the mixer and the saved project keep the real state; `isMuted()` off the render thread still returns the parameter. The flags clear 2.5 s after the run ends (`kTailMs`), when the next run starts elsewhere, or as soon as the transport plays (polled every `kPollMs`, so a muted sound never leaks into the song). A flagged module that is muted skips the output stage's idle fast path (`ModuleOutputStage::isIdle`), because only the slow path reports the effective mute to `isMuted()`. Known limit: Master's Direct input is one summed bus, so while a run that plays through Direct is flagged, other Direct sources are also ungated from a solo for that time. Tests: `Tests/UI/Layout/KeyAuditionRenderTests.cpp` (muted and solo-elsewhere renders), `SequencerKeyFieldTests.cpp`.

### Project load gate

While a project opens on screen the output is silent until the patch is complete: `AudioEngine::setLoadGateOpen(false)`
(any thread; an atomic) clears the rendered buffer in `renderNextBlock`, right after the master-mute clear and before the
non-finite scrub, so the graph keeps running and the gate catches the metronome too. It is a separate switch from the
user's master mute, which it never reads or writes; either one silences. When it opens, the output ramps from silence to
full over 15 ms (the gain lives on the audio thread, `loadGateGain_`, and the ramp stops mid-block where it reaches
full), so a patch already sounding does not click on. It is open by default, so every engine that never opens a project
on screen is unaffected. `ProjectLoadPipeline` closes it at the start of an on-screen open and opens it once every asset
is in and the reveal has drawn the last cable, or at once when the load fails or another open replaces it
([project-bundle.md](project-bundle.md#opening-a-project-on-screen)). Tests: `Tests/Engine/LoadGateTests.cpp`.

### Normalling (FRO324)

Right borrows Left while Right is unpatched — the "L / Mono" convention VCV Rack, Softube Modular,
Cardinal and Eurorack all ship (see epic FRO323 for the survey). **Render-time only, never a graph
edge**: `AudioEngine::refreshNormalling()` recomputes two atomics by scanning the graph, and
`renderNextBlock`/each module's own `processBlock` reads them once per block.

- **Audio Output.** `outputRightNormalledFromLeft_` is true iff the graph declares >= 2 output
  channels and the bare `AudioGraphIOProcessor` sink has an incoming connection on raw ch0 and none
  on raw ch1. `AudioEngine::renderNextBlock` copies ch0 onto ch1, sample-exact, right after the
  render pass — **before** the master-mute clear (so muting still silences both legs) and the
  FRO161 non-finite scrub (so a borrowed sample is scrubbed the same as a real one). A multichannel
  output past the first pair never normals.
- **Dual I/O modules.** Every `ModuleBase` with a genuine stereo AUDIO input pair
  (`hasStereoAudioInputPair()` — the FX that read it through `mapStereoPairInput`/`mapStereoKeyInput`,
  plus the split-block `Filter`/`VCA`) gets its own `normalLeftToRight_` atomic, true iff it is
  currently split (`isDualIO()`), its raw ch0 is patched and its `rightAudioLegChannel()` is not. A
  collapsed (non-Dual) jack is skipped (a mono cable already fans onto both raw legs, and an old
  project's Left-only chain keeps its sound) with two exceptions: the module says so
  (`normalsRightWhenJoined`, the joined mono VCA), or the jack is the FX layout (Right on ch1: a Gate,
  an EQ) and a poly voice fan sums onto its Left (more than two voices of one source on ch0;
  `GraphEditor::resolvePolyLink` wires a poly fan into that one jack that way), so Right borrows the
  chord. Each such module's `ModuleBase::applyLeftRightNormalling()` runs at
  the very top of its own `processBlock`, before the bypass/mute branches, so both branches see a
  filled Right leg exactly as if the user had cabled it.
- **Recomputed beside the solo gate, AND on the graph's own change broadcast.** `refreshNormalling()`
  runs inside `publishTimeline()` (right after `refreshSoloGate()`) and from the plugin's
  `setStateInformation` path — same reasoning as the solo count, so undo/redo and preset load pick
  it up for free. Those two are not enough on their own: a plain canvas cable drag/unplug goes
  through `MainComponent::reconcileTimelineBindingsOnly()`, which deliberately never calls
  `publishTimeline()`. `AudioEngine` also listens to `mainProcessorGraph` as a
  `juce::ChangeBroadcaster` (already true for the sidechain-key recount, FRO317) and calls
  `refreshNormalling()` from `changeListenerCallback` on every node/connection add or remove — the
  same broadcast JUCE coalesces asynchronously on the message thread, so a normal cable edit is
  covered without adding a second, synchronous call site in `GraphEditor`.
- **`GraphEditor::resolvePolyLink`'s old null-dest mono-broadcast branch is gone** (it duplicated a
  mono cable onto Output's raw ch0 AND ch1, added in #532 for FRO23's "reconnect the chain" heal).
  A mono cable — hand-drawn or healed — now lands on Output's Left alone; normalling fills Right
  for as long as it stays unpatched, which is audible rather than a second edge.
- **The card says so.** While `isOutputRightNormalledFromLeft()` is true the Audio Output card's Right jack reads a
  dimmed "Right (follows L)" (`detail::audioOutputJackLabel`, ModuleComponentInternal.h), and the jack tooltips say one cable on
  L / Mono plays on both sides until Right gets its own. The card repaints on the graph broadcast that refreshes the
  flag (`CanvasMemo::changeListenerCallback`). Guard: `GraphEditorTest.AudioOutputRightReadsFollowsLeftOnlyWhileLeftAloneIsCabled`.
- **Every split module says so too.** A Dual I/O module with a stereo input pair (Filter, VCA, the FX) whose Left has a
  cable and Right has none (`ModuleBase::isNormalLeftToRight()` with Dual I/O on) reads "<Right label> (follows L)",
  dimmed, with the same tooltip (`detail::rightInputFollowsLeft`, ModuleComponentInternal.h; the card repaints on the same
  broadcast). Guard: `DualIOFollowsLeft.EveryStereoPairModuleSaysRightFollowsLeftWhileOnlyLeftIsCabled`; scenario
  `Tools/ui-verify/scenarios/dual-io-right-follows-left.yaml`.

### Stereo down-mix (FRO326)

A stereo pair cabled into one **mono-only input** plays the **average**, `0.5 * (L + R)` (-6 dB),
not the sum — the standard down-mix (Web Audio, Ableton Utility), and the second half of the FRO323
policy. JUCE's graph sums every edge landing on one input channel at unity and has no per-edge gain,
so without this a Dual I/O source's Left and Right both cabled into one jack (by hand, or by
splitting the source mid-chain — [fx-modules.md](../modules/fx-modules.md#splitting-a-split-block-module-that-was-wired-mono))
jumped up to +6 dB. **Render-time only, never a graph edge.**

- **The scan.** `synth::publishStereoDownMix` (`Source/AudioEngine/StereoDownMix.cpp`) runs at the
  end of `refreshNormalling()`, so it shares normalling's three triggers (publishTimeline, the
  plugin's `setStateInformation`, the graph's change broadcast). For every `ModuleBase` it sets a
  64-bit mask, `ModuleBase::setInputDownMixMask`: bit `c` is set iff every feed into raw input `c`
  is one leg of a **whole** stereo pair from one source node, and at least one pair is there. A
  `ModuleBase` source pairs voice `v`'s Left (raw `v`) with its Right (`rightAudioLegChannel() + v`);
  any other source (the graph's Audio Input node) pairs ch0/ch1.
- **Hand-built mixes stay at unity.** A channel with any unpaired feed (a third mono cable, one leg
  only, legs from two different sources) is left alone: the graph has already summed the feeds, so
  one pair cannot be scaled without scaling the rest. Two whole pairs into one jack are each
  averaged.
- **A silent source does not count.** A feed from a sound source (Oscillator, Wavetable, Noise, Pluck)
  that is bypassed, muted, or at Level 0 with nothing on its Level jack adds exact zeros, so the scan
  leaves it out (`synth::findSilentSources`): cabling one next to a pair changes nothing, bit for bit.
  Its Level leaving 0 makes the channel a hand-built mix, so the pair steps back up to unity at that
  moment. Silence is a parameter and no graph broadcast reports it, so a 10 Hz message-thread poll
  (`AudioEngine::timerCallback`, comparing `synth::silentSourcesSignature`) runs `refreshNormalling()`
  when it changes; a bounce uses the state at its start plus whatever the poll saw.
- **The gain.** `ModuleBase::processBlock` is `final` and calls `applyInputDownMix` (scale every
  marked channel by `ModuleBase::kStereoDownMixGain`, 0.5) before the module's own
  `processModuleBlock`. So it runs before the bypass/mute branches and before L/Mono normalling: a
  Dual I/O Left fed by a pair is averaged first, then Right borrows the average. Fixed at -6 dB; a
  -3/-4.5 dB preference was considered and not built.
- **Not covered.** A collapsed stereo jack dropped onto a mono jack wires Left only
  (`GraphEditor::resolvePolyLink`), so there is no sum to average; widening that to both legs is a
  separate behaviour change. Hosted plugins report no right leg (`rightAudioLegChannel()` is -1), so
  their L/R outputs into one jack still sum.
- Pinned by `Tests/Engine/StereoDownMixTests.cpp`; every processor x source x silent state by
  `Tests/Engine/AudioRendering/SilentSourceTransparentTests.cpp`.

### Render shortcuts

A shortcut skips work only when the result is provably bit-identical to doing it: the ADSR renders a block with every
voice idle and a silent gate without its per-sample loop, and the Oscillator reads its global CV jacks' first sample
without scanning the whole block. Each one checks `synth::RenderShortcuts::enabled()` (`Source/Modules/RenderShortcuts.h`,
on by default), so a test or `PROFILE_NO_SHORTCUTS=1` can render the reference path, and each has a test in
`Tests/Modules/RenderShortcutsTests.cpp` that renders both paths and compares every output sample and published meter
bit for bit. A new shortcut joins that file and the switch, never a looser comparison.

#### Sleep on silent input

`ModuleBase::renderSilentBlock` lets a module skip a block it can prove is a fixpoint: `processBlock` calls it only
while the output stage is idle (no bypass, mute, fade, Mix or Pan work) and no MIDI arrived. A module sleeps only when
every audio input it reads is exactly zero, its DSP state is exactly zero, no smoother it reads is moving, and the
output it would write is zeros; it still does the block's bookkeeping (view pushes, published atomics, CV clears). A
ringing tail therefore plays out on the full path until denormal flushing makes the state exactly zero; there is no tail
length guess. The Filter (mono ladder types with zero CV and Pitch, `Filter/FilterModuleSleep.cpp`; Notch, Custom and
poly never sleep) and the VCA (mono, silent audio and a steady gain) implement it. A resonant ladder's tail does not
always reach zero on its own: near zero the tanh table's index is quantised (an ulp of 63.5 is about 4e-6), so the
feedback loop can hold a limit cycle around 1e-6 for good, and the Filter then never slept again after a note. So
`ResonantLadder::process` sets a whole state below `kRestFloor` (1e-5, about -100 dBFS) to exact zero at the end of a
block of exact silence, in every path (live, bounce, sleeping), and `ARingingTailComesToRestAfterSilence`
(`Tests/Modules/ResonantLadderTests.cpp`) holds it. The bypassed Parametric EQ already
does no band work beyond clearing its two outputs (it no longer clears its 75 input-only CV channels, which the graph
hands it read-only or straight from their source). A sleeping block writes +0 where the full path can write -0, so the bench hash
maps -0 to +0. `Tests/Modules/SilentSleepTests.cpp` compares both paths sample for sample and asserts the sleep ran.
On the Load test project (512-sample blocks, shortcuts on vs off): idle 427 us vs 595 us, playing 669 us vs 698 us, same
hash in all four.

#### Oscillator sleep

A mono Oscillator nobody can hear this block skips its waves. Who can hear it is proved on the message thread
(`Source/AudioEngine/OscillatorSleepProof.cpp`, re-run at the end of `refreshNormalling`, so on every graph change the
normalling sees): every cable into it is MIDI; every cable out is its Audio L or R into a VCA's audio input; each VCA's
gain CV (ch1, and the ch8 it falls back to) comes only from ADSR envelope outputs (no gate cable, notes only from the
Oscillator's own MIDI sources), Attenuverters and Macro In/Out channels fed the same way; and nothing upstream of a VCA
has latency or loops back into it. An LFO, any audio source or an unknown module in that cone gives an empty proof. The
proof (the VCAs, envelopes and Attenuverters, with node refs that keep them alive) crosses to the audio thread through
`LockFreeHandoff`; retired proofs are freed by the 10 Hz engine timer.

On the audio thread (`Oscillator/OscillatorModuleSleep.cpp`) the Oscillator sleeps when its MIDI is empty and: it is
mono, has no restart fade, waveform crossfade, sync lead or pending restart; no scope showed it in the last 250 ms; its
low-band trim is at rest (a single voice, or a stack with Rand or Spread apart); every VCA is mono and not bypassed or
muted; every envelope rested last block (whether it renders before or after the Oscillator this block, with no note it
outputs +0) and has no note inbox; and every Attenuverter's curve is linear (an offset curve turns 0 into a gain).
Asleep it runs every state update of the full render in the same order (held notes, pitch smoother and glide, level,
pulse width and pan smoothers, unison gains, Gate and sync counters) and advances each phase with the same float
statements, so a wake-up is sample-identical; it writes zeros. Unlike the other sleepers it does not push its view, so
the card LED keeps its last level. A single-voice stack no longer keeps low-band trim state on the full path either
(it only ever added +-0). Known windows, both the same as normalling's: a VCA bypass or mute toggled between the
Oscillator's check and the VCA's render, and a cable edit before the graph broadcast reaches the engine, can each drop
or keep one block. `Tests/Modules/OscillatorSleepTests.cpp` renders every waveform, unison, glide, a loop-wrap note,
the non-sleeping cones (LFO, audio, offset curve) and a cable edit both ways and compares sample for sample.
On the Load test project (512-sample blocks, same hash on and off, idle and playing) every idle Oscillator sleeps: a
4 s `sample` of the idle render drops from 1005 samples in the Oscillators to 493 (still the Gate and restart CV scans,
the smoothers and the block clear) and from 200 to 57 in the bypassed EQs; the timed means are within this machine's
noise (idle on 293-647 us vs 709-888 us off, playing unchanged).

### Track cut

`synth::cutIntoTrackJobs` (`Source/AudioEngine/TrackCut.h`, message thread) is a read-only cut of the graph into jobs.
A job is one Channel Strip (a track or a bus) with every node that feeds only it, following audio and MIDI cables
upstream and stopping at another strip; a node that feeds two or more strips goes in the one Shared job, and a node no
strip is downstream of (master, outputs, anything after the buses, unrouted nodes) in the one Post job. Every node is in
exactly one job; the result also carries the job-to-job edges, whether they are acyclic and, when they are, a
dependency order. The [multi-core render](#multi-core-render-track-workers) renders by it; the bench's `[cut]` lines
print it.

### Multi-core render (track workers)

On by default in the app (Auto; the rule that makes that safe: the end of this section). `AudioEngine::setTrackWorkerCount(n)` (message thread; 0 is off) renders
each live device block on `n` extra threads, one [track cut](#track-cut) job at a time, while the audio thread works
through the same jobs. The user sets it as **Render cores** in Settings > Audio > Advanced
([settings](../layout/settings-preferences.md#the-audio-tab)): saved as `renderCores` (0 Auto, n cores, default 0, Auto),
`synth::trackWorkersFor` (`RenderCores.h`) turns it into a worker count (Auto: every core but one, at most 4 cores; a number is any count up to the machine's cores, no fixed cap,
so 3 workers on an 8-core Mac; a two-core machine stays single-thread), and `EngineSettingsSource` applies it before
the first device start and again, at once, on every pick. The engine itself starts with none (tests and the plugin stay
single-thread); the bench's `PROFILE_WORKERS=<n>` turns them on.

- **The plan.** `synth::TrackRenderPlan` (`TrackRenderPlan.h`, built in `TrackRenderPlanBuild.cpp`) is JUCE's
  `AudioProcessorGraph` render sequence rebuilt over the same nodes: the same node order, the same `processBlock` (or
  bypassed) call per node under its callback lock, the same fan-in summing order (the first source JUCE would start
  from, then the rest in connection order), the same latency delays, and silence on a feedback cable. Only the buffers
  differ: an output channel a later node reads gets its own slot, everything else a scratch per job, so jobs on
  different threads never share memory they write. A plan that cannot render (double precision, a loop between jobs,
  over 1,024 jobs) is never installed and the graph renders as before.
- **The pool.** `synth::TrackJobRunner` is a fixed set of real-time threads started at device start, each joined to
  the device's `juce::AudioWorkgroup`. A pass is one counter bump plus a `notify_all`; each job is one atomic word
  (pass number and waits left), claimed with a compare-exchange, so a worker never locks, allocates or runs a job
  twice, and a late worker can never claim a job of the next pass. An idle worker polls the counter for
  `TrackJobRunner::kDefaultIdleSpinMicros` (20 µs, timed by the clock, so it means the same on every CPU), then
  counts itself a sleeper and sleeps on the counter (`std::atomic::wait`); a pass calls `notify_all` (the one
  system call on the path, a non-blocking futex/ulock wake, so `run-rtsan` pauses around exactly that call with
  `synth::RealtimePause`) only while a worker sleeps. A step's audio buffer is sized once when the plan is built and
  re-pointed per block, so a node of 32 or more channels does not allocate either. The workers arm
  `synth::RealtimeScope` for their share of every pass, exactly like the audio thread in `renderNextBlock`, so the
  `run-rtsan` job checks the worker path too (JUCE's per-node lock and the module render keep the same
  pause/re-arm split as the single-thread graph); the sleep itself sits outside the scope, where blocking is the
  point.
- **Swaps.** `synth::TrackWorkerRender` rebuilds the plan on the message thread when the graph broadcasts a topology
  change (after `graph.rebuild()`, so a new node is prepared first), on device start, and when the count changes. It
  nulls the live pointers, waits out the render that may hold them, then publishes the new ones; a block in between
  renders on the graph. The plan holds every node it renders, so a removed node is freed on the message thread.
  Every plan carries the topology serial it was built at, and the audio thread renders a block on it only while that
  serial is still current (see the rule below).
- **Live only.** The workers render only inside `audioDeviceIOCallbackWithContext` and only between device start and
  stop. A bounce (it stops the device callback first), a stem export and a hosted plugin block always render on the
  single-thread graph.
- **At rest they sleep.** A live block also renders on the single-thread graph while the project is at rest:
  `synth::TrackWorkerRestGate` (`TrackWorkerRestGate.h`, owned by `TrackWorkerRender`) says so once the transport is
  stopped, no MIDI arrives in the block and the output peak has stayed under 1e-5 (about -100 dBFS) for half a second.
  The workers then get no pass and stay in their kernel wait, instead of waking (and polling 20 µs) on every device
  block, which cost about ten points of Activity Monitor CPU on an idle Load test project. Play, a MIDI event or any
  sound puts the very next block back on the workers; the bits are the same either way, so a note from the on-screen
  keyboard that lands on a resting block only renders that one block on one core.
  `TrackWorkersSleepWhileTheProjectIsAtRest` (`Tests/Engine/TrackWorkerProjectTests.cpp`) counts the blocks the
  workers render (`AudioEngine::getTrackWorkerBlocksRendered`) stopped, playing and after a stop.
- **Determinism.** Workers must not change a bit of the output: `Tests/Engine/TrackJobRunnerTests.cpp` compares the
  plan with JUCE's render on a graph with fan-in, latency, MIDI, bypass and feedback, and
  `Tests/Engine/TrackWorkerProjectTests.cpp` compares the engine's output hash single against multi on saved
  projects, playing and idle, with varied block sizes and a loop wrap, and through a scripted run of graph edits
  (a module added and cabled, a cable taken away, a module spliced in, both deleted) with a plan swap after each;
  `TrackWorkersHearAGraphEditFromTheVeryNextBlock` renders the block right after each edit before the message loop
  runs, the case the serial rule exists for.
  `TrackWorkerPlanSwapsWhileTheAudioThreadRenders` repeats the edits and a pool change while a second thread renders
  without pause, the ThreadSanitizer check of the swap. A change to the plan keeps them green.

**Measurements** (`DISABLED_TrackWorkerRealDeviceProfile` in `TrackWorkerProjectTests.cpp`: the Load test project
playing on the MacBook Pro's speakers, output muted, 4 s per row, 3 workers, an M-series laptop that was also
building; callback time is the whole engine callback):

| block | single core | workers, sleep at once | poll 20 µs | poll 50 µs | poll 200 µs |
|---|---|---|---|---|---|
| 64 (1.3 ms) | 154 µs mean, 206 p99, 15 % CPU | 61 / 81, 22 % | 62 / 82, 26 % | 62 / 81, 32 % | 68 / 98, 66 % |
| 128 (2.7 ms) | 284 / 460, 15 % | 130 / 184, 23 % | 114 / 163, 22 % | 129 / 196, 28 % | 132 / 167, 45 % |
| 512 (10.7 ms) | 1890 / 2107, 21 % | 679 / 852, 28 % | 681 / 885, 29 % | 675 / 825, 29 % | 683 / 838, 33 % |

No callback over 80 % of its budget and no device xrun in any row. The workers cut the callback 2.2 to 2.8 times;
polling longer buys no callback time and only burns CPU (a worker that polls through the gap between blocks costs a
whole core), so the idle poll is 20 µs, enough to catch the back-to-back passes of a sliced callback. Process CPU
goes up with the workers, not down: the gain is headroom before a block misses its deadline, never a lower Activity
Monitor percentage. The synthetic counterpart, `DISABLED_TrackWorkerWakeProfile`
(`Tests/Engine/TrackWorkerWakeProfileTests.cpp`: an engine-shaped pass at the device's own period on a real-time
thread, no workgroup), shows the first worker joining a pass 8 to 13 µs after it starts when it slept, 3 to 5 µs
when it polled.

**A stale plan never renders (why Auto is the default).** JUCE rebuilds its own render sequence synchronously inside
every `addNode`/`removeConnection` (and asynchronously for an async edit), while the plan is rebuilt on the graph's
change broadcast, one message-loop turn later. Rendering the old plan in that window would play the old topology: a
pulled cable still sounding for a block or two, a take losing its first block when Record inserts its tap node. So
`TrackWorkerRender` counts every JUCE rebuild in the call that makes it: JUCE re-parents each graph I/O node on every
rebuild (`AudioGraphIOProcessor::setParentGraph`, which calls `updateHostDisplay()`), and the render listens to the
graph's I/O nodes' `audioProcessorChanged`, which bumps an atomic topology serial before JUCE hands its new sequence
to the audio thread. A block whose plan serial differs from the current one renders on the single-thread graph, one
atomic load per block, until the rebuilt plan (built after `graph.rebuild()`, stamped with the serial read then) is
published; a rebuild with no broadcast (`graph.rebuild()` alone) schedules the plan's own rebuild. A graph with no I/O
node keeps its plan off, since its edits could not be seen. With this rule the full suite passes with Auto as the
default, so the app defaults to Auto. If a JUCE update stops re-parenting I/O nodes on rebuild,
`TrackWorkersHearAGraphEditFromTheVeryNextBlock` fails.

### Non-finite sample scrub

A non-finite sample (NaN/Inf) must never reach the device or the host. `AudioEngine::renderNextBlock` scrubs one to `0.0f` in place as its very last step (FRO161), scoped to `mainProcessorGraph.getTotalNumOutputChannels()`. It is deliberately NOT in `MasterModule`: Master is spliced in only once a channel exists (it is absent from the default patch entirely) and is not last on the signal path even when present (the Rec Tap, and the metronome's post-graph click, both sit after it). On the canvas Master, Rec Tap and Audio Output form the derived-position output dock ([layout.md](../layout/layout.md#output-dock); Audio Output can never be deleted, nor Master while a channel exists, `synth::outputDockDeleteRefusal`); `renderNextBlock` is the one place both host modes actually funnel through. The test is a branchless IEEE-754 bit test, not `std::isfinite` (fast-math-proof, though this repo does not build with it today); `-0.0` and every denormal are finite and pass through untouched.

### Cable probe

`synth::CableProbe` (`CableProbe.h`) holds what one cable carries for its [live scope](../layout/cables.md#cable-scope). The engine owns the one probe; `AudioEngine::watchCable(CableTap)` (node, first raw output channel, channel count and stride, slow or not) aims it and `unwatchCable()` lets go.

- **The tap is in `ModuleBase::processBlock`**, on every way out of it (bypass, mute, frozen, asleep), so it reads the finished output of the module the cable leaves, on the single-thread graph and on the track workers alike. An unprobed module pays one atomic load a block.
- **One writer, no lock.** The armed module is named by its instance serial in one atomic. Aiming elsewhere stores 0, waits out the running passes (`drainAudioCallbacks`), and only then clears the ring and sets the plain fields. The audio thread never waits, locks or allocates.
- **Nothing dangles.** The probe holds no pointer into the graph, and it is declared before the graph, so the address a module keeps outlives the module. `watchCable` looks the node up on every UI tick: a deleted node is let go, and a processor an undo put under the same id is aimed at again.
- **A watched module stays awake**: each `watchCable` marks the module's own `VisualBuffer` watched, as its card's scope does ([oscillator sleep](#oscillator-sleep)).
- A slow tap keeps, for each stretch of 2 s / 1,024, the sample furthest from zero, so a short trigger is never skipped.

### Shutdown and onBeforeShutdown

`AudioEngine::shutdown()` always fires `onBeforeShutdown` as its very first statement, before `mainProcessorGraph.clear()` frees any node's `AudioProcessorParameters`. Any UI owner holding live parameter attachments into the graph (e.g. `GraphEditor`'s `ModuleComponents`) must wire this hook to detach them, or a caller that invokes `shutdown()` directly, not only through that owner's own destructor, hits a heap-use-after-free (FRO87). `MainComponent` wires and clears it unconditionally in both Standalone and Hosted mode; `AudioEngine.h`'s doc comment on the member itself repeats the contract.

### Measuring render cost

`Tests/App/ModuleCpuProfileTests.cpp` is a disabled bench: `DISABLED_ModuleCpuProfile` opens a temporary copy of the
[Load test project](../layout/rendering.md#the-load-test-project) (never the bundle itself, and without its autosave
sidecars), plays it through `audioDeviceIOCallbackWithContext` on the shared `FakeAudioIODevice` (48 kHz, 512-sample
blocks) and prints the mean / median / p99 block time plus an FNV-1a hash of every output sample. The hash is the
bit-identity check for a CPU change: same hash, same sound.

```
./Tests --gtest_also_run_disabled_tests --gtest_filter='*ModuleCpuProfile*:*GraphNodeOverhead*'
PROFILE_SPIN=14 ./Tests --gtest_also_run_disabled_tests --gtest_filter='*DISABLED_ModuleCpuProfile*'  # then: sample $(pgrep -n Tests) 10
```

`PROFILE_BLOCKS` (default 2000) sets the timed length, `PROFILE_PROJECT` another bundle, and `PROFILE_SPIN=<s>` keeps
rendering afterwards so `sample` can split the time per `processModuleBlock`. `PROFILE_IDLE=1` leaves the transport
stopped (the cost of an open project nobody is playing) and `PROFILE_NO_SHORTCUTS=1` renders the reference paths of the
[render shortcuts](#render-shortcuts) so the two hashes can be compared. `PROFILE_WORKERS=<n>` renders on that many
[track workers](#multi-core-render-track-workers) (same hash expected). After the timed pass the bench prints one
`[cut]` line (strip job count, nodes per strip job min/median/max, Shared and Post sizes, acyclic) and one `[cut-job]`
line per [track cut](#track-cut) job with its node count by module type name.
`DISABLED_GraphNodeOverheadProfile` times `juce::AudioProcessorGraph` chains of do-nothing processors and of
Attenuverters.

What it found on the Load test project (264 nodes; an A/B of the two binaries run interleaved while other builds shared
the machine, so the ratios hold but an idle machine shows lower absolute times; per-module rows are `sample`
percentages times the mean block):

| | before | after |
|---|---|---|
| mean block | 930 µs (8.7 % of the 10.7 ms budget) | 560 µs (5.3 %) |
| p99 block | 1115 µs | 740 µs |
| ADSR (20) | 237 µs | 150 µs |
| Filter (11) | 204 µs | 159 µs |
| Oscillator (20) | 185 µs | 112 µs |
| VCA (20) | 128 µs | 41 µs |
| Track In / timeline MIDI source (20) | 56 µs | 12 µs |
| Attenuverter (39, one per modulation) | 40 µs | 11 µs |
| Channel Strip, LFO, EQ, Compressor, Gate | < 25 µs each | unchanged |

- **The graph itself is cheap**: about 0.03 µs per node per block. What scales with the node count is per-sample work
  inside modules, so that is where the fixes went (see [`Source/Modules/CLAUDE.md`](../../Source/Modules/CLAUDE.md)).
- **The scope feed was the largest single per-node term**: `VisualBuffer::pushSample` per sample (a seq_cst
  load/store pair and a modulo) cost ~2.5 µs per module per block — a timeline MIDI source did nothing else. Modules now
  push a block at a time ([module-base.md](module-base.md#visualbuffer)).
- **Unchanged ladder coefficients** are no longer re-set per sample ([Filter](../modules/modules.md#filter-module));
  the **Oscillator**'s mono path no longer allocates six buffers per block or recomputes its unison detune ratios per
  sample; a steady **Attenuverter** is one vector multiply.
- Left as they are: the ADSR curve's per-sample `pow` (exact output depends on it), a modulated cutoff's per-sample
  `exp`, and the graph's per-node clears of unconnected declared channels (JUCE-side, ~5 %). Skipping silent modules
  would save little here — every track plays — and the cheap FX already total under 4 %.

`PROFILE_PACED=1` sleeps until each block's real-time deadline instead of rendering back to back, like a device does
(the hash differs, since the time-based parts of the song see real time). On the Load test project a paced block costs
about 10 to 20 % more than a back-to-back one (idle 524 µs against 444 µs, playing 781 µs against 724 µs), so a cold
cache or a slower clock between callbacks explains only a small part of the gap to the real audio thread below.

#### The bench against Activity Monitor

The bench times only the audio graph. What a user sees in Activity Monitor is the whole app, measured by
[`Tools/ui-verify/idle_cpu.py --table`](../../Tools/ui-verify/README.md#idle-cpu) on the Release app (empty app, a new
project, the Load test project; Animations On and Off; the device's own buffer, 512 and 128; idle and playing), with
each figure split into the audio device thread, the main (message) thread and all others. On an M-series MacBook Pro
(built-in speakers, 44.1 kHz, shared with other work, so a few points of noise):

| Load test project, 512 buffer | Activity Monitor | audio thread | main thread | other threads | bench explains |
|---|---|---|---|---|---|
| idle | 22 to 34 % | 10 to 11 % | 7 to 15 % | 6 to 15 % | 5.1 % (15 to 23 %) |
| playing, before the paint fix | 105 to 118 % | 16 % | 82 to 99 % | 5 to 12 % | 6.6 % (6 %) |
| playing, after it | 78 to 112 % | 16 % | 57 to 85 % | 5 to 15 % | 6.8 % (6 to 9 %) |

- **The audio thread is not where the number comes from.** It costs 10 to 16 % of a core against the bench's 5 to 7 %,
  and `sample` shows nearly all of it inside the graph's module work; the engine's own per-callback work (transport,
  automation, meters, metronome, feedback guard) does not show up. At a 128 buffer the audio thread measures lower
  (about 9 % playing) and the total barely changes.
- **Playing, the main thread is saturated**: about one full core, almost all painting (cards repainted through the
  zoom-frozen cache every frame while meters, scopes and the playhead move). One quarter of it was each card working out
  where its drawn jacks sit, once per jack and once per knob ring; a card's paint now opens one
  [jack-layout pass](../layout/rendering.md), which cut that to about 1 % of the main thread's samples with identical
  pixels. Because the main thread was saturated, much of the freed time goes into painting more frames: with Animations On
  the playing figure fell from 96 to 114 % to 78 to 87 %, with them Off it did not move (108 to 113 %). It drops for
  good only once less is repainted per frame.
- **Idle with Animations On** spends a few points on the message thread for animation timers; an empty app is 12 to
  24 % with Animations On and 3 to 6 % with them Off.
- Test mode under-reports idle CPU by about half (the `gap` column), so a test-mode number is never the user's number.
