#pragma once

#include "../../Modules/ModSlotHost.h"
#include "../../Modules/ModuleBase.h"
#include "HostedPluginBackend.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace synth {

class HostedPluginNotes; // HostedPluginNotes.h
class HostedSnapshots;   // HostedSnapshots.h

/**
 * Hosted Plugin — a third-party VST3 (or, on macOS, AU) instrument or effect as a graph module.
 *
 * Fixed at kMaxPluginInputChannels (16) audio in (plus the modulation slots) and kMaxPluginOutputChannels (64) out
 * for the module's entire lifetime. JUCE settles a node's bus layout in the ModuleBase constructor, and
 * renegotiating it later would drop every existing graph connection — but a plugin's real channel count isn't
 * known until an async load completes, necessarily after the node is already wired. Every output bus the plugin
 * accepts is switched on at publish and renders, so a multi-output plugin keeps ALL its outputs; the card shows
 * only the buses marked shown (getOutputBuses()). A raw output channel is the instance's own output channel index,
 * never compacted, so a cable never moves when an output is shown or hidden. The owner drops routings left on a
 * jack that disappeared (GraphEditor::dropRoutingsOnHiddenJacks — an invisible jack cannot be unplugged).
 * More than 16 audio in or a main bus wider than the limits: REFUSED (getStatusMessage()), never truncated.
 *
 * Passes audio through unmodified until an instance is published — loading is async, and a patch
 * naming a plugin this machine doesn't have never publishes one — so a chain never goes silent for
 * one loading link, and bypass/"no instance" are the same code path.
 *
 * Instance lifetime: `activeInstance_` is an atomic pointer the audio thread acquire-loads once per
 * block. Replacing it (load/reload/unload) retires the old instance into `retired_` on the message
 * thread; nothing is ever deleted on the audio thread, and a retired instance is freed only once the
 * audio thread has demonstrably started two later blocks (`blockCounter_`).
 *
 * State/trust: getExtraState() carries the identity (format + uniqueId + name, never a path) plus
 * the plugin's own opaque state blob, base64'd, and the optional "cardLayout" override. "Hosted Plugin" is in
 * AIStateMapper's kNonAuthorableModuleTypes, so untrusted apply never calls setExtraState — a plugin state blob is
 * opaque bytes handed to third-party code and must never arrive from a model. A module holding an
 * identity with no instance is a valid state (a patch opened where the plugin isn't installed).
 *
 * `loadPlugin(PluginIdentity)` resolves through HostedPluginBackend::getDefault() and its
 * PluginScanService, which is the only place a plugin PATH ever lives.
 *
 * `onInstanceChanged` (and, right after it, every InstanceObserver — the module card's parameter
 * bindings) fires on every edge of hasInstance(): once with the instance already gone
 * (before it can be reaped) and once with a freshly published instance live — see
 * retireActiveInstance() for why a listener holding an editor needs that ordering. The DESTRUCTOR
 * fires the gone edge too, before it frees the instance — a node delete destroys this module with an
 * editor window still open on it, and the window has to drop its editor first. `onLatencyChanged`
 * / `onInstancePublished` exist because juce::AudioProcessorGraph only re-derives compensation
 * delays on graph.rebuild(); this class detects a latency change (which can arrive from ANY thread,
 * hence the AsyncUpdater hop) but the owner (MainComponent) decides when to actually rebuild.
 *
 * Added via the library's Plugins section (drag/click), not the module catalogue — a bare instance
 * has no identity and no way to become anything.
 */
class HostedPluginModule
    : public ModuleBase
    , public ModSlotHost {
public:
    /** Audio input channels this node can carry (the modulation slots sit above them). Fixed at construction, for
     *  the node's entire lifetime — see the class comment. An instance wider than this is refused. */
    static constexpr int kMaxPluginInputChannels = 16;
    /** Output channels this node can carry, shown or not. Fixed at construction. */
    static constexpr int kMaxPluginOutputChannels = 64;
    /** The one channel limit (in and out) before outputs were chosen; an old project's defaults are judged by it. */
    static constexpr int kLegacyMaxPluginChannels = 16;

    HostedPluginModule();
    ~HostedPluginModule() override;

    //==============================================================================
    // Loading (message thread only)
    //==============================================================================

    /** Start an async load of `description`. Returns immediately; the instance is published from the
     *  backend's callback, on the message thread. Supersedes any load already in flight. */
    void loadPlugin(const juce::PluginDescription& description,
                    HostedPluginBackend& backend = HostedPluginBackend::getDefault());

    /** Start an async load of a serialized identity (what a loaded patch has). An identity the
     *  backend cannot resolve leaves the module a placeholder with the identity retained. */
    void loadPlugin(const PluginIdentity& identity, HostedPluginBackend& backend = HostedPluginBackend::getDefault());

    /** Retire the current instance and forget the identity. The module falls back to pass-through. */
    void unloadPlugin();

    /** True once an instance is published and rendering. */
    bool hasInstance() const noexcept { return activeInstance_.load(std::memory_order_acquire) != nullptr; }

    /** True while a load is in flight (no instance yet, but one is coming). */
    bool isLoading() const noexcept { return loading_; }

    /** Message thread. True while the plugin is switched off after a crash ("Open without it"). */
    bool isSwitchedOffAfterCrash() const noexcept { return switchedOffAfterCrash_; }
    /** Counts every change of any module's isSwitchedOffAfterCrash(), so a surface that shows it on a track (the header
     *  and mixer badges) re-reads only when this moved. Any thread; the value means nothing but "changed". */
    static unsigned switchedOffRevision() noexcept { return switchedOffRevision_.load(std::memory_order_relaxed); }
    /** Message thread. Reloads a switched-off plugin, keeping its saved state, layout and mod slots. */
    void turnBackOn(HostedPluginBackend& backend = HostedPluginBackend::getDefault());

    /** Message thread. True for a live in-process instance or a load in flight;
     *  false for a placeholder, an AUv3, or a module already asleep. */
    bool canSuspendForSleep() const;
    /** Message thread. Saves state and outputs, frees the instance; identity, layout and mod slots stay.
     *  Nothing of the plugin's code runs while the Mac sleeps. */
    bool suspendForSleep();
    /** Message thread. Reloads what suspendForSleep() unloaded, as it was. A no-op unless suspended. */
    void resumeAfterSleep(HostedPluginBackend& backend = HostedPluginBackend::getDefault());
    bool isSuspendedForSleep() const noexcept { return suspendedForSleep_; }
    /** Tests only: replaces the out-of-process check; an empty function restores the real one. */
    static void setOutOfProcessProbeForTest(std::function<bool(juce::AudioPluginInstance&)> probe);

    /** The identity this module names, whether or not it resolved. Empty when nothing is loaded. */
    const PluginIdentity& getIdentity() const noexcept { return identity_; }

    /** Display name of the loaded (or pending) plugin; empty when the module is bare. */
    juce::String getPluginName() const { return identity_.name; }

    juce::String getDefaultTitle() const override;
    /** 1-based; 1 shows the bare name. Message thread. */
    void setInstanceOrdinal(int ordinal) noexcept { instanceOrdinal_ = ordinal < 1 ? 1 : ordinal; }

    /** Message thread. Why the module is not currently hosting anything — an over-max refusal, a
     *  format error, "not installed" — or empty when there is nothing to say. Polled by the UI. */
    const juce::String& getStatusMessage() const noexcept { return statusMessage_; }

    /** The live juce::AudioPluginInstance backing this module, or nullptr — message-thread
     *  convenience for HostedPluginEditorWindow to build an editor from. This is NOT the
     *  audio thread's path (processBlock has its own acquire-load; see the class comment) and the
     *  returned pointer must not be retained past the next onInstanceChanged callback: that is
     *  exactly the signal that it may be about to be retired. */
    juce::AudioPluginInstance* getActiveInstanceForEditor() const noexcept {
        return activeInstance_.load(std::memory_order_acquire);
    }

    /** Fired on the message thread on every edge of hasInstance() — see the class comment's
     *  "Editor windows and instance-change notification" section for the exact ordering guarantee.
     *  A single slot owned by the editor window (HostedPluginWindowManager enforces one window per
     *  node); anything else that must follow the edges registers an InstanceObserver instead. */
    std::function<void()> onInstanceChanged;

    /** Multi-observer twin of onInstanceChanged, fired at the same two edges and with the same ordering. */
    class InstanceObserver {
    public:
        virtual ~InstanceObserver() = default;
        /** Message thread. The instance is going away but is still alive for the whole call: drop every pointer into
         * it. */
        virtual void hostedInstanceGone() = 0;
        /** Message thread. A new instance has just been published and is live. */
        virtual void hostedInstanceLive() = 0;
        /** Message thread. A load finished without publishing an instance; getStatusMessage() says why. */
        virtual void hostedLoadFailed() {}
    };

    /** Message thread only. Not owned; the observer must remove itself before it is destroyed. */
    void addInstanceObserver(InstanceObserver* observer) { instanceObservers_.add(observer); }
    void removeInstanceObserver(InstanceObserver* observer) { instanceObservers_.remove(observer); }

    /** Fired on the MESSAGE thread whenever this module's reported latency actually CHANGED
     *  — a runtime change inside the plugin (hopped off whatever thread reported it; see the class
     *  comment) and an unload's drop back to 0. Deliberately not fired for a publish, which
     *  onInstancePublished below already covers, nor from prepareToPlay: the graph prepares its
     *  nodes from inside its own rebuild and re-reads every node's latency immediately afterwards,
     *  so asking the owner to rebuild from there would re-enter a rebuild already in progress to
     *  redo work it was about to do anyway.
     *
     *  Owned by MainComponent (graph.rebuild() + the status bar's round-trip readout), and
     *  deliberately a SEPARATE slot from onInstanceChanged, which HostedPluginEditorWindow owns. */
    std::function<void()> onLatencyChanged;

    /** Fired on the message thread at the very end of publishInstance(), i.e. once per
     *  completed async load, with the new instance already live. Two things need it: a publish
     *  takes the node's latency 0 -> N, so the graph's compensation is stale until it rebuilds; and
     *  a hosted-plugin automation lane cannot resolve until the instance exists.
     *
     *  Owned by MainComponent, separately from onInstanceChanged. */
    std::function<void()> onInstancePublished;

    /** Message thread, before an unloaded or replaced instance is retired. It no longer resolves through this module
     *  but is alive for the whole call: on return nothing may hold one of its parameters, the audio thread included.
     *  Not fired by the destructor. Owned by MainComponent. */
    std::function<void()> onInstanceGoing;

    /** Fired on the message thread at the end of EVERY loadPlugin() attempt — success,
     *  outright failure (the backend hands back no instance) OR the over-max refusal inside
     *  publishInstance() (which itself fires nothing else at all) — with `success` = hasInstance()
     *  read right after. This is the one signal that covers all three exits, which is exactly why a
     *  caller that must not touch the graph/undo stack until it KNOWS the outcome (a track-builder
     *  staging the module off-graph — see MainComponent::addInstrumentPluginTrack) cannot use
     *  onInstancePublished (success only) or onInstanceChanged (never fires on a failed/refused
     *  load, since there was never a "gone" edge to cross) for this. Fired AFTER onInstanceChanged/
     *  onInstancePublished on the success path, so a listener reading getActiveInstanceForEditor()
     *  or getInstanceParameters() from here always sees the fully-published state. */
    std::function<void(bool success)> onLoadCompleted;

    //==============================================================================
    // Instance parameters — automation-lane resolution seam, message thread only
    //==============================================================================
    //
    // A hosted plugin's OWN parameters live on the inner juce::AudioPluginInstance, never on this
    // module's own getParameters() (that only ever holds "muted" — see the class comment). They are
    // discovered at load and can change SHAPE between plugin versions, which is the whole reason
    // this surface exists rather than a plain findParameterByID(this, ...): see
    // Source/Timeline/AutomationBinding.h for the resolution/orphan rule that consumes it.
    //
    // A note on JUCE's own hierarchy, since it is easy to assume otherwise: a hosted instance's
    // parameters are juce::AudioProcessorParameter, NOT juce::RangedAudioParameter — the type our
    // own modules' parameters use. A format that gives a parameter a persistent string identity
    // (VST3/AU/LV2) does so by implementing juce::HostedAudioProcessorParameter::getParameterID(),
    // a sibling hierarchy with no NormalisableRange. That is why every lookup below returns a plain
    // AudioProcessorParameter*, and why a lane bound to one needs its own RangeSnapshot to define
    // the denormalised-to-0..1 mapping (AutomationApplier does this) rather than
    // RangedAudioParameter::convertTo0to1, which such a parameter does not have.

    /** Exact stable-id match against the LIVE instance's parameters: the first parameter whose
     *  juce::HostedAudioProcessorParameter::getParameterID() equals `paramId`. A parameter that
     *  does not implement HostedAudioProcessorParameter at all, or implements it returning an empty
     *  string (both mean "this plugin format has no persistent id for this parameter"), never
     *  matches here — see findInstanceParameterByIndex for the narrow legacy fallback that exists
     *  for exactly that case. Returns nullptr when there is no live instance, `paramId` is empty, or
     *  nothing matches. */
    juce::AudioProcessorParameter* findInstanceParameter(const juce::String& paramId) const noexcept;

    /** The live instance's parameter at raw index `index` (i.e. getParameters()[index]), or nullptr
     *  when there is no live instance or the index is out of range. Used ONLY to check what a
     *  lane's stored paramIndexHint currently points at — never to bind a lane by index directly;
     *  see AutomationBinding.h's resolveLaneParameter for the one place that decides when an index
     *  match is safe. */
    juce::AudioProcessorParameter* findInstanceParameterByIndex(int index) const noexcept;

    /** The live instance's CURRENT parameter index for `paramId` (via findInstanceParameter), or -1
     *  when it does not resolve. This is what a lane's paramIndexHint is captured FROM at lane
     *  creation time — never re-derived afterwards; the hint is a snapshot of "where this parameter
     *  was when the lane was made", not a live query. */
    int getInstanceParamIndexFallback(const juce::String& paramId) const noexcept;

    /** One entry in the live instance's parameter list, message-thread snapshot for the automation
     *  lane picker's "Add lane..." entries. */
    struct InstanceParameterInfo {
        int index = -1;
        // The stable id from HostedAudioProcessorParameter::getParameterID(), or, when the plugin
        // format has none, a synthetic "legacy:<index>" key — every instance parameter needs SOME
        // non-empty, lane-identity-usable paramId, and a lane created against this key can only ever
        // resolve back through the index-fallback branch (a literal "legacy:<index>" paramID never
        // occurs on a real plugin), which is exactly the legacy behaviour it names.
        juce::String paramId;
        juce::String displayName;
    };

    /** Every live instance parameter. Empty when there is no live instance (still loading, refused,
     *  or the plugin is not installed) — callers treat that exactly like "nothing to offer yet", the
     *  same transient state HostedPluginModule already models elsewhere. Message thread only. Valid until the
     *  instance or its parameter names change; copy it to keep it past a call that could reload the plugin. */
    const std::vector<InstanceParameterInfo>& getInstanceParameters() const;

    /** The per-instance layout as raw JSON (a CardLayout::toVar object), void when there is none. */
    const juce::var& getCardLayoutOverride() const noexcept { return cardLayoutOverride_; }

    /** Message thread. Void clears it. Fires onCardLayoutChanged only when the value changed. */
    void setCardLayoutOverride(const juce::var& layout);

    /** The layout-only extra-state object `setExtraState` applies without touching the plugin. */
    static juce::var makeCardLayoutPatch(const juce::var& layout);

    /** Message thread. Single slot, owned by the module's card; fires after every override change. */
    std::function<void()> onCardLayoutChanged;

    /** Message thread. Single slot, owned by the card: adds items to a VST3 plugin window's context menu
     *  for one parameter. */
    std::function<void(const juce::String& paramId, juce::PopupMenu& menu)> onParameterContextMenu;

    /** Message thread. Runs onParameterContextMenu; nothing when unset. */
    void buildParameterContextMenu(const juce::String& paramId, juce::PopupMenu& menu);

    //==============================================================================
    // Modulation slots: mod cables onto the plugin's own parameters (message thread unless noted)
    //==============================================================================

    /** How many plugin parameters can be modulated at once. */
    static constexpr int kMaxModSlots = 48;
    /** Raw input channel of slot 0; slot k is kModChannelBase + k. */
    static constexpr int kModChannelBase = kMaxPluginInputChannels;

    static bool isModChannel(int rawChannel) noexcept {
        return rawChannel >= kModChannelBase && rawChannel < kModChannelBase + kMaxModSlots;
    }

    /** The CV channel that modulates `paramId`, claiming a free slot when it has none. -1 when every
     *  slot is taken or `paramId` is empty. Works before an instance exists (the base is then read
     *  when it publishes). */
    int bindModSlot(const juce::String& paramId) override;

    /** Frees the slot on `rawChannel` and puts its parameter back at the resting value. */
    void releaseModSlot(int rawChannel);

    /** Frees every bound slot whose channel `isConnected` says has no cable. */
    void releaseUnconnectedModSlots(const std::function<bool(int rawChannel)>& isConnected) override;

    /** The slot channel already bound to `paramId`, or -1. Never claims one. */
    int modChannelForParam(const juce::String& paramId) const override;

    /** True when `paramId` is modulated already, or the live instance has it and a slot is free. */
    bool canModulateParam(const juce::String& paramId) const override;
    int maxModSlots() const noexcept override { return kMaxModSlots; }

    /** The parameter id bound to `rawChannel`, or empty. */
    juce::String modSlotParamId(int rawChannel) const;
    /** The display name of the parameter on `rawChannel`'s slot, from the cached list; empty when there is none. */
    juce::String modSlotParamName(int rawChannel) const;

    /** The resting value (0..1) of `paramId` while it is modulated: what the card knob shows and
     *  the ring starts from. Empty when `paramId` has no slot or its base is not known yet. */
    std::optional<float> modSlotBase(const juce::String& paramId) const;

    /** Message thread. True once per publish; the card then shows a knob for each bound mod slot lacking one. */
    bool takeModKnobReconcile() noexcept { return std::exchange(modKnobReconcilePending_, false); }

    /** Message thread. Fired after a publish with the bound parameter ids the new instance does not
     *  have; the owner removes their cables. */
    std::function<void(const juce::StringArray& missingParamIds)> onModSlotsUnresolved;

    /** One entry per bound slot, labelled with the parameter's name; every one is knob-only. */
    std::vector<ModulationTarget> getModulationTargets() const override;

    //==============================================================================
    // AudioProcessor
    //==============================================================================

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    //==============================================================================
    // Port model
    //==============================================================================

    /** The instance's real jack counts, except that an instance with EXACTLY 2 inputs (outputs) shows ONE
     *  "Audio" jack while Dual I/O is off -- the same collapse an FX pair gets, owning both raw legs. Any other
     *  count (mono, 3+, none yet) is untouched by the toggle. Dual I/O ON (the default, and what every project
     *  saved before the toggle existed loads as) is today's separate Left/Right jacks. */
    int getVisibleInputPortCount() const override { return audioInputJacks() + snapJackCount(); }
    /** One jack per shown output channel, except a joined 2-channel bus, which is one jack. Message thread. */
    int getVisibleOutputPortCount() const override;

    /** True when the published instance has exactly 2 inputs or a 2-channel main output bus, i.e. the Dual I/O
     *  toggle does something. The card shows its Dual I/O button only then. */
    bool hasStereoPairInstance() const noexcept {
        return visibleInputs_.load(std::memory_order_relaxed) == 2 ||
               mainOutputChannels_.load(std::memory_order_relaxed) == 2;
    }

    /** One enabled output bus of the live instance. */
    struct OutputBusInfo {
        int busIndex = 0;
        juce::String name;
        int firstRawChannel = 0; // raw node output channel of the bus's first channel (== the instance's own)
        int numChannels = 0;
        bool shown = false;  // the card has jacks for it; the main bus is always shown
        bool joined = false; // 2-channel bus: one jack owning both legs (main: Dual I/O off)
    };

    /** The instance's enabled output buses in bus order; empty without an instance. The reference is valid until the
     *  next change to the instance or to the outputs. */
    const std::vector<OutputBusInfo>& getOutputBuses() const;

    /** Shows or hides a bus's jacks. False (and nothing happens) for the main bus, an unknown bus or no change.
     *  Fires onOutputsChanged. Cables on a bus that just went hidden are dropped by the card's handler. */
    bool setOutputShown(int busIndex, bool shown);

    /** Joins a 2-channel aux bus into one jack, or splits it. False for the main bus (it follows Dual I/O), a bus
     *  that is not 2 channels, an unknown bus or no change. Fires onOutputsChanged. */
    bool setOutputJoined(int busIndex, bool joined);

    /** True when the instance has more than one enabled output bus: the card's routing button opens the Outputs panel
     *  instead of flipping Dual I/O. */
    bool hasMultipleOutputBuses() const { return outputBuses_.size() > 1; }
    /** Jacks of the main bus (always shown, always first), and how many aux buses show. */
    int getMainOutputJackCount() const;
    int getShownAuxOutputBusCount() const;

    /** The card's fold line: while true the shown aux outputs gather under one "+ N more outputs" line and their
     *  cables leave from it; false shows every switched-on output. View state kept in the module's extra state
     *  ("outputsFolded"). Fires onOutputsChanged; false (nothing happens) when unchanged. */
    bool getOutputsFolded() const noexcept { return outputsFolded_; }
    bool setOutputsFolded(bool folded);

    /** Single slot, owned by the module's card: fired after the shown/joined/folded set changed, the way a Dual I/O
     *  change re-lays the card; the owner drops cables left on a hidden output. */
    std::function<void()> onOutputsChanged;

    juce::String getInputPortLabel(int channelIndex) const override;
    juce::String getOutputPortLabel(int channelIndex) const override;

    LogicalPort mapInputChannel(int rawChannel) const override;
    LogicalPort mapOutputChannel(int rawChannel) const override;

    /** Unlike the split-block voice modules, ch1 here is never a CV input -- this module has none, only the
     *  instance's own raw audio channels in a contiguous block (mapOutputChannel above) -- so it does NOT use
     *  the ModuleBase default (`hasDualIOParameter() ? 1 : -1`), which would say ch1 even for a mono or
     *  bare module. Derived from the PUBLISHED instance's raw output count instead (NOT the visible count: a
     *  collapsed stereo pair still has two raw legs, which is what keeps its cables intact): ch1 once there
     *  are 2+ real outputs; ch0 again (both legs read the one channel) for a genuinely mono instance; -1 for a
     *  bare/silent module. This is the MAIN bus's pair, whatever other buses the instance has. Callers that build a
     * stereo channel from this node (MainComponent::addInstrumentPluginTrack) must read this only AFTER the load
     * completes -- see onLoadCompleted above -- so it reflects the real instance, not the bare placeholder. */
    int rightAudioLegChannel() const override {
        if (!hasInstance())
            return -1; // bare/silent module: the floor-of-1 placeholder is not a real channel to report a leg on
        const int outputs = mainOutputChannels_.load(std::memory_order_relaxed);
        if (outputs >= 2)
            return 1;
        if (outputs == 1)
            return 0;
        return -1;
    }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::FX; }
    ModuleType getModuleType() const override { return ModuleType::HostedPlugin; }

    //==============================================================================
    // Non-parameter state — trusted path ONLY (see the class comment)
    //==============================================================================

    juce::var getExtraState() const override;
    void setExtraState(const juce::var& state) override;

    /** Message thread. setExtraState() for a step that did not change the plugin itself: the layout, slots and outputs
     *  of `state`, with the plugin's own state left as it is now. False (nothing done) when it names another plugin. */
    bool applyStateKeepingPluginEdits(const juce::var& state);

private:
    /** Message thread. The identity half of loadPlugin(), WITHOUT clearing pendingBlob_ — the state
     *  restore in setExtraState() is the only caller allowed to carry a blob into a load. */
    void startIdentityLoad(const PluginIdentity& identity, HostedPluginBackend& backend);

    /** Message thread. Applies a layout-only patch (see makeCardLayoutPatch); false if `state` is not one. */
    bool applyCardLayoutPatch(const juce::var& state);

    /** Message thread. Before the instance is read or prepared: asks for a stereo MAIN output (and a stereo main
     *  input when it has an enabled mono one) if the plugin supports it, so a plugin whose default is mono still
     *  gets two jacks. Never touches a bus with 3+ channels, a disabled input, or any aux/sidechain bus. */
    static void negotiateStereoMainBuses(juce::AudioPluginInstance& instance);

    // Message thread: see HostedPluginModuleOutputs.cpp.
    void enableOutputBuses(juce::AudioPluginInstance& instance);

    void buildOutputBuses(const juce::AudioPluginInstance& instance);
    void applySavedOutputs(const juce::var& saved, bool keyPresent, bool foldChanged = false);
    bool applyOutputPolicy();
    juce::var outputsToVar() const;
    bool isJoined(const OutputBusInfo& bus) const;
    OutputBusInfo* findOutputBus(int busIndex);
    bool locateJack(int jack, std::size_t& busPos, int& leg) const;

    /** Message thread. Prepares, validates and publishes `instance`, or refuses it with a reason. */
    void publishInstance(std::unique_ptr<juce::AudioPluginInstance> instance);

    /** Message thread. Moves the live instance into `retired_` and clears the port counts. */
    void retireActiveInstance();

    /** Message thread. Fires onInstanceChanged, then the InstanceObservers, for one edge of hasInstance(). */
    void fireInstanceEdge(bool live);

    /** Message thread. Frees retired instances the audio thread has provably let go of. */
    void reapRetired();

    /** True for an AUv3 (runs in another process). */
    static bool isOutOfProcessInstance(juce::AudioPluginInstance& instance);

    /** Message thread. Comes back later to reap what a just-completed retire could not: at retire
     *  time the audio thread has not moved on yet, so the entry is never reapable in that pass. */
    void scheduleReapRetry();

    void registerParameterContextMenu(juce::AudioPluginInstance& instance);

    /** Message thread, before `instance` is published: points every slot at its parameter there. */
    void resolveModSlots(juce::AudioPluginInstance& instance);

    /** Audio thread: writes base + CV into each bound parameter. */
    void applyModSlots(juce::AudioPluginInstance& instance, const juce::AudioBuffer<float>& buffer) noexcept;

    // See HostedPluginModuleSnapshots.cpp. Message thread, except playHostedSnapshots (audio thread).
    void addHostedSnapshots();
    HostedSnapshots* hostedSnapshots() const noexcept;
    void clearSnapshots();
    void playHostedSnapshots(juce::AudioPluginInstance& instance, int numSamples) noexcept;
    float modSlotResting(int slot) const;
    juce::String encodedPluginState(juce::AudioPluginInstance& instance) const;
    void notePluginChanged(bool programChanged) noexcept; // any thread
    /** Retires the instance and forgets the plugin, but not the snapshots. */
    void unloadKeepingSnapshots();

    int audioInputJacks() const noexcept {
        const int raw = visibleInputs_.load(std::memory_order_relaxed);
        return (raw == 2 && !isDualIO()) ? 1 : raw;
    }

    juce::var modSlotsToVar() const;
    void modSlotsFromVar(const juce::var& slots);
    void modSlotsFromVarKeepingValues(const juce::var& slots);

    /** Message thread. A restore of the identity already live: applies it without reloading. */
    bool applyStateInPlace(const PluginIdentity& identity, const juce::DynamicObject& object);

    /** Message thread. setRateAndBufferSizeDetails + prepareToPlay the instance (never setPlayConfigDetails: it
     * disables every aux bus) to OUR rate and block. */
    void prepareInstance(juce::AudioPluginInstance& instance) const;

    /** Message thread. setLatencySamples(), then onLatencyChanged — but only when the value really
     *  moved, so an owner never rebuilds its graph for a latency that did not change. */
    void setLatencyAndNotify(int newLatency);

    /** Message thread, from the AsyncUpdater below. Re-mirrors the LIVE instance's latency. */
    void handleInstanceLatencyChanged();

    /** Message thread. Stops listening to whatever instance we currently own, and drops any update
     *  it had already queued — the generation guard for a retired instance's in-flight callback. */
    void detachInstanceListener();

    /** The thread hop for latency-change notification: audioProcessorChanged can arrive on ANY
     *  thread, so the only thing it may do is trigger the (allocation-free, coalescing) AsyncUpdater. */
    class InstanceListener final
        : public juce::AudioProcessorListener
        , private juce::AsyncUpdater {
    public:
        explicit InstanceListener(HostedPluginModule& owner)
            : owner_(owner) {}
        ~InstanceListener() override { cancelPendingUpdate(); }

        /** ANY thread, and by far the highest-frequency callback here: the automation applier writes
         *  hosted parameters from the audio thread every block. It must stay empty. */
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}

        /** ANY thread. */
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
            if (details.parameterInfoChanged)
                owner_.instanceParametersStale_.store(true, std::memory_order_relaxed);
            if (details.programChanged || details.nonParameterStateChanged)
                owner_.notePluginChanged(details.programChanged);
            if (details.latencyChanged)
                triggerAsyncUpdate();
        }

        /** Message thread. Drops a queued update — see detachInstanceListener(). */
        void cancelQueuedUpdate() noexcept { cancelPendingUpdate(); }

    private:
        void handleAsyncUpdate() override { owner_.handleInstanceLatencyChanged(); }

        HostedPluginModule& owner_;
    };

    struct RetiredInstance {
        std::unique_ptr<juce::AudioPluginInstance> instance;
        std::uint64_t retiredAtBlock = 0;
    };

    // --- Audio-visible state ---------------------------------------------------------------
    //
    // The published instance. Written on the message thread with release (after prepareToPlay), read
    // on the audio thread with acquire, once per block and never cached across blocks. The instance
    // itself is owned by retired_/pendingOwned_, never by this pointer.
    std::atomic<juce::AudioPluginInstance*> activeInstance_{nullptr};

    // Bumped by the audio thread at the end of EVERY processBlock, including the pass-through and
    // bypass paths — reaping has to make progress in a patch whose hosted module is bypassed.
    std::atomic<std::uint64_t> blockCounter_{0};

    // The instance's RAW channel counts (getVisible*PortCount() starts from these, then applies the Dual I/O
    // collapse). Floor of 1 while empty: a bare module still has to show where audio goes
    // in and comes out. Set to the instance's REAL counts at publish (which may legitimately be 0 in
    // for an instrument), reset to 1 on unload.
    std::atomic<int> visibleInputs_{1};
    std::atomic<int> visibleOutputs_{1};
    std::atomic<int> mainOutputChannels_{1}; // channels of the main output bus (0 when it has none)

    mutable std::vector<OutputBusInfo> outputBuses_;
    std::vector<int> defaultEnabledOutputBuses_;
    juce::var savedOutputs_;
    bool outputsRestored_ = false; // a state restore is pending (so a missing key means "old project")
    bool outputsFolded_ = false;   // the card gathers the shown aux outputs under its fold line

    // Modulation slots. The parameter index is -1 while a slot is free or unresolved; the base can be
    // moved by the audio thread when something else (the plugin's window, the card knob, automation)
    // changed the parameter. modResync_ tells the audio thread its read-backs are stale.
    std::array<std::atomic<int>, kMaxModSlots> modSlotParamIndex_;
    std::array<std::atomic<float>, kMaxModSlots> modSlotBase_;
    std::atomic<std::uint32_t> modResync_{0};
    std::array<float, kMaxModSlots> modSlotReadBack_{}; // audio thread only
    std::uint32_t modResyncSeen_ = 0;                   // audio thread only
    std::array<bool, kMaxModSlots> modSlotDriven_{};    // audio thread only: the snapshots set the base this block
    struct HeldState;
    mutable std::shared_ptr<HeldState> heldState_; // see encodedPluginState()

    // --- Message-thread state --------------------------------------------------------------
    std::unique_ptr<juce::AudioPluginInstance> ownedInstance_; // owns whatever activeInstance_ points at
    std::vector<RetiredInstance> retired_;

    // One listener for the module's whole life, moved from instance to instance — so a queued
    // update can never outlive the object that would deliver it.
    InstanceListener instanceListener_{*this};
    mutable std::vector<InstanceParameterInfo> instanceParameters_; // message thread
    mutable std::atomic<bool> instanceParametersStale_{true};

    bool midiFitsAfterVoiceReset(const juce::MidiBuffer& midiMessages) const noexcept;
    void processWithVoiceReset(juce::AudioPluginInstance& instance, juce::AudioBuffer<float>& view,
                               juce::MidiBuffer& midiMessages);
    static constexpr int kRestartMidiBytes = 64 * 1024;
    juce::MidiBuffer restartMidi_;
    // Audio thread only, once the constructor has sized the buffer.
    void processWithOwedNoteOffs(juce::AudioPluginInstance& instance, juce::AudioBuffer<float>& view,
                                 juce::MidiBuffer& midiMessages);
    const std::unique_ptr<HostedPluginNotes> notes_;
    const juce::AudioPluginInstance* notesInstance_ = nullptr; // whose notes those are; compared, never followed
    juce::MidiBuffer owedMidi_;
    std::atomic<bool> voiceResetPending_{false};
    juce::ListenerList<InstanceObserver> instanceObservers_;
    void fireLoadFailedEdge();

    PluginIdentity identity_;
    // Last known plugin state, applied when an instance arrives. Set ONLY by a state restore, and
    // cleared by every other load: it belongs to the plugin it was saved from.
    juce::MemoryBlock pendingBlob_;
    juce::String statusMessage_;
    int instanceOrdinal_ = 1;
    juce::var cardLayoutOverride_; // see getCardLayoutOverride(); belongs to identity_, cleared on any other load
    std::array<juce::String, kMaxModSlots> modSlotParamIds_; // empty = free
    bool loading_ = false;
    bool modKnobReconcilePending_ = false;
    bool switchedOffAfterCrash_ = false; // see isSwitchedOffAfterCrash(); write it only through the setter below
    void setSwitchedOffAfterCrash(bool on) {
        if (switchedOffAfterCrash_ == on)
            return;
        switchedOffAfterCrash_ = on;
        switchedOffRevision_.fetch_add(1, std::memory_order_relaxed);
    }
    inline static std::atomic<unsigned> switchedOffRevision_{0};
    bool suspendedForSleep_ = false; // see suspendForSleep()

    // Generation guard: a callback from a superseded load must not clobber a newer one. Compared
    // against the value captured when the load started.
    int loadGeneration_ = 0;

    double currentSampleRate_ = 44100.0;
    int currentBlockSize_ = 512;
    bool prepared_ = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE(HostedPluginModule)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HostedPluginModule)
};

} // namespace synth
