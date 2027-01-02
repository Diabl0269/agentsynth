#include "HostedPluginModule.h"
#include "HostedParameterId.h"
#include "HostedPluginNotes.h"
#include "Modules/Snapshots/HostedSnapshots.h"
#include <algorithm>

namespace synth {

namespace {
/** A retired instance is freed once the audio thread has started this many later blocks. It
 *  re-reads activeInstance_ at the top of every block and never caches it, so one completed block
 *  after the swap already proves it let go; two is the cheap margin. */
constexpr std::uint64_t kBlocksBeforeReap = 2;

/** How long after a retire the message thread comes back to try the reap again. Long enough for the
 *  audio thread to have started kBlocksBeforeReap blocks at any sane rate and block size. */
constexpr int kReapRetryDelayMs = 250;
} // namespace

HostedPluginModule::HostedPluginModule()
    : ModuleBase("Hosted Plugin", kMaxPluginInputChannels + kMaxModSlots, kMaxPluginOutputChannels,
                 synth::WithSnapshots{.splitStereo = true})
    , notes_(std::make_unique<HostedPluginNotes>()) {
    // The inputs above the 16 audio channels are the modulation slots (see bindModSlot); they are never jacks.
    for (int k = 0; k < kMaxModSlots; ++k) {
        modSlotParamIndex_[(size_t)k].store(-1, std::memory_order_relaxed);
        modSlotBase_[(size_t)k].store(-1.0f, std::memory_order_relaxed);
    }
    // 16 audio in (+ the mod slots) / 64 out, for the node's whole lifetime, whatever plugin (if any) it ends up
    // hosting. See the class comment: JUCE fixes the bus layout here and renegotiating it would drop every connection
    // the node has.
    addMuteParameter();
    // StereoAudio::Declared: the "dualIO" parameter exists (default ON = separate Left/Right jacks, what every
    // project saved before the toggle loads as) but only does anything once the published instance has exactly 2
    // inputs / 2 outputs; see getVisibleOutputPortCount(). The plugin's own parameters live on the inner
    // instance, so this one never shifts their indices.
    owedMidi_.ensureSize(kRestartMidiBytes + HostedPluginNotes::kMaxNoteOffBytes);
    addHostedSnapshots();
}

HostedPluginModule::~HostedPluginModule() {
    // Stop listening BEFORE anything else: a queued latency update delivered into a half-destroyed
    // module would be a use-after-free of everything below it.
    detachInstanceListener();

    // The node is off the graph by now, so nothing can be mid-processBlock. Drop the audio-visible
    // pointer first anyway, then free on this (message) thread.
    activeInstance_.store(nullptr, std::memory_order_release);

    // The "instance gone" edge, fired while the instance is still ALIVE — same ordering guarantee as
    // retireActiveInstance(). A node delete destroys this module before anything prunes the editor
    // window that owns an editor built on our instance, so the window has to be given the chance to
    // drop that editor synchronously, here, before the lines below free what it was built on.
    fireInstanceEdge(/*live*/ false);
    hostedSnapshots()->unbind();

    if (ownedInstance_ != nullptr)
        ownedInstance_->releaseResources();
    ownedInstance_.reset();
    retired_.clear();
}

// The shown name: the plugin's name, with " <n>" for the second and later hosted modules of the same plugin
// (instanceOrdinal_, assigned by AudioEngine::updateModuleNames); "Hosted Plugin" while bare. Deliberately NOT
// getName(): that is the type key several callers branch on, so only the title layer (synth::moduleTitle)
// reads this. Nothing is persisted for it -- the plugin identity is, and the ordinal is recomputed from the graph.
juce::String HostedPluginModule::getDefaultTitle() const {
    if (identity_.name.isEmpty())
        return getName();
    return instanceOrdinal_ > 1 ? identity_.name + " " + juce::String(instanceOrdinal_) : identity_.name;
}

//==============================================================================
// Loading (message thread only)
//==============================================================================

void HostedPluginModule::loadPlugin(const juce::PluginDescription& description, HostedPluginBackend& backend) {
    // Nothing but a state restore may carry a blob into a load: the blob belongs to the plugin it was
    // saved from, and applying it to a DIFFERENT plugin hands third-party code someone else's bytes.
    pendingBlob_.reset();
    setCardLayoutOverride({}); // like the blob, a card layout belongs to the plugin it was made for
    modSlotsFromVar({});       // and so do the parameters its cables modulate
    clearSnapshots();
    savedOutputs_ = juce::var(); // and so does the choice of which outputs show: a fresh load shows the main bus only
    outputsRestored_ = false;
    outputsFolded_ = false;
    suspendedForSleep_ = false;

    identity_ = PluginIdentity::fromDescription(description);
    statusMessage_.clear();
    setSwitchedOffAfterCrash(false);
    loading_ = true;

    const int generation = ++loadGeneration_;
    juce::WeakReference<HostedPluginModule> self(this);

    backend.createInstanceAsync(
        description, currentSampleRate_, currentBlockSize_,
        [self, generation](std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error) mutable {
            auto* module = self.get();
            if (module == nullptr)
                return; // the module outlived by nothing — nothing to publish into
            if (module->loadGeneration_ != generation)
                return; // superseded by a later load

            module->loading_ = false;

            if (instance == nullptr) {
                module->statusMessage_ = error.isNotEmpty() ? error : juce::String("Plugin failed to load.");
            } else {
                module->publishInstance(std::move(instance));
            }

            if (!module->hasInstance())
                module->fireLoadFailedEdge();

            // Fires last, whatever branch above ran — see onLoadCompleted's own comment for
            // why hasInstance() (not `instance != nullptr`) is the right read here: publishInstance()
            // itself can silently refuse an over-max instance without ever publishing one.
            if (module->onLoadCompleted)
                module->onLoadCompleted(module->hasInstance());
        });
}

void HostedPluginModule::loadPlugin(const PluginIdentity& identity, HostedPluginBackend& backend) {
    pendingBlob_.reset(); // see the description overload
    setCardLayoutOverride({});
    modSlotsFromVar({});
    clearSnapshots();
    savedOutputs_ = juce::var();
    outputsRestored_ = false;
    outputsFolded_ = false;
    suspendedForSleep_ = false;
    startIdentityLoad(identity, backend);
}

void HostedPluginModule::startIdentityLoad(const PluginIdentity& identity, HostedPluginBackend& backend) {
    identity_ = identity;
    statusMessage_.clear();
    // isSwitchedOffAfterCrash(): set when the load starts, cleared by a publish, by any other load and by unload.
    // Checked now, while the load that carries the skip is still running: the skip ends with that load.
    setSwitchedOffAfterCrash(backend.isSkippedForNextLoad(identity));
    loading_ = true;

    const int generation = ++loadGeneration_;
    juce::WeakReference<HostedPluginModule> self(this);

    backend.createInstanceAsync(
        identity, currentSampleRate_, currentBlockSize_,
        [self, generation](std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error) mutable {
            auto* module = self.get();
            if (module == nullptr)
                return;
            if (module->loadGeneration_ != generation)
                return;

            module->loading_ = false;

            if (instance == nullptr) {
                // The identity is deliberately KEPT: a placeholder that still
                // names its plugin is a valid state.
                module->statusMessage_ = error.isNotEmpty() ? error : juce::String("Plugin failed to load.");
            } else {
                module->publishInstance(std::move(instance));
            }
            if (module->hasInstance())
                module->setSwitchedOffAfterCrash(false);

            if (!module->hasInstance())
                module->fireLoadFailedEdge();

            // See the description-overload's own comment on this same line.
            if (module->onLoadCompleted)
                module->onLoadCompleted(module->hasInstance());
        });
}

// Reloads identity_ through startIdentityLoad, so the saved plugin state, the card layout override and the mod slots
// are kept. Ends that plugin's skip first, so an explicit turn-on is never blocked by one still set. A no-op while an
// instance is live or a load is in flight. Not an undo step: it restores what the project already holds.
void HostedPluginModule::turnBackOn(HostedPluginBackend& backend) {
    if (!identity_.isValid() || hasInstance() || loading_)
        return;
    backend.clearSkipFor(identity_);
    startIdentityLoad(identity_, backend);
}

void HostedPluginModule::unloadPlugin() {
    unloadKeepingSnapshots();
    clearSnapshots();
}

void HostedPluginModule::unloadKeepingSnapshots() {
    ++loadGeneration_; // cancel anything in flight
    loading_ = false;
    suspendedForSleep_ = false;
    retireActiveInstance();
    identity_ = {};
    pendingBlob_.reset();
    setCardLayoutOverride({});
    modSlotsFromVar({});
    savedOutputs_ = juce::var();
    outputsRestored_ = false;
    statusMessage_.clear();
    setSwitchedOffAfterCrash(false);
    // Notified, unlike the publish edge — an unload takes the node's latency N -> 0 and the
    // graph is still compensating the parallel paths for a plugin that is no longer there.
    setLatencyAndNotify(0);
}

//==============================================================================
// Latency
//==============================================================================

void HostedPluginModule::setLatencyAndNotify(int newLatency) {
    if (newLatency == getLatencySamples())
        return; // nothing moved: an owner must not rebuild its graph for this

    setLatencySamples(newLatency);

    if (onLatencyChanged)
        onLatencyChanged();
}

void HostedPluginModule::handleInstanceLatencyChanged() {
    // Message thread (juce::AsyncUpdater), possibly several coalesced changes later.
    //
    // The guard against a RETIRED instance's in-flight callback is this: never trust the value the
    // notification carried, re-read the live instance. detachInstanceListener() already dropped any
    // queued update at retirement, so the only survivor is one that crossed from the plugin's own
    // thread in the instant before that — and re-reading answers it correctly either way. With no
    // instance at all (an unload), unloadPlugin() has already published the 0 and there is nothing
    // here to say.
    auto* instance = activeInstance_.load(std::memory_order_acquire);
    if (instance == nullptr)
        return;

    setLatencyAndNotify(instance->getLatencySamples());
}

void HostedPluginModule::detachInstanceListener() {
    if (ownedInstance_ != nullptr)
        ownedInstance_->removeListener(&instanceListener_);
    instanceListener_.cancelQueuedUpdate();
}

void HostedPluginModule::prepareInstance(juce::AudioPluginInstance& instance) const {
    // NOT setPlayConfigDetails(): it ends with disableNonMainBuses(), which would switch off every aux output bus the
    // publish step just enabled.
    instance.setRateAndBufferSizeDetails(currentSampleRate_, currentBlockSize_);
    instance.prepareToPlay(currentSampleRate_, currentBlockSize_);
}

void HostedPluginModule::negotiateStereoMainBuses(juce::AudioPluginInstance& instance) {
    const auto layout = instance.getBusesLayout();
    const auto stereo = juce::AudioChannelSet::stereo();

    // Only a main bus that is mono (or, for the output, absent/disabled) is widened to stereo. 2 is already
    // stereo; 3+ is a wider plugin whose raw jacks stay as they are. An INPUT that is disabled (an instrument)
    // stays off. Aux buses (index 1+) are carried through untouched, so a sidechain is never enabled here.
    auto widen = [&stereo](juce::Array<juce::AudioChannelSet>& buses, bool isInput) {
        if (buses.isEmpty())
            return false;
        auto& main = buses.getReference(0);
        const int n = main.size();
        if (n >= 2 || (isInput && n == 0))
            return false;
        main = stereo;
        return true;
    };

    auto candidate = layout;
    const bool widenedIn = widen(candidate.inputBuses, /*isInput*/ true);
    const bool widenedOut = widen(candidate.outputBuses, /*isInput*/ false);
    if (!widenedIn && !widenedOut)
        return;

    if (instance.checkBusesLayoutSupported(candidate)) {
        instance.setBusesLayout(candidate);
        return;
    }
    if (widenedIn && widenedOut) { // mono-in / stereo-out is the common shape when stereo-in is refused
        candidate = layout;
        widen(candidate.outputBuses, /*isInput*/ false);
        if (instance.checkBusesLayoutSupported(candidate))
            instance.setBusesLayout(candidate);
    }
}

void HostedPluginModule::publishInstance(std::unique_ptr<juce::AudioPluginInstance> instance) {
    if (instance == nullptr)
        return;

    negotiateStereoMainBuses(*instance);
    enableOutputBuses(*instance);

    // Take whatever bus layout the instance reports as its default — we ask it what it is rather
    // than imposing one, because a plugin's preferred layout is the one it is guaranteed to render
    // correctly. A future feature could expose layout choice to the user.
    const int instanceInputs = instance->getTotalNumInputChannels();
    const int instanceOutputs = instance->getTotalNumOutputChannels();

    if (instanceInputs > kMaxPluginInputChannels || instanceOutputs > kMaxPluginOutputChannels) {
        // Refused, not truncated. Truncating a surround plugin would silently drop channels with nothing to
        // tell the user; this leaves the module passing audio through and says why.
        statusMessage_ = identity_.name + " needs " + juce::String(instanceInputs) + " in / " +
                         juce::String(instanceOutputs) + " out channels; a Hosted Plugin module carries at most " +
                         juce::String(kMaxPluginInputChannels) + " in / " + juce::String(kMaxPluginOutputChannels) +
                         " out.";
        instance.reset(); // message thread — never the audio thread
        return;
    }

    prepareInstance(*instance);
    registerParameterContextMenu(*instance);

    // The plugin's own state, if we are restoring a patch. Applied BEFORE publication so the audio
    // thread never renders one block of the plugin's factory default.
    if (pendingBlob_.getSize() > 0)
        instance->setStateInformation(pendingBlob_.getData(), static_cast<int>(pendingBlob_.getSize()));

    if (identity_.name.isEmpty())
        identity_ = PluginIdentity::fromDescription(instance->getPluginDescription());

    retireActiveInstance();

    // After the retire (the audio thread can no longer reach the old instance) and before the publish below.
    resolveModSlots(*instance);
    hostedSnapshots()->bind(*instance);

    auto* raw = instance.get();
    ownedInstance_ = std::move(instance);

    buildOutputBuses(*raw);
    visibleInputs_.store(instanceInputs, std::memory_order_relaxed);
    visibleOutputs_.store(instanceOutputs, std::memory_order_relaxed);
    // Plain, NOT setLatencyAndNotify: onInstancePublished below already tells the owner to rebuild,
    // and a publish that happens to keep the latency the same still needs that reconcile.
    setLatencySamples(raw->getLatencySamples());

    // Start listening BEFORE the instance goes live, so a plugin that moves its latency in
    // the very next instant cannot slip through the gap. A callback that lands before the store
    // below is harmless — it only ever triggers the AsyncUpdater, and the message-thread handler
    // re-reads whatever is live by the time it runs.
    instanceListener_.cancelQueuedUpdate();
    raw->addListener(&instanceListener_);

    // Release: everything above (prepareToPlay, the state blob, the port counts) must be visible to
    // the audio thread's acquire-load before it can see the pointer.
    activeInstance_.store(raw, std::memory_order_release);
    instanceParametersStale_.store(true, std::memory_order_relaxed);
    modKnobReconcilePending_ = true;

    statusMessage_.clear();

    // The "new instance live" edge. Fires AFTER the instance is fully published, so a
    // listener's getActiveInstanceForEditor() call sees it immediately.
    fireInstanceEdge(/*live*/ true);

    // The completed-load edge, fired last and separately from the one above — the editor
    // window's observer and the owner's are different objects with different jobs. Synchronous on
    // purpose: publishInstance always runs from the backend's own posted callback, i.e. at
    // message-loop top level with this module fully consistent, so an owner that reconciles its
    // timeline and rebuilds the graph from here cannot re-enter anything mid-flight. (The rebuild
    // does not re-prepare an already-prepared node, so it cannot re-enter prepareToPlay either.)
    if (onInstancePublished)
        onInstancePublished();
}

// Routes a VST3 instance's parameter context menu to buildParameterContextMenu() through
// juce::VST3PluginFormat::setHostContextMenuExtension (cmake/patches/juce-vst3-context-menu.patch,
// docs/development/juce-patches.md). Any other format, and a build without VST3 hosting, ignores it. The
// callback lives inside the plugin's host context and holds the module weakly, so a menu that outlives the
// module finds nothing to call.
void HostedPluginModule::registerParameterContextMenu([[maybe_unused]] juce::AudioPluginInstance& instance) {
#if JUCE_PLUGINHOST_VST3 && (JUCE_MAC || JUCE_WINDOWS || JUCE_LINUX || JUCE_BSD)
    juce::VST3PluginFormat::setHostContextMenuExtension(
        instance, [weak = juce::WeakReference<HostedPluginModule>(this)](juce::uint32 paramId, juce::PopupMenu& menu) {
            if (auto* module = weak.get())
                module->buildParameterContextMenu(juce::String(paramId), menu);
        });
#endif
}

void HostedPluginModule::buildParameterContextMenu(const juce::String& paramId, juce::PopupMenu& menu) {
    if (onParameterContextMenu)
        onParameterContextMenu(paramId, menu);
}

void HostedPluginModule::retireActiveInstance() {
    // Stop listening to the instance on its way out, and drop anything it had already
    // queued. Done first, so nothing can arrive from an instance we are in the middle of retiring.
    detachInstanceListener();

    activeInstance_.store(nullptr, std::memory_order_release);
    instanceParametersStale_.store(true, std::memory_order_relaxed);

    // The "instance gone" edge — fired here, BEFORE the retired instance is moved into
    // retired_/reapRetired() below, which may free it SYNCHRONOUSLY if the module isn't currently
    // prepared (reapRetired()'s idle path). A listener (HostedPluginEditorWindow) holding an editor
    // built from getActiveInstanceForEditor() reacts to this synchronously and drops that editor
    // before returning control here — so by the time reapRetired() can free the instance, nothing
    // still references it. Called from both a standalone unloadPlugin() (nothing follows: the
    // listener's deferred "is it still gone?" recheck later closes the window) and from inside
    // publishInstance() when swapping in a replacement (publishInstance() fires onInstanceChanged
    // again, synchronously, once the new instance is live — before that deferred recheck ever
    // runs — so a swap rebuilds rather than closes).
    fireInstanceEdge(/*live*/ false);

    // After the edge, so an editor or card that is being torn down can still end a gesture on a bound parameter.
    if (ownedInstance_ != nullptr && onInstanceGoing)
        onInstanceGoing();
    hostedSnapshots()->unbind();

    if (ownedInstance_ != nullptr)
        retired_.push_back({std::move(ownedInstance_), blockCounter_.load(std::memory_order_acquire)});

    outputBuses_.clear();
    mainOutputChannels_.store(1, std::memory_order_relaxed);
    visibleInputs_.store(1, std::memory_order_relaxed);
    visibleOutputs_.store(1, std::memory_order_relaxed);

    reapRetired();
    scheduleReapRetry();
}

// The single place both edges of hasInstance() are announced, so onInstanceChanged and the observers can
// never disagree about ordering. The gone edge (the destructor's included) is ALWAYS fired while the
// instance is still alive and before reapRetired() can free it: an observer holding parameter listeners
// (the module card's HostedParameterAttachments) unbinds synchronously from here, and a poll could not
// win that race. Observers run after the editor window's slot; neither depends on the other. An
// observer may add or remove itself from inside the call.
void HostedPluginModule::fireInstanceEdge(bool live) {
    if (onInstanceChanged)
        onInstanceChanged();

    instanceObservers_.call([live](InstanceObserver& observer) {
        if (live)
            observer.hostedInstanceLive();
        else
            observer.hostedInstanceGone();
    });
}

// Announced for an outright failure and for a refused over-max instance alike: either way the card has
// no instance to show and getStatusMessage() holds the reason. Kept apart from onLoadCompleted, which
// the track-creation flow owns.
void HostedPluginModule::fireLoadFailedEdge() {
    instanceObservers_.call([](InstanceObserver& observer) { observer.hostedLoadFailed(); });
}

void HostedPluginModule::scheduleReapRetry() {
    // The instance retired a moment ago can never be reapable yet — the audio thread has not started
    // kBlocksBeforeReap blocks since. Without this, nothing would free it until the NEXT
    // load/unload/release, so a single swap leaves a whole plugin instance resident indefinitely.
    if (retired_.empty() || !prepared_)
        return;

    juce::WeakReference<HostedPluginModule> self(this);
    juce::Timer::callAfterDelay(kReapRetryDelayMs, [self]() mutable {
        if (auto* module = self.get())
            module->reapRetired();
    });
}

void HostedPluginModule::reapRetired() {
    if (retired_.empty())
        return;

    const std::uint64_t now = blockCounter_.load(std::memory_order_acquire);
    // Not rendering at all (never prepared, or released): nothing can be inside a processBlock, so
    // there is nothing to wait for. Otherwise wait for the audio thread to visibly move on.
    const bool idle = !prepared_;

    auto reapable = [&](const RetiredInstance& entry) {
        return idle || now >= entry.retiredAtBlock + kBlocksBeforeReap;
    };

    for (auto& entry : retired_)
        if (reapable(entry) && entry.instance != nullptr)
            entry.instance->releaseResources();

    // Destruction happens here, on the message thread — the audio thread never frees an instance.
    retired_.erase(std::remove_if(retired_.begin(), retired_.end(), reapable), retired_.end());
}

//==============================================================================
// AudioProcessor
//==============================================================================

void HostedPluginModule::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentSampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    currentBlockSize_ = samplesPerBlock > 0 ? samplesPerBlock : 512;
    prepared_ = true;
    prepareSnapshots(currentSampleRate_);

    // A live instance follows the host's stream format. The graph prepares its nodes with the audio
    // callback stopped, so re-preparing in place is safe and keeps the published pointer valid.
    if (auto* instance = activeInstance_.load(std::memory_order_acquire)) {
        prepareInstance(*instance);
        // A plugin may keep its voices through a prepare, and a source that forgot its notes owes it no note-off.
        restartMidi_.ensureSize(kRestartMidiBytes + HostedPluginNotes::kMaxNoteOffBytes);
        voiceResetPending_.store(true, std::memory_order_relaxed);
        // Plain, NOT setLatencyAndNotify — and that is load-bearing, not an oversight.
        // juce::AudioProcessorGraph prepares its nodes from INSIDE its own render-sequence rebuild
        // and reads every node's latency immediately afterwards, so the new value is already picked
        // up; asking the owner to rebuild from here would re-enter a rebuild that is in progress.
        setLatencySamples(instance->getLatencySamples());
    }
}

void HostedPluginModule::releaseResources() {
    prepared_ = false;

    if (auto* instance = activeInstance_.load(std::memory_order_acquire))
        instance->releaseResources();

    reapRetired();
}

bool HostedPluginModule::midiFitsAfterVoiceReset(const juce::MidiBuffer& midiMessages) const noexcept {
    // Sixteen channels of two controllers, each a 3-byte message under a 6-byte event header.
    constexpr int kResetBytes = 16 * 2 * (3 + 6);
    return midiMessages.data.size() + kResetBytes <= kRestartMidiBytes;
}

// The first block after a re-prepare. The reset must come before this block's own notes or it would cut the ones a
// source has just resumed, and a MidiBuffer only appends at equal positions, so the block's events are copied in after
// it, into storage sized on the message thread. VST3 only passes a controller the plugin maps, so this backs up the
// sources' own per-note note-offs rather than replacing them.
void HostedPluginModule::processWithVoiceReset(juce::AudioPluginInstance& instance, juce::AudioBuffer<float>& view,
                                               juce::MidiBuffer& midiMessages) {
    voiceResetPending_.store(false, std::memory_order_relaxed);
    restartMidi_.clear();
    for (int channel = 1; channel <= 16; ++channel) {
        restartMidi_.addEvent(juce::MidiMessage::allSoundOff(channel), 0);
        restartMidi_.addEvent(juce::MidiMessage::allNotesOff(channel), 0);
    }
    notes_->takeNoteOffs(restartMidi_);
    restartMidi_.addEvents(midiMessages, 0, -1, 0);
    instance.processBlock(view, restartMidi_);

    // The plugin's own output replaces the input, as it does on every other block. A swap never allocates, and the
    // next prepare, the only thing that can ask for another reset, sizes restartMidi_ again.
    midiMessages.swapWith(restartMidi_);
}

// The first block after a mute or bypass in which a held note ended: its note-off goes first, so a new note at the same
// pitch in this block still sounds. The result is copied back rather than swapped, because this can happen any number
// of times without a prepare to size owedMidi_ again.
void HostedPluginModule::processWithOwedNoteOffs(juce::AudioPluginInstance& instance, juce::AudioBuffer<float>& view,
                                                 juce::MidiBuffer& midiMessages) {
    owedMidi_.clear();
    notes_->takeNoteOffs(owedMidi_);
    owedMidi_.addEvents(midiMessages, 0, -1, 0);
    instance.processBlock(view, owedMidi_);
    midiMessages.clear();
    midiMessages.addEvents(owedMidi_, 0, -1, 0);
}

void HostedPluginModule::processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    // Every exit path bumps the counter, including the ones below this guard would skip — see
    // kBlocksBeforeReap. Done first so an early return cannot forget it.
    struct BlockTick {
        std::atomic<std::uint64_t>& counter;
        ~BlockTick() { counter.fetch_add(1, std::memory_order_release); }
    } tick{blockCounter_};

    if (numSamples <= 0 || numChannels <= 0)
        return;

    auto* instance = activeInstance_.load(std::memory_order_acquire);
    if (instance != notesInstance_) {
        notes_->reset();
        notesInstance_ = instance;
    }

    if (instance != nullptr)
        playHostedSnapshots(*instance, numSamples);

    if (isMuted()) {
        notes_->skipped(midiMessages);
        clearOutputs(buffer);
        return;
    }

    // Bypass and "still loading / not installed" are the same path: hand the audio straight back.
    // The module's inputs and outputs are the same 16 channels of the same buffer, so a dry
    // pass-through is literally nothing — and per the bypass/mute contract we must not touch them.
    if (instance == nullptr || isBypassed()) {
        notes_->skipped(midiMessages);
        return;
    }

    const int instanceInputs = instance->getTotalNumInputChannels();
    const int instanceOutputs = instance->getTotalNumOutputChannels();
    const int instanceChannels = std::max(instanceInputs, instanceOutputs);

    // Cannot happen on the graph (the node always has 64 channels and publish refuses
    // anything wider), but a bare unit-test render could hand us a narrower buffer. Passing through
    // beats scribbling past the end of it.
    if (instanceChannels > numChannels)
        return;

    // The modulation CV arrives on raw input channels 16..63, which overlap the output-only channels cleared below
    // once an instance has more than 16 outputs: read it first.
    applyModSlots(*instance, buffer);

    // JUCE's processBlock convention: channels above the input count are output-only and arrive as
    // garbage. AudioProcessorGraph clears them for its own nodes; we do the same for ours, which is
    // also what stops our upstream audio leaking into an instrument's output.
    for (int channel = instanceInputs; channel < instanceChannels; ++channel)
        buffer.clear(channel, 0, numSamples);

    // A non-owning view over the first instanceChannels channels — no allocation, no copy.
    juce::AudioBuffer<float> view(buffer.getArrayOfWritePointers(), instanceChannels, numSamples);

    instance->setPlayHead(getPlayHead());
    notes_->delivered(midiMessages); // before the plugin replaces the buffer with its own output
    const bool hasRoom = midiFitsAfterVoiceReset(midiMessages);
    if (hasRoom && voiceResetPending_.load(std::memory_order_relaxed))
        processWithVoiceReset(*instance, view, midiMessages);
    else if (hasRoom && notes_->owesNoteOffs())
        processWithOwedNoteOffs(*instance, view, midiMessages);
    else
        instance->processBlock(view, midiMessages);

    // Hidden channels are silenced every block — the other half of the fixed-maximum/visible-count
    // pattern (the Macro rule). Without it, whatever the upstream node put on channel 9 of a stereo
    // plugin's node would sail on downstream.
    for (int channel = instanceOutputs; channel < std::min(numChannels, kMaxPluginOutputChannels); ++channel)
        buffer.clear(channel, 0, numSamples);
}

//==============================================================================
// Port model
//==============================================================================

juce::String HostedPluginModule::getInputPortLabel(int channelIndex) const {
    const int visible = audioInputJacks();
    if (const auto snap = snapInputLabel(channelIndex, visible))
        return *snap;
    if (visibleInputs_.load(std::memory_order_relaxed) == 2 && visible == 1)
        return "Audio";
    if (visible == 2)
        return channelIndex == 0 ? "In L" : "In R";
    return "In " + juce::String(channelIndex + 1);
}

LogicalPort HostedPluginModule::mapInputChannel(int rawChannel) const {
    if (const auto snap = snapInputPort(rawChannel, audioInputJacks()))
        return *snap;

    // A modulation slot is reached only through its knob; its "jack" index follows the raw channel, past every audio
    // and Snap jack, so it never shares a jack with one and never draws one.
    if (isModChannel(rawChannel)) {
        LogicalPort port;
        port.visibleJackIndex = rawChannel + kSnapAxes;
        port.role = PortRole::ModCV;
        port.isPolyGroupHead = true;
        port.polyVoiceSpan = 1;
        return port;
    }

    // A collapsed stereo pair: one Audio jack owning raw ch0 + ch1 (the FX-pair map, no CV jacks).
    if (visibleInputs_.load(std::memory_order_relaxed) == 2 && !isDualIO())
        return mapStereoPairInput(rawChannel, 0);

    LogicalPort port;
    const int visible = audioInputJacks();
    port.visibleJackIndex = (visible > 0) ? juce::jlimit(0, visible - 1, rawChannel) : 0;
    port.role = PortRole::Audio;
    port.isPolyGroupHead = (rawChannel < visible);
    port.polyVoiceSpan = 1;
    return port;
}

//==============================================================================
// Instance parameters
//==============================================================================

juce::AudioProcessorParameter* HostedPluginModule::findInstanceParameter(const juce::String& paramId) const noexcept {
    auto* instance = activeInstance_.load(std::memory_order_acquire);
    if (instance == nullptr || paramId.isEmpty())
        return nullptr;

    for (auto* param : instance->getParameters()) {
        if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*>(param))
            if (hosted->getParameterID() == paramId)
                return param;
    }
    return nullptr;
}

juce::AudioProcessorParameter* HostedPluginModule::findInstanceParameterByIndex(int index) const noexcept {
    auto* instance = activeInstance_.load(std::memory_order_acquire);
    if (instance == nullptr || index < 0)
        return nullptr;

    const auto& params = instance->getParameters();
    if (index >= params.size())
        return nullptr;
    return params[index];
}

int HostedPluginModule::getInstanceParamIndexFallback(const juce::String& paramId) const noexcept {
    auto* param = findInstanceParameter(paramId);
    return param != nullptr ? param->getParameterIndex() : -1;
}

// Kept between calls because asking a real plugin for a name crosses its wrapper, and a big plugin has thousands of
// them: one list per instance, rebuilt when the plugin says its parameter info changed (any thread, hence the flag).
const std::vector<HostedPluginModule::InstanceParameterInfo>& HostedPluginModule::getInstanceParameters() const {
    auto& result = instanceParameters_;

    auto* instance = activeInstance_.load(std::memory_order_acquire);
    if (instance == nullptr) {
        result.clear();
        instanceParametersStale_.store(true, std::memory_order_relaxed);
        return result;
    }
    if (!instanceParametersStale_.exchange(false, std::memory_order_relaxed))
        return result;

    result.clear();
    const auto& params = instance->getParameters();
    result.reserve(static_cast<std::size_t>(params.size()));
    for (int i = 0; i < params.size(); ++i) {
        auto* param = params[i];
        if (param == nullptr)
            continue;

        InstanceParameterInfo info;
        info.index = i;
        info.paramId = hostedParameterId(*param); // "legacy:<index>" with no stable id: see the struct comment
        info.displayName = param->getName(256);
        result.push_back(std::move(info));
    }
    return result;
}

//==============================================================================
// Non-parameter state — trusted path ONLY
//==============================================================================

juce::var HostedPluginModule::getExtraState() const {
    if (!identity_.isValid())
        return {};

    auto state = identity_.toVar();
    auto* object = state.getDynamicObject();
    if (object == nullptr)
        return {};

    // The live instance's state if we have one, otherwise the blob we were restored with — so
    // re-saving a patch on a machine that lacks the plugin preserves its settings rather than
    // silently resetting them to nothing.
    juce::String encoded;
    if (auto* instance = activeInstance_.load(std::memory_order_acquire))
        encoded = encodedPluginState(*instance); // message thread, on an instance this module owns
    else if (pendingBlob_.getSize() > 0)
        encoded = pendingBlob_.toBase64Encoding();

    if (encoded.isNotEmpty())
        object->setProperty("pluginState", encoded);

    if (!cardLayoutOverride_.isVoid())
        object->setProperty("cardLayout", cardLayoutOverride_.clone());

    if (auto slots = modSlotsToVar(); !slots.isVoid())
        object->setProperty("modSlots", slots);

    if (auto outputs = outputsToVar(); !outputs.isVoid())
        object->setProperty("outputs", outputs);
    if (outputsFolded_)
        object->setProperty("outputsFolded", true);

    // NOTE: no path is written here, ever — not the plugin binary's, not anything else. The identity
    // is format + uniqueId + name (see PluginIdentity). HostedPluginTests asserts it over the
    // serialized patch.
    return state;
}

void HostedPluginModule::setExtraState(const juce::var& state) {
    auto* object = state.getDynamicObject();
    if (object == nullptr)
        return;

    if (applyCardLayoutPatch(state))
        return;

    const PluginIdentity identity = PluginIdentity::fromVar(state);

    if (applyStateInPlace(identity, *object))
        return;

    pendingBlob_.reset();
    suspendedForSleep_ = false;
    modSlotsFromVar(object->getProperty("modSlots"));
    savedOutputs_ = object->getProperty("outputs");
    outputsRestored_ = true;
    outputsFolded_ = static_cast<bool>(object->getProperty("outputsFolded"));
    setCardLayoutOverride(object->getProperty("cardLayout"));
    const juce::String encoded = object->getProperty("pluginState").toString();
    if (encoded.isNotEmpty())
        pendingBlob_.fromBase64Encoding(encoded);

    // The snapshots were restored just before this, so nothing here clears them.
    hostedSnapshots()->stateRestored();
    if (!identity.isValid()) {
        unloadKeepingSnapshots();
        return;
    }

    // The one load that KEEPS pendingBlob_ (hence startIdentityLoad, not loadPlugin): this identity
    // and this blob were saved together.
    //
    // The backend seam: state restore happens deep inside AIStateMapper::applyJSONToGraph, which has
    // no backend to pass down, so we reach for the process-wide default. Tests install a stub for
    // the duration of a scope via HostedPluginBackend::ScopedDefault.
    startIdentityLoad(identity, HostedPluginBackend::getDefault());
}

} // namespace synth
