// MainComponentSetup.cpp -- initialiseCommon()'s general/app-lifecycle setup steps: panel and
// graph-editor preference restore, AI provider/account wiring, plugin-scan + recent-projects
// restore, command/shortcut registration, audio-engine bring-up and the focus-region registry. See
// MainComponent::initialiseCommon in MainComponent.cpp for the ordered call sequence these steps
// implement.
#include "AI/AIProviderRegistry.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/SilentAudioDevice.h"
#include "AutomationLaunch.h"
#include "MainComponent.h"
#include "MainComponentAISelection.h"
#include "MainComponentGivenMelody.h"
#include "MainComponentNameLinks.h"
#include "MainComponentPoint.h"
#include "MainComponentSnippetShareSeams.h"
#include "Mixer/MasterSplice.h"
#include "Modules/MasterModule.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "ShortcutManager/AppCommands.h"
#include "ToastHost.h"
#include "UI/Graph/CardBody/ModuleCardLayoutBinding.h"
#include "UI/Graph/InsertGap/InsertGapKeyboard.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadShown.h"
#include "UI/Graph/PolyChain/PolyChainController.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Settings/PreferencesSettingsTab/PreferencesSettingsTab.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/ToolHintDuration.h"

// The dock's persisted-visible flag used to be keyed "timelinePanelVisible" (the dock only ever
// showed the Timeline). Runs once, before restorePanelPreferences() ever reads
// kBottomDockVisibleSettingKey: if the new key is already there (a previously-migrated install, or
// a fresh one) the old key -- if some leftover of it exists -- is left alone rather than
// re-migrated; otherwise the old key's value (default false if neither key has ever been written)
// is copied under the new key and the old key is removed, so an existing user's open/closed state
// survives the rename.
void MainComponent::migrateBottomDockVisibleSettingKey() {
    auto* settings = appProperties.getUserSettings();
    if (settings == nullptr || settings->containsKey(kBottomDockVisibleSettingKey))
        return;
    settings->setValue(kBottomDockVisibleSettingKey, settings->getBoolValue("timelinePanelVisible", false));
    settings->removeValue("timelinePanelVisible");
}

void MainComponent::restorePanelPreferences() {
    // Route AI patch applies through the app undo manager so Apply/Merge on a patch card is Cmd+Z-able.
    // Safe in both ctors: undoManager is declared before aiService, so it is already constructed here.
    aiService.setUndoManager(&undoManager);

    // juce::UndoManager is a ChangeBroadcaster that fires on every perform/undo/redo — the one
    // signal that means "something changed since the last save/load" without this class having to
    // hook every individual mutation site. changeListenerCallback dispatches on the source, so this
    // never fires the theme re-skin or settings-file branches.
    undoManager.getUndoManager().addChangeListener(this);

    // ORDERING CONTRACT: read the persisted panel-visibility flags FIRST, before any
    // setVisible()/addAndMakeVisible() call that depends on them. These override the member
    // initialisers (isLibraryVisible{true}, isAiPanelVisible=false). The dock-visible migration
    // runs before its own read, same ordering contract.
    isLibraryVisible = appProperties.getUserSettings()->getBoolValue("librarySidebarVisible", true);
    isAiPanelVisible = appProperties.getUserSettings()->getBoolValue("aiPanelVisible", false);
    migrateBottomDockVisibleSettingKey();
    isBottomDockVisible = appProperties.getUserSettings()->getBoolValue(kBottomDockVisibleSettingKey, false);
    // ...and snap the fractions resized() lays the panels out from onto them. A restore must never
    // itself look like a panel sliding open, and the first resized() (setSize() at the end of this
    // function) runs before any window exists — see beginPanelSlide().
    librarySlide_.snapTo(isLibraryVisible ? 1.0f : 0.0f);
    aiPanelSlide_.snapTo(isAiPanelVisible ? 1.0f : 0.0f);
    timelineSlide_.snapTo(isBottomDockVisible ? 1.0f : 0.0f);
    // The theme metric is the DEFAULT height, not the law: a height the user dragged wins. Clamped
    // here and on every resized() — see clampTimelinePanelHeight().
    timelinePanelHeight_ = clampTimelinePanelHeight(
        appProperties.getUserSettings()->getIntValue(kTimelinePanelHeightKey, defaultTimelinePanelHeight()));
    // The mixer's shared section heights persist app-wide next to the dock height.
    bottomDock.getMixerPanel().setSettingsStore(appProperties.getUserSettings());
    graphEditor.setAlignmentGuidesEnabled(
        appProperties.getUserSettings()->getBoolValue("alignmentGuidesEnabled", true));
    graphEditor.getSmartConnections().setSmartConnectionMode(GraphEditor::smartConnectionModeFromString(
        appProperties.getUserSettings()->getValue("smartConnectionMode", "NewAndUnwired")));
    graphEditor.getSmartConnections().setSideBySideMode(SmartConnectionEngine::sideBySideModeFromString(
        appProperties.getUserSettings()->getValue("smartConnectionSideBySide", "Always")));
    graphEditor.cablesOnTop = appProperties.getUserSettings()->getBoolValue("cablesOnTop", false);
    graphEditor.showCurvesOnCables = appProperties.getUserSettings()->getBoolValue("showCurvesOnCables", false);
    graphEditor.showShapedOutputs = appProperties.getUserSettings()->getBoolValue("showShapedOutputs", true);
    graphEditor.setDoubleClickPortDisconnectEnabled(
        appProperties.getUserSettings()->getBoolValue("doubleClickPortDisconnect", true));
    // Default ON -- see PreferencesSettingsTab's own toggle comment for why this is a plain on/off
    // rather than a tri-state preference (see
    // docs/layout/module-card.md#deleting-a-module-reconnect-the-chain-fro23).
    graphEditor.setReconnectChainOnDeleteEnabled(
        appProperties.getUserSettings()->getBoolValue("reconnectChainOnDelete", true));
    // Both default ON — see PreferencesSettingsTab's own toggle comments for why these are plain
    // on/off rather than the tri-state macroAutoPortPreference (see
    // docs/macros/auto-ports.md#ports-on-a-cable-drag).
    graphEditor.setAutoCreateMacroPortsOnDragEnabled(
        appProperties.getUserSettings()->getBoolValue("macroAutoCreatePortsOnDrag", true));
    graphEditor.setAutoDeleteMacroPortsOnLastCableEnabled(
        appProperties.getUserSettings()->getBoolValue("macroAutoDeletePortsOnLastCable", true));
    // Off by default — see PreferencesSettingsTab's own toggle comment.
    graphEditor.setSpliceCableOnMacroPortDeleteEnabled(
        appProperties.getUserSettings()->getBoolValue("macroSpliceCableOnPortDelete", false));
    // Default ON (Cmd-drag reparents either way) — see PreferencesSettingsTab's toggle comment.
    graphEditor.setMacroDragWithoutCmdEnabled(
        appProperties.getUserSettings()->getBoolValue("macroDragWithoutCmd", true));
    // Default OFF — see PreferencesSettingsTab's toggle comment.
    graphEditor.setMoveMacroOnHullDragEnabled(
        appProperties.getUserSettings()->getBoolValue("moveMacroOnHullDrag", false));
    graphEditor.getMacroController().setPackMacrosOnCollapse(
        appProperties.getUserSettings()->getBoolValue("packMacrosOnCollapse", true));
    graphEditor.getMacroController().setTidyCanvasOnPack(
        appProperties.getUserSettings()->getBoolValue("tidyCanvasOnPack", true));
    // Default ON — see PreferencesSettingsTab's own toggle comment for why this is a plain on/off
    // rather than a tri-state preference (see docs/mixer/mixer.md#channels-follow-audio-not-tracks
    // "main workflow").
    graphEditor.setAutoCreateChannelOnConnectEnabled(
        appProperties.getUserSettings()->getBoolValue("mixerAutoCreateChannelOnConnect", true));
    // Stored here, but APPLIED to the patch further down — the default preset does not exist yet.
    // AudioEngine::initialise() builds it, and that runs at the end of this constructor. See
    // applyStoredDualIOPreferenceToPatch().
    graphEditor.setDefaultDualIOForNewModules(
        appProperties.getUserSettings()->getBoolValue("defaultDualIOForNewModules", false));
    // Per-module overrides of the default above (Preferences → "Per-module I/O defaults..."),
    // same new-modules-only scope as the toggle just above — no patch to retro-apply here either.
    graphEditor.setDualIOPerModuleOverrides(PreferencesSettingsTab::loadDualIOPerModuleOverrides(appProperties));
    // Macro auto-port boundary tri-state restored the SAME way as the two on/off macro automations
    // and the Dual I/O overrides above, so a "Remember my choice" from the auto-port modal the
    // previous session survives a relaunch. Without this the editor's tri-state is only ever pushed
    // when the Settings window opens (PreferencesSettingsTab::setGraphEditor), so a fresh launch
    // left it Unset and the modal re-asked every session.
    graphEditor.setMacroAutoPortPreference(PreferencesSettingsTab::loadMacroAutoPortPreference(appProperties));
}

void MainComponent::restoreGraphEditorPreferences() {
    // Minimap overlay visibility, defaults to visible.
    const bool minimapVisible = appProperties.getUserSettings()->getBoolValue("minimapVisible", true);
    graphEditor.setMinimapVisible(minimapVisible);

    // Scroll direction, and the LIVE path for it. juce::PropertiesFile is a ChangeBroadcaster that
    // fires on every value written, so subscribing here is what lets a Preferences toggle reach the
    // timeline and the piano roll without a restart — and without SettingsWindow having to grow yet
    // another constructor callback to hand down (the "Show timeline" kill switch already needs one,
    // and one wire per preference does not scale). changeListenerCallback dispatches on the source,
    // so a settings write never triggers the theme re-skin and vice versa.
    if (auto* settings = appProperties.getUserSettings())
        settings->addChangeListener(this);
    applyNaturalScrollingPreference();
    applyZoomScrollPreference();

    // Cable colour config. Restored HERE rather than only in AppearanceSettingsTab: that tab is
    // built lazily when the Settings window opens, so leaving it to the tab would mean the canvas
    // ignored the user's saved colours until they went looking for them.
    graphEditor.setCableColourMode(synth::ui::loadCableColourMode(*appProperties.getUserSettings()));
    graphEditor.setCableColourOverrides(synth::ui::loadCableColourOverrides(*appProperties.getUserSettings()));

    // Macro recolour picker's favourites shelf: the same PropertiesFile the timeline ruler's marker
    // colour picker persists to (TimelinePanelComponent::setApplicationProperties ->
    // ruler_.setPropertiesFile), so a favourite saved from one is offered by the other.
    graphEditor.setPropertiesFile(appProperties.getUserSettings());

    // Wavetable browser folder: GraphEditor holds the value so every Wavetable card can seed its
    // browser from it, MainComponent owns the ApplicationProperties round trip — the same split as
    // the cable-colour config above.
    {
        const juce::String saved = appProperties.getUserSettings()->getValue("wavetableFolder", juce::String());
        if (saved.isNotEmpty())
            graphEditor.rememberWavetableFolder(juce::File(saved));
    }
    graphEditor.onWavetableFolderChanged = [this](const juce::File& folder) {
        appProperties.getUserSettings()->setValue("wavetableFolder", folder.getFullPathName());
        appProperties.saveIfNeeded();
    };
}

void MainComponent::configureAiProvider(std::unique_ptr<synth::AIProvider> provider,
                                        synth::AIProviderRegistry registry) {
    if (provider) {
        aiService.setProvider(std::move(provider));
    } else {
        // Load AI provider preference. The persisted id (see AIProviderRegistry) is not a
        // display name — registry.create() falls back to the first registered provider ("ollama")
        // if the saved id is unknown (e.g. stale pre-registry value, or empty).
        //
        // Migration: "aiProvider" is only ever WRITTEN by AISettingsTab::updateSettings(), so most
        // existing installs have never persisted it, even after months of use — its absence alone
        // can't distinguish "brand new install" from "existing user who never opened AI settings".
        // existsAsFile() can: it reflects whether the settings file was already on disk before this
        // launch touched anything (nothing above this point in initialiseCommon(), nor
        // shortcutManager.loadFromProperties()/themeManager->initialise() in the constructor,
        // writes to appProperties — all read-only). See resolveDefaultProviderId() for the pure
        // decision.
        const bool hasExistingSettingsFile = appProperties.getUserSettings()->getFile().existsAsFile();
        const juce::String defaultProviderId = resolveDefaultProviderId(hasExistingSettingsFile);
        juce::String savedProviderId = appProperties.getUserSettings()->getValue("aiProvider", defaultProviderId);

        // Pin the resolved id so every other reader of "aiProvider" (AISettingsTab) agrees with
        // what actually got constructed here, instead of independently re-deriving a default.
        // saveIfNeeded() is required, not optional: without it, a fresh install that resolves to
        // "remote" here only holds that in memory — if the process exits before some OTHER write
        // flushes the file, launch 2 finds a settings file on disk (from this launch's theme/
        // shortcut/panel-visibility writes) with no "aiProvider" key in it, resolves
        // hasExistingSettingsFile=true, and silently reverts a brand new install to "ollama".
        if (!appProperties.getUserSettings()->containsKey("aiProvider")) {
            appProperties.getUserSettings()->setValue("aiProvider", savedProviderId);
            appProperties.saveIfNeeded();
        }

        // Each provider persists its own host under its own key — "ollamaHost" and "remoteHost"
        // must never collide, or switching providers in Settings silently points one of them at
        // the other's address (see AISettingsTab::hostSettingsKeyFor()). An empty remoteHost
        // default lets AIProviderRegistry::createDefault() fall back to
        // synth::branding::kApiBaseUrl.
        const juce::String hostKey = savedProviderId == "remote" ? "remoteHost" : "ollamaHost";
        const juce::String hostDefault =
            savedProviderId == "remote" ? juce::String() : juce::String("http://localhost:11434");
        juce::String savedHost = appProperties.getUserSettings()->getValue(hostKey, hostDefault);

        aiService.setProvider(registry.create(savedProviderId, {savedHost, {}}));
    }

    // ORDERING CONTRACT: aiChatComponent is a member, so its constructor (which calls
    // refreshModels()) already ran BEFORE this body — at that point aiService had no
    // provider, so discovery short-circuited and no model was ever selected. We must
    // refresh again HERE, after setProvider(), or currentModel stays empty and every
    // /api/chat request is rejected by Ollama with HTTP 400 "model is required".
    aiChatComponent.refreshModels();
}

void MainComponent::wireAiChatAndAccount() {
    // Same ORDERING CONTRACT as refreshModels() above: aiChatComponent's constructor read
    // "aiRequestTimeoutMs" before appProperties.setStorageParameters() (called earlier in this
    // body) had pointed it at the real settings file, so that read saw an empty store and fell
    // back to the default. Re-load and re-push now that the file is actually open.
    aiChatComponent.setRequestTimeoutMs(appProperties.getUserSettings()->getIntValue(
        "aiRequestTimeoutMs", synth::AIChatComponent::kDefaultRequestTimeoutMs));

    // Gives AIIntegrationService's outgoing-request context builder a way to read the
    // app's one live TimelineDoc/TransportService — see AIIntegrationService::setTimelineContext().
    // Both outlive aiService (declaration order: timelineDoc, then audioEngine's referent, then
    // aiService), so this pointer never dangles for aiService's lifetime.
    aiService.setTimelineContext(&timelineDoc, &audioEngine.getTransport());
    // The timeline is GA: the AI's timeline/automation authoring surface is on unconditionally
    // from first launch (no Preferences toggle left to react to).
    aiService.setTimelineToolsEnabled(true);

    // The WRITE half. The service only ever holds the doc as const (it is a context reader),
    // and it owns no undo manager for the timeline, so the host supplies the apply path — the same
    // objects every other timeline edit in this class goes through, which is what puts an AI-applied
    // batch on the one shared undo stack alongside the user's own edits. `this` is safe to capture:
    // aiService is a member destroyed with us, and it clears the callback with it.
    // The host builds graph-side tracks (addInstrumentTrack) and wraps such a batch in one
    // graph + timeline + macro undo step; it is declared before aiService, so it outlives it.
    aiService.setTimelineOpsHost(&timelineOpsHost_);
    // An AI edit's new cables into a macro member enter through macro ports, as a dragged cable's do, when the
    // auto-create preference is on; the macro set joins the patch's undo step.
    aiService.setMacroRouting(&graphEditor.getMacros(), [this](const std::function<bool()>& mutation) {
        return graphEditor.getMacroController().applyProgrammaticConnectionChange(
            graphEditor.getAutoCreateMacroPortsOnDragEnabled(), mutation);
    });
    // A request shows the model each track as one line unless it names the track or the selection is in it.
    aiService.setScopeContext(&graphEditor.getMacros(), [this] { return graphEditor.getSelectedNodes(); });
    // An AI edit waits for a project to finish loading, as a canvas edit does (same refusal, same status message).
    aiService.setEditGate([this] { return graphEditor.getLoadReveal().refuseEdit(); });
    // A new song request carries the one selected MIDI clip's notes, so the plan is built around that melody.
    aiService.setGivenMelodySource([this] {
        const auto bpm = audioEngine.getTransport().getPositionSnapshot().bpm;
        return givenMelodyFromSelection(timelineDoc, timelinePanel.getClipSelection(), bpm);
    });
    aiService.setTimelineOpsApplyCallback([this](const juce::var& envelope) {
        return synth::TimelineOps::apply(envelope, timelineDoc, audioEngine.getGraph(), undoManager, &timelineOpsHost_);
    });

    // Wire the panel's account UI up BEFORE attemptSilentSignIn() so the wiring is live for any
    // state changes that arrive from it (sign-in surface for the AI panel).
    aiChatComponent.setAccountService(&accountService);
    aiChatComponent.setShortcutManager(&shortcutManager);
    // The AI panel shows what is selected as chips above its field, and sends it with the next message.
    aiChatComponent.setSelectionProvider([this] {
        return readAISelection(graphEditor, timelinePanel, timelineDoc,
                               synth::ui::beatsPerBarFor(&audioEngine.getTransport()));
    });
    wireAIContextSources(
        aiChatComponent, [this] { return librarySidebar_.get(); }, [this] { showSoundsSearching({}); });
    // "Ask Synthy about this" in the right-click menus opens the panel as the ask-about-selection key does.
    wireAskSynthyMenu(aiChatComponent, shortcutManager, [this] {
        if (!isAiPanelVisible && toggleAiPanelButton.onClick)
            toggleAiPanelButton.onClick();
    });
    // A name in Synthy's reply that is a card, track or clip links to it (hover lights it, click selects it).
    nameLinks_ = wireNameLinks(graphEditor, timelinePanel, timelineDoc, *this,
                               {[this] { ensureCanvasShowing(); },
                                [this] { showBottomDockTab(synth::ui::BottomDockComponent::Tab::Timeline); },
                                [this] {
                                    return aiChatComponent.isVisible()
                                               ? getLocalBounds().withRight(aiChatComponent.getX())
                                               : getLocalBounds();
                                }});
    nameLinks_->point().connect(aiChatComponent); // Point: boxes over the project become chips above the field
    // The AI button's cable pulses while a request is out.
    aiChatComponent.onWaitingChanged = [this](bool waiting) { toggleAiPanelButton.setBusy(waiting); };
    accountService.attemptSilentSignIn();
    if (synth::AccountService::isTestAccountAllowed())
        accountService.signInAsTestAccount(); // test mode's fixed account; refused unless the store is memory-only

    aiService.addListener(this);
    undoManager.setGraphEditor(&graphEditor);
    setWantsKeyboardFocus(true);
}

void MainComponent::wireGraphEditorCallbacks() {
    // ---- Snippets + library collapse state ----
    // GraphEditor owns no file dialogs and the sidebar owns no filesystem access, so
    // MainComponent brokers between them.
    graphEditor.onSaveSnippetRequested = [this] { promptSaveSnippet(); };
    // Auto-arrange gives each timeline track a row, in timeline order.
    graphEditor.trackSourceOrder = [this] {
        std::vector<juce::String> uuids;
        for (const auto& track : timelineDoc.getTracks())
            if (track.bindingUuid.isNotEmpty())
                uuids.push_back(track.bindingUuid);
        return uuids;
    };
    // The Poly pill switches a whole voice graph: it needs the tracks (to tell this track's modules from another's)
    // and somewhere to say what it changed. The toast is a plain child laid out by resized(), raised when shown.
    toast_ = std::make_unique<synth::ToastHost>(*this, [this] {
        return timelinePanel.isVisible() && isParentOf(&timelinePanel)
                   ? getLocalArea(&timelinePanel, timelinePanel.getLocalBounds())
                   : juce::Rectangle<int>();
    });
    // Tab reaches the toast's action while it shows, from any region; the stop is not a region, so the registry's
    // rebuilds keep it (docs/layout/chrome.md#toast).
    focusRegions_.setTransientStop({&toast_->view(), [this] { return toast_->view().hasFocusableAction(); },
                                    [this](juce::Component* from) { toast_->view().focusAction(from); }});
    // A timeline hotkey that changes a setting says what it did (follow, follow mode, snap).
    timelinePanel.onShowMessage = [this](const juce::String& message) {
        toast_->show(synth::ToastSurface::timeline, message);
    };
    // Picking a tool names it in the status bar (the panel decides when: a real change, and the Settings switch on).
    timelinePanel.onToolHint = [this](const juce::String& hint) {
        statusBar.showMessage(hint, synth::ui::toolHintMilliseconds(appProperties.getUserSettings()));
    };
    graphEditor.getPolyChain().trackProvider = [this] {
        std::vector<synth::PolyTrackRef> tracks;
        for (const auto& track : timelineDoc.getTracks())
            if (track.bindingUuid.isNotEmpty())
                tracks.push_back({track.bindingUuid, track.name});
        return tracks;
    };
    // A Poly click moves state no doc notification reports; the track headers' Mono | Poly switch re-reads it.
    graphEditor.getPolyChain().onVoiceGraphChanged = [this] {
        for (int i = 0; i < timelinePanel.getTrackHeaderCount(); ++i)
            if (auto* header = timelinePanel.getTrackHeaderAt(i))
                header->refreshFromDoc();
    };
    graphEditor.getPolyChain().showToast = [this](const juce::String& message, const juce::String& actionLabel,
                                                  std::function<void()> action, const juce::String& actionTooltip) {
        toast_->show(synth::ToastSurface::canvas, message, actionLabel, std::move(action), actionTooltip);
    };
    // Macros: GraphEditor owns no status bar — see onStatusMessage's own comment.
    graphEditor.onStatusMessage = [this](const juce::String& msg) { statusBar.showMessage(msg); };
    // A cable that cannot land says why in a toast over the canvas, where the cursor is, not in the status bar.
    graphEditor.onDropRefused = [this](const juce::String& reason) {
        toast_->show(synth::ToastSurface::canvas, reason, {}, {}, {}, synth::ui::ToastComponent::Severity::error);
    };
    // The canvas/module menus' "Make Channel" and "Duplicate into Channel" route here so their ONE
    // undo step also covers the timeline and runs the reconcile pass.
    graphEditor.onMakeChannelRequested = [this](juce::AudioProcessorGraph::NodeID source) {
        makeChannelForNode(source);
    };
    graphEditor.onDuplicateIntoChannelRequested = [this](juce::AudioProcessorGraph::NodeID nodeId,
                                                         const juce::String& macroId) {
        duplicateIntoChannel(nodeId, macroId);
    };
    // Deleting a macro a track plays asks whether the track goes too (MainComponentMacroDelete.cpp).
    graphEditor.getMacroController().onDeleteMacrosRequested = [this](const std::vector<juce::String>& macroIds,
                                                                      bool wholeSelection) {
        return deleteMacrosOfTracks(macroIds, wholeSelection);
    };
    // The channel macro's own right-click "Save Track as Preset.../Set as Default Track Preset" —
    // see handleMacroTrackPresetAction's own comment for why this resolves to the track-header path
    // for a track's channel and to the bus path (MainComponentTrackPresets.cpp) for a bus macro,
    // which has no track header of its own (see docs/mixer/track-presets.md).
    graphEditor.onTrackPresetMenuAction = [this](const juce::String& macroId, bool setAsDefault) {
        handleMacroTrackPresetAction(macroId, setAsDefault);
    };
    // Right-click-any-knob -> the automation lane editor. Mirrors onSaveSnippetRequested's
    // shape exactly — GraphEditor owns no TimelineDoc, so it hands the (nodeId, paramId) pair back
    // to the one component that owns both the doc and the graph.
    graphEditor.onAutomateParameterRequested = [this](juce::AudioProcessorGraph::NodeID nodeId,
                                                      const juce::String& paramId) {
        automateParameter(nodeId, paramId);
    };
    // The mod dot's panel removes a source through the timeline's own Remove modulator, and shows one in the timeline.
    graphEditor.getModDot().host.removeModulator = [this](const synth::ui::ModulatorInfo& modulator) {
        removeModulator(modulator);
    };
    graphEditor.getModDot().host.appProperties = &appProperties;
    graphEditor.getModDot().host.revealModulator = [this](const synth::ui::ModulatorInfo& modulator) {
        revealModulatorInTimeline(modulator);
    };
    // Hosted-plugin cards resolve their layout against this store; the member outlives graphEditor.
    graphEditor.setPluginCardLayoutStore(&pluginCardLayoutStore);
    // Built-in cards resolve their per-type default against this store, and a default written from the
    // layout editor re-lays out every card of that type.
    moduleCardLayoutBinding_ = std::make_unique<synth::ModuleCardLayoutBinding>(graphEditor, moduleCardLayoutStore);
    // A Drum Kit card's "Drum machine" button: enabled while a track plays the kit; the press shows the Timeline.
    graphEditor.drumKit.openSoundPacks = [this] { launchSettingsWindow("Sound packs"); };
    graphEditor.drumKit.findInSounds = [this](const juce::String& query) { showSoundsSearching(query); };
    graphEditor.drumKit.hasTrack = [this](juce::AudioProcessorGraph::NodeID id) {
        return trackPlayingNode(id).isValid();
    };
    graphEditor.drumKit.openDrumMachine = [this](juce::AudioProcessorGraph::NodeID id) { openDrumMachineForKit(id); };
    graphEditor.drumKit.confirmHidePad = [this](juce::AudioProcessorGraph::NodeID id, int note,
                                                const juce::String& name, std::function<void()> proceed) {
        const int hits = synth::ui::drumHitsOnNote(timelineDoc, note, [this, id](synth::TrackId track) {
            const auto* node = trackModuleNode(track);
            return node != nullptr && node->nodeID == id;
        });
        synth::ui::askBeforeHidingDrum(*this, appProperties, name, hits, std::move(proceed));
    };
    // A hosted-plugin card's "Open Editor" button. Mirrors onAutomateParameterRequested's
    // shape — GraphEditor owns neither the module lookup nor the window manager.
    graphEditor.onOpenPluginEditorRequested = [this](juce::AudioProcessorGraph::NodeID nodeId) {
        if (auto* node = audioEngine.getGraph().getNodeForId(nodeId))
            if (auto* hostedPlugin = dynamic_cast<synth::HostedPluginModule*>(node->getProcessor()))
                pluginWindowManager.openEditorFor(hostedPlugin, nodeId);
    };
    // "Add by moving a control in the plugin": the card turns the mode on or off and the window shows or hides its
    // tab; Done, Esc or closing the window turn it off on the card, which then hides the tab the same way.
    graphEditor.onPluginAddingControlsChanged = [this](juce::AudioProcessorGraph::NodeID nodeId, bool on) {
        pluginWindowManager.setAddingControls(nodeId, on);
    };
    pluginWindowManager.onAddingControlsEnded = [this](juce::AudioProcessorGraph::NodeID nodeId) {
        graphEditor.endPluginAddingControls(nodeId);
        pluginWindowManager.setAddingControls(nodeId, false); // also when the node has no card to answer
    };
    // Module-card right-click MIDI Learn -- all three forward to the one collaborator that owns
    // RemoteEngine/midiRemoteDoc access; see MidiLearnController.h.
    graphEditor.onQueryMidiMappingsForNode = [this](juce::AudioProcessorGraph::NodeID nodeId) {
        return midiLearnController_.queryMappings(nodeId);
    };
    // The marker beside a knob whose parameter has an automation lane: the card asks once per tick.
    graphEditor.onQueryAutomatedParamsForNode = [this](juce::AudioProcessorGraph::NodeID nodeId) {
        auto* node = audioEngine.getGraph().getNodeForId(nodeId);
        return node != nullptr ? timelineDoc.automatedParamIds(node->properties["uuid"].toString())
                               : std::set<juce::String>();
    };
    graphEditor.onMidiLearnRequested = [this](juce::AudioProcessorGraph::NodeID nodeId, const juce::String& paramId) {
        midiLearnController_.arm(nodeId, paramId);
    };
    graphEditor.onMidiForgetRequested = [this](juce::AudioProcessorGraph::NodeID nodeId, const juce::String& paramId) {
        midiLearnController_.forget(nodeId, paramId);
    };
    // "Replace with..." keeps a module's MIDI Remote mappings -- setMidiRemoteProjectDocForUndo
    // folds midiRemoteDoc's own before/after JSON into replaceModule()'s undo transaction,
    // onModuleReplaced does the actual retarget (inside that same transaction), and
    // onMidiRemoteDocRestored republishes to the engine after an undo/redo of it, exactly like
    // every other MidiLearnController mutation (see
    // docs/control/midi-remote.md#replace-and-duplicate).
    graphEditor.setMidiRemoteProjectDocForUndo(&midiRemoteDoc);
    graphEditor.onModuleReplaced = [this](const juce::String& oldNodeUuid,
                                          juce::AudioProcessorGraph::NodeID newNodeId) {
        midiLearnController_.retargetNode(oldNodeUuid, newNodeId);
    };
    // "Replace with..." lists the scanned plugins beside the module types, the same list the library shows.
    graphEditor.installedPluginsProvider = [this] { return getPluginScanService().getKnownPluginIdentities(); };
    graphEditor.onMidiRemoteDocRestored = [this] { midiLearnController_.publishAssignments(); };
    // "Edit MIDI assignment..." -- open the dock (ensureBottomDockOpen(), same "open before reveal"
    // shape as trackChannelLink_.setMixerRevealHook() above) before asking the panel to select the
    // assignment; a closed dock has nothing on screen to select into yet.
    graphEditor.onEditMidiAssignmentRequested = [this](juce::AudioProcessorGraph::NodeID nodeId,
                                                       const juce::String& paramId) {
        auto* node = audioEngine.getGraph().getNodeForId(nodeId);
        const juce::String nodeUuid = node != nullptr ? node->properties["uuid"].toString() : juce::String();
        if (nodeUuid.isEmpty())
            return;
        ensureDockOpenFor(synth::ui::BottomDockComponent::Tab::MidiRemote);
        bottomDock.selectMidiRemoteAssignment(nodeUuid, paramId);
    };
    graphEditor.snippetProvider = [this](const juce::String& name) -> juce::var {
        return synth::SnippetManager::loadSnippet(
            synth::SnippetManager::fileForName(synth::SnippetManager::getDefaultSnippetsDirectory(), name));
    };
    moduleLibrary.onSnippetDeleteRequested = [this](const juce::String& name) {
        if (synth::SnippetManager::deleteSnippet(synth::SnippetManager::getDefaultSnippetsDirectory(), name)) {
            refreshSnippetLibrary();
            statusBar.showMessage("Deleted snippet \"" + name + "\"");
        }
    };
    // The chooser is a member, so closing the window cancels a pending dialog before these callbacks could outlive it.
    moduleLibrary.onSnippetExportRequested = [this](const juce::String& name) {
        synth::requestSnippetExport(fileChooser, name,
                                    [this](const juce::String& text) { statusBar.showMessage(text); });
    };
    moduleLibrary.onSnippetImportRequested = [this] {
        synth::requestSnippetImport(
            fileChooser, [this](const juce::String& text) { statusBar.showMessage(text); },
            [this] { refreshSnippetLibrary(); });
    };
    moduleLibrary.onCollapseStateChanged = [this] {
        appProperties.getUserSettings()->setValue("libraryCollapsedSections",
                                                  moduleLibrary.getCollapsedSections().joinIntoString("\n"));
        appProperties.saveIfNeeded();
    };
    moduleLibrary.setCollapsedSections(juce::StringArray::fromLines(
        appProperties.getUserSettings()->getValue("libraryCollapsedSections", juce::String())));
    refreshSnippetLibrary();
}

void MainComponent::wirePluginScanAndRecents() {
    // ---- Hosted plugins -----------------------------------------------------------
    // Restore the saved scan list, install it as the process-wide identity resolver, and wire the
    // two sidebar callbacks. Nothing here starts a scan: scanning launches child processes and is
    // only ever done because the user asked (and never at all in a hosted build — see
    // startPluginScan). The list IS needed in a hosted build, because a DAW session that hosts a
    // plugin still has to resolve its identity to something.
    auto* pluginBackend = dynamic_cast<synth::DefaultHostedPluginBackend*>(&synth::HostedPluginBackend::getDefault());
    if (ownedAudioEngine == nullptr && pluginBackend != nullptr && pluginBackend->getScanService() != nullptr) {
        // The plugin path with a resolver already installed: it is AgentSynthAudioProcessor's, and
        // it outlives this editor (a host closes and reopens the window freely). Adopt it instead of
        // installing ours over it — replacing it would leave the session with a resolver that dies
        // with the window, which is the bug this branch exists to prevent.
        activeScanService = pluginBackend->getScanService();
    } else {
        if (auto savedScanList = juce::parseXML(appProperties.getUserSettings()->getValue(kPluginScanListKey)))
            pluginScanService.loadFromXml(*savedScanList);
        if (pluginBackend != nullptr)
            pluginBackend->setScanService(&pluginScanService);
    }
    if (auto savedRecentProjects = juce::parseXML(appProperties.getUserSettings()->getValue(kRecentProjectsKey)))
        recentProjects.loadFromXml(*savedRecentProjects);

    // Whichever scan service ended up active above (ours, or the plugin path's adopted one),
    // register on it so pluginScanCompleted() fires for every real scan — the manual "Scan for
    // plugins..." row below, and maybeStartEagerPluginScan() (called by Main.cpp, never from here).
    getPluginScanService().addListener(this);

    moduleLibrary.onScanPluginsRequested = [this] { startPluginScan(); };
    moduleLibrary.onPluginActivated = [this](const synth::PluginIdentity& identity) {
        ensureCanvasShowing();
        graphEditor.addHostedPluginAtCanvasPosition(identity, graphEditor.getViewportCentreInCanvasSpace());
    };
    // Enter-to-insert on a keyboard-focused Module/Snippet row — the click-to-add path those two
    // row kinds otherwise lack (mouseDown starts a drag for them immediately; see
    // ModuleLibraryComponent's own comment on onModuleActivated/onSnippetActivated). Both land at
    // the viewport centre, mirroring onPluginActivated above and the "drop with no cursor position"
    // fallback GraphEditor::itemDropped already uses. With exactly one card selected, a module goes right after that
    // card instead, the cards after it making room (synth::insertModuleAfterSelectedCard).
    moduleLibrary.onModuleActivated = [this](const juce::String& name) {
        ensureCanvasShowing();
        if (!synth::insertModuleAfterSelectedCard(graphEditor, name))
            graphEditor.addModuleAtCanvasPosition(name, graphEditor.getViewportCentreInCanvasSpace(), {});
    };
    moduleLibrary.onSnippetActivated = [this](const juce::String& name) {
        if (!graphEditor.snippetProvider)
            return;
        auto snippet = graphEditor.snippetProvider(name);
        if (!snippet.isObject())
            return;
        ensureCanvasShowing();
        graphEditor.insertSnippetAt(snippet, graphEditor.getViewportCentreInCanvasSpace());
    };
    refreshPluginLibrary();
}

void MainComponent::wireCommandsAndShortcuts() {
    // Register commands for the macOS native menu bar (Edit→Undo shows Cmd+Z).
    // Do NOT add commandManager.getKeyMappings() as a KeyListener — it intercepts
    // keys like Cmd+Shift+Z and silently fails to invoke the command, preventing
    // our keyPressed() fallback from running. All key dispatch goes through keyPressed().
    commandManager.registerAllCommandsForTarget(this);
    commandManager.setFirstCommandTarget(this);
    shortcutManager.onBindingsChanged = [this] { updateCommandShortcuts(); };
    startTimerHz(10);
}

// Wires synth::midi::RemoteEngine to the AudioEngine seam and primes it with whatever controller
// profiles and project assignments already exist. Called right after wireCommandsAndShortcuts()
// above (commandManager must exist — the action invoker dispatches through it) and deliberately
// BEFORE initialiseAudioEngine() below: that function returns early in Hosted mode (only the
// app-only welcome screen/focus regions depend on it), and MIDI Remote must still wire up for a
// hosted plugin (hostSourceKey exists exactly for that case; see
// docs/control/midi-remote.md#the-plugin-build-vst3au-inside-a-host's).
//
// Only the sink install and the Hosted source key (hostSourceKey(), via
// midiLearnController_.refreshSources() below) belong here. Opening the saved profiles' standalone
// devices depends on the real AudioEngine being up (its MIDI input list means nothing before
// audioEngine.initialise() has run) — that half is openMidiRemoteDevices() below, called from
// initialiseAudioEngine() itself once the engine is actually up (see that function's own comment
// for why it isn't simply "after initialiseAudioEngine() returns").
void MainComponent::wireMidiRemoteEngine() {
    applyMidiRemotePreferences(); // the Preferences group's default takeover + badge switch
    remoteEngine.setActionInvoker(&remoteActionInvoker_);
    remoteEngine.setActionCommandLookup(
        [](const juce::String& actionId) { return AppCommands::getCommandForAction(actionId); });
    // Resolves masterVolume to the SAME juce::AudioParameterFloat* the mixer's own master fader
    // binds (MixerMasterColumn::setNodeId) -- Core must not include MasterModule.h, so this lookup
    // lives here instead (see docs/control/midi-remote.md#continuous-targets).
    remoteEngine.setContinuousParameterLookup(
        [](juce::AudioProcessorGraph& graph, synth::ContinuousTargetKind kind) -> juce::AudioProcessorParameter* {
            if (kind != synth::ContinuousTargetKind::masterVolume)
                return nullptr;
            auto* masterNode = synth::findMasterNode(graph);
            auto* master = masterNode != nullptr ? dynamic_cast<MasterModule*>(masterNode->getProcessor()) : nullptr;
            if (master == nullptr)
                return nullptr;
            for (auto* param : master->getParameters())
                if (auto* floatParam = dynamic_cast<juce::AudioParameterFloat*>(param);
                    floatParam != nullptr && floatParam->paramID == "gain")
                    return floatParam;
            return nullptr;
        });
    // The engine yields exactly as a second mouse would while a real gesture already holds the
    // same parameter (docs/control/midi-remote.md#how-does-a-hardware-value-reach-a-parameter) —
    // GestureClaims::isClaimed is already exactly the audio-visible predicate AutomationApplier itself consults, so no
    // new plumbing is needed here.
    remoteEngine.setParameterClaimedPredicate([this](const juce::AudioProcessorParameter* param) {
        return automationRecorder.getAudioState().claims.isClaimed(param);
    });
    // A hosted plugin has no MIDI output of its own to send through, so feedback is a
    // standalone-only feature -- remoteEngine's feedbackSink_ stays null there and drain()'s
    // feedback pass is a no-op (see docs/control/midi-remote.md#controller-feedback).
    if (!audioEngine.isHosted())
        remoteEngine.setFeedbackSink(&remoteFeedbackOutputs_);
    // Same standalone-only reasoning -- Hosted has no hardware MIDI output to send a handshake
    // through either (see docs/control/midi-remote-device-handshake.md#device-handshake).
    if (!audioEngine.isHosted())
        midiLearnController_.setHandshakeFeedbackSink(remoteFeedbackOutputs_);

    // Profiles are loaded once by MidiLearnController's own construction (a member declared right
    // after remoteEngine, so it is already alive here) -- this just republishes that same load.
    const auto& profiles = midiLearnController_.getProfiles();
    remoteEngine.setProfiles(profiles);
    remoteEngine.setAssignments(midiRemoteDoc.assignments);

    // Opening the standalone devices cannot happen here: the AudioEngine hasn't been initialise()'d
    // yet at this point, so its MIDI input list is meaningless. That half lives in
    // openMidiRemoteDevices() (below), called once the engine is actually up. refreshSources()
    // below does exactly what that early code did for Hosted mode (empty
    // getOpenMidiInputIdentifiers() + hostSourceKey()), and is the same seam
    // openMidiRemoteDevices() calls again once Standalone's real devices are open.
    midiLearnController_.refreshSources();

    // The priming above only ever primes Hosted's fixed source (or, in Standalone, whatever
    // openMidiRemoteDevices() has opened by the time it runs). A device ticked in the Audio tab (or
    // one that reappears after a reconnect) afterwards needs the SAME re-registration --
    // AudioEngine::reconcileMidiInputs() (changeListenerCallback) decides WHICH devices end up
    // open, and refreshSources() just republishes the resulting set through the identical
    // getOpenMidiInputIdentifiers -> RemoteEngine::setSources() path used above. A no-op assignment
    // in Hosted mode: the callback that would invoke it can structurally never fire there
    // (changeListenerCallback's own isHosted() guard) -- cleared in MainComponent's destructor
    // beside onDeviceStateChanged.
    //
    // refreshSources() alone only fixes MIDI Learn actually hearing the device -- it never tells
    // the panel. MidiRemotePanelComponent::rebuildFromProfiles() computes each Controllers-list
    // row's present/absent state from audioEngine.getOpenMidiInputIdentifiers() at rebuild time, so
    // a device that newly opens while the panel tab is already showing would stay greyed until
    // BottomDockComponent::applyTabVisibility()'s tab-switch-in catch-up ran it.
    // scheduleLiveRefresh() is the same deferred/coalesced entry point
    // midiLearnController_.onChanged below uses, so this reuses that seam rather than adding a
    // second seam.
    audioEngine.onMidiDevicesChanged = [this] {
        midiLearnController_.refreshSources();
        bottomDock.getMidiRemotePanel().scheduleLiveRefresh();
        // Device set changed: cached MIDI outputs are stale, and every mapped parameter re-announces its value.
        remoteFeedbackOutputs_.closeAll();
        audioSettingsSource_.applySavedMidiClock(true); // a synth that was off when saved may be back
        remoteEngine.resendFeedback();
        timelinePanel.getRoutingPane().refresh(); // its Input row says whether the track's device is connected
    };

    // The mixer panel and transport bar are plain MainComponent members, already fully constructed
    // by the time any constructor-body wiring function runs (member-init order, not this function's
    // own call order) -- so it's safe to hand MidiLearnController their addresses here regardless
    // of whether bottomDock/timelinePanel have run their own configure() yet. See
    // MidiLearnController::setMixerPanel()/setTransportBar()'s own doc comment for why this exists:
    // GraphEditor::setMidiLearnArmed() only reaches the canvas card, not the mixer column or the
    // transport bar's own breathing outline for the SAME/an action target.
    midiLearnController_.setMixerPanel(&bottomDock.getMixerPanel());
    midiLearnController_.setTransportBar(&timelinePanel.getTransportBar());
    midiLearnController_.setPickOverlayHost(this); // The pick-target overlay covers canvas, dock and transport
    midiLearnController_.setPickPassThrough(bottomDock.getTabButtons());
    bottomDock.onActiveTabChanged = [this] {
        midiLearnController_.refreshPickTarget();
        fitMixerHostToSections(); // a no-op unless the tab that just became active is the Mixer
        // Rebuilds and layout the switch queued land after this call; re-measure once they have.
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] {
            if (safe != nullptr)
                safe->midiLearnController_.refreshPickTarget();
        });
    };

    // Same "wire it once everything it needs is alive" reasoning as the two calls above -- the MIDI
    // Remote panel needs remoteEngine/midiLearnController_/midiRemoteDoc, none of which exist yet
    // at BottomDockComponent's own construction time (see BottomDockComponent::
    // configureMidiRemote()'s doc comment).
    bottomDock.configureMidiRemote(audioEngine, remoteEngine, midiLearnController_, midiRemoteDoc, graphEditor);
    bottomDock.getMidiRemotePanel().onLocateNode = [this](const juce::String& nodeUuid) {
        selectNodeInGraph(nodeUuid);
    };
    // Plain text, same as every other MIDI Remote status line -- there is no "MIDI Remote:" prefix
    // convention to match here (see docs/control/midi-remote.md#pages).
    bottomDock.getMidiRemotePanel().onStatusMessage = [this](const juce::String& message) {
        statusBar.showMessage(message);
    };

    // Keep the panel live while it's open, not just on its own tab-switch-in --
    // MidiLearnController::onChanged fires after every mutation that changes what the panel shows
    // (see its own doc comment), so wiring it here covers Learn/Forget/Undo/Redo/a panel-side
    // profile edit without a callback per mutation site. midiLearnController_ is declared after
    // bottomDock in MainComponent.h, so it destructs first -- this lambda's `this` capture never
    // outlives bottomDock.
    midiLearnController_.onChanged = [this] { bottomDock.getMidiRemotePanel().scheduleLiveRefresh(); };

    // Transport-bar right-click MIDI Learn -- action targets, so these three forward to
    // MidiLearnController's action-keyed overloads rather than GraphEditor's node-keyed ones (see
    // this function's own graphEditor.onMidiLearnRequested sibling in wireGraphEditorCallbacks()).
    auto& transportBar = timelinePanel.getTransportBar();
    transportBar.onQueryMidiMappingsForActions = [this] { return midiLearnController_.queryActionMappings(); };
    transportBar.onMidiLearnRequested = [this](const juce::String& actionId) {
        midiLearnController_.armAction(actionId);
    };
    transportBar.onMidiForgetRequested = [this](const juce::String& actionId) {
        midiLearnController_.forgetAction(actionId);
    };

    // Mixer column Solo right-click MIDI Learn -- a nodeCommand target, so these three forward to
    // MidiLearnController's node-command-keyed overloads (mirrors the transport-bar action wiring
    // immediately above; unlike a parameter target, Solo has no GraphEditor::onMidiLearnRequested
    // sibling to reuse -- see MixerColumnMidiLearn.cpp).
    auto& mixerPanel = bottomDock.getMixerPanel();
    mixerPanel.onQuerySoloMidiMapping = [this](juce::AudioProcessorGraph::NodeID nodeId) -> juce::String {
        const auto mappings = midiLearnController_.queryNodeCommandMappings(nodeId);
        const auto found = mappings.find(synth::NodeCommandKind::toggleSolo);
        return found != mappings.end() ? found->second : juce::String();
    };
    mixerPanel.onSoloMidiLearnRequested = [this](juce::AudioProcessorGraph::NodeID nodeId) {
        midiLearnController_.armNodeCommand(nodeId, synth::NodeCommandKind::toggleSolo);
    };
    mixerPanel.onSoloMidiForgetRequested = [this](juce::AudioProcessorGraph::NodeID nodeId) {
        midiLearnController_.forgetNodeCommand(nodeId, synth::NodeCommandKind::toggleSolo);
    };
    // A send drag-reorder swaps any MIDI Learn mapping on the moved slots too, in the SAME undo
    // step -- moveSendRow needs the live doc to fold its own MidiRemoteSnapshotAction in, and the
    // same republish every other doc_ mutator here calls after touching it (see
    // docs/mixer/sends-and-buses.md#reordering-sends).
    mixerPanel.setMidiRemoteDoc(&midiRemoteDoc);
    mixerPanel.onPublishMidiRemoteAssignments = [this] { midiLearnController_.publishAssignments(); };
    // Re-syncs the mixer column's M/S visuals -- and, if the "both places" mirror
    // (docs/mixer/panel.md) is open, its columns too -- after a hardware press flips solo outside
    // any column's own click. See MixerColumnComponent::toggleSoloed's callers for why nothing else
    // does this (MixerColumnMidiLearn.cpp / RemoteActionInvokerImpl's own comment).
    remoteActionInvoker_.onNodeCommandApplied = [this](juce::AudioProcessorGraph::NodeID) {
        bottomDock.refreshLiveMixerVisualsEverywhere();
    };

    // Installed last: nothing may reach the sink before it has profiles/assignments and at least a
    // placeholder source set (Hosted's real hostSourceKey(), or Standalone's still-empty set until
    // openMidiRemoteDevices() below republishes it once the engine is up -- no message can arrive
    // on a Standalone source before its device is open anyway, so an empty interim set is safe).
    wireControlSurfaces(); // installs the RemoteSinkRouter as the sink, in remoteEngine's place
}

// The standalone-only continuation of wireMidiRemoteEngine() above -- opening the saved controller
// profiles' devices and re-publishing the engine's real open-input set to RemoteEngine both need a
// live AudioEngine (its MIDI input list is meaningless before audioEngine.initialise() has run), so
// this cannot run any earlier than initialiseAudioEngine() actually bringing the engine up. Called
// from there (see that function's own comment on why), never from initialiseCommon() directly --
// Hosted mode never reaches this at all: initialiseAudioEngine() returns before calling it, and
// openMidiDevicesForRemote/getOpenMidiInputIdentifiers are no-ops/empty for Hosted regardless.
void MainComponent::openMidiRemoteDevices() {
    // Test-only: proves this really ran with the engine already up (MainComponentMidiRemoteStartupTests.cpp)
    // without depending on real MIDI hardware -- isReceivingDeviceCallbacks() flips true inside
    // AudioEngine::initialiseDevices(), which audioEngine.initialise() (this function's one caller's
    // precondition) has always already run by the time we get here.
    midiRemoteDevicesOpenedAfterEngineUp_ = audioEngine.isReceivingDeviceCallbacks();

    std::vector<juce::String> deviceNames;
    const auto& profiles = midiLearnController_.getProfiles();
    deviceNames.reserve(profiles.size());
    for (const auto& profile : profiles)
        if (!profile.isVirtual())
            deviceNames.push_back(profile.input.name);
    if (!synth::isAutomationLaunch(juce::JUCEApplicationBase::getCommandLineParameterArray()))
        audioEngine.openMidiDevicesForRemote(deviceNames);

    // Same seam wireMidiRemoteEngine() primed with Hosted's placeholder source above, and the one
    // AudioEngine::onMidiDevicesChanged (wired there too) re-runs on every later device-list
    // change -- this is just the first real Standalone publish, now that the engine actually knows
    // what's open.
    midiLearnController_.refreshSources();
}

// Returns false exactly where initialiseCommon() used to `return;` early on the plugin path
// (ownedAudioEngine == nullptr) — the caller mirrors that with `if (!initialiseAudioEngine())
// return;`. True means the rest of initialiseCommon() (welcome screen, focus regions) still runs.
// Also the one caller of openMidiRemoteDevices() -- called from INSIDE the engine-lifecycle block
// below, right after audioEngine.initialise() itself, rather than from initialiseCommon() after
// this function returns. The permission-request branch below defers audioEngine.initialise() into
// an async callback (real on macOS, where mic access needs a runtime prompt even though MIDI input
// doesn't touch it -- juce::RuntimePermissions::recordAudio still gates initialiseDevices()'s whole
// device-open pass) — this function returns `true` immediately regardless of whether that callback
// has fired yet, so a call site after `if (!initialiseAudioEngine()) return;` would still run
// before the engine is up on that branch, reintroducing the exact bug this split fixes. Calling it
// at the tail of BOTH branches below, right after audioEngine.initialise(), is what keeps
// openMidiRemoteDevices()'s own "the engine is up by the time this runs" contract true regardless
// of which branch (or how late the async one) actually runs it.
bool MainComponent::initialiseAudioEngine() {
    // An automation launch must never open a device (or the saved one), so it also must never touch
    // the "audioDeviceState" key below -- reading OR writing it. Computed once, up front, so both
    // the saved-state block and the initialise()-branch choice further down share the same answer;
    // harmless to compute on the Hosted (plugin) path too, where it is unused.
    const bool noAudioDevice =
        synth::isNoAudioDeviceLaunch(juce::JUCEApplicationBase::getCommandLineParameterArray(),
                                     juce::SystemStats::getEnvironmentVariable(synth::kNoAudioDeviceEnvVar, {}));

    // A dev/verification launch can silence the metronome click without closing the device (--mute-metronome).
    audioEngine.getMetronome().setMuted(
        synth::isMuteMetronomeRequested(juce::JUCEApplicationBase::getCommandLineParameterArray(),
                                        juce::SystemStats::getEnvironmentVariable(synth::kMuteMetronomeEnvVar, {})));
    // Settings > Audio's Render cores, before the device first starts so its first block can use the workers.
    audioSettingsSource_.applySavedAudioSettings();

    // Audio device state. Guarded the same way the engine-lifecycle block below is: on the plugin
    // path the host owns the device (there is not even an Audio tab), so this app's settings file
    // has no say over it.
    //
    // ORDERING CONTRACT: both halves must be in place BEFORE audioEngine.initialise() below — the
    // saved state because initialise() is what restores it, the callback because opening a device
    // can itself broadcast a change. MainComponent owns the ApplicationProperties round trip and
    // the engine owns the device: Core never reads or writes settings.
    if (ownedAudioEngine != nullptr) {
        if (noAudioDevice) {
            // The stored "audioDeviceState" key is read ONLY when it is a Silent-typed DEVICESETUP (a test scenario
            // wrote it, see Tools/ui-verify audio_settings.py); the user's real device state is never read into this
            // launch, and the key is never overwritten: onDeviceStateChanged (installed below regardless: the silent
            // device really opens and broadcasts) skips the write itself, so the next normal launch still restores
            // the user's real device.
            audioEngine.setSilentAudioDevice(true);
            const juce::String silentXml =
                appProperties.getUserSettings()->getValue("audioDeviceState", juce::String());
            if (silentXml.isNotEmpty())
                if (auto parsed = juce::parseXML(silentXml);
                    parsed != nullptr && parsed->hasTagName("DEVICESETUP") &&
                    parsed->getStringAttribute("deviceType") == synth::SilentAudioIODevice::kTypeName)
                    audioEngine.setSilentDeviceState(std::move(parsed));
            DBG("Silent audio device (--no-audio-device / AGENTSYNTH_NO_AUDIO_DEVICE)");
        } else {
            const juce::String savedDeviceXml =
                appProperties.getUserSettings()->getValue("audioDeviceState", juce::String());
            if (savedDeviceXml.isNotEmpty()) {
                if (auto parsed = juce::parseXML(savedDeviceXml))
                    audioEngine.setSavedDeviceState(std::move(parsed));
            }
        }

        // The input layout (pairs and names per interface) lives in its own key, apart from "audioDeviceState": that
        // state is cleaned of inputs that are not in use, this one is never pruned.
        auto& inputLayout = audioEngine.getInputLayoutStore();
        inputLayout.loadJson(appProperties.getUserSettings()->getValue("audioInputLayout", juce::String()));
        // A track's named input resolves against the open interface and its layout, so either changing moves what the
        // track monitors and records from. Only a doc with a named input has anything to republish.
        const auto republishNamedInputs = [this] {
            for (const auto& track : timelineDoc.getTracks())
                if (track.audioInput.kind == synth::AudioInputChoice::Kind::Device &&
                    track.audioInput.inputName.isNotEmpty()) {
                    audioEngine.publishTimeline(timelineDoc);
                    break;
                }
            timelinePanel.refreshRoutingPane();
        };
        inputLayout.onChange = [this, republishNamedInputs] {
            appProperties.getUserSettings()->setValue("audioInputLayout", audioEngine.getInputLayoutStore().toJson());
            appProperties.saveIfNeeded();
            republishNamedInputs();
        };

        audioEngine.onDeviceStateChanged = [this, republishNamedInputs](std::unique_ptr<juce::XmlElement> state) {
            audioEngine.noteOpenInterface();
            republishNamedInputs();
            // BEFORE the null check below: a device change that JUCE does not consider
            // an explicit setup still changes how many input channels exist, and the Audio Input
            // card's jacks (plus any cable on a jack that just vanished) have to follow it.
            graphEditor.refreshIoModulesAfterDeviceChange();

            // Same reasoning for the Audio Output card's destination line
            // (docs/layout/module-card.md): a device/rate/channel change is exactly what it reflects,
            // and it must not wait for a repaint that has no other reason to happen.
            graphEditor.refreshOutputDeviceInfo();
            // An audio track's Input row names the device and says which inputs are on ("Turn on its inputs"
            // lands here too), so the routing pane re-reads it.
            timelinePanel.refreshRoutingPane();

            // Null until the user has explicitly chosen a device setup — see the declaration of
            // onDeviceStateChanged. Persisting nothing then is the point: the absent key is what
            // keeps the next launch on the inputs-off defaults.
            if (state == nullptr || audioEngine.usesSilentAudioDevice())
                return;
            audioEngine.rememberOpenDeviceSettings();
            appProperties.getUserSettings()->setValue("audioDeviceState",
                                                      state->toString(juce::XmlElement::TextFormat().singleLine()));
            appProperties.saveIfNeeded();
        };
    }

    // Output-card identity treatment: installed unconditionally (both Standalone and Hosted use
    // it — computeOutputDeviceInfoText() branches on AudioEngine::isHosted() itself), then primed
    // once below so the card is populated at startup rather than waiting for the first device
    // change, which on a fresh install may never come (see onDeviceStateChanged's own comment
    // about staying null until the user explicitly touches the Audio tab).
    graphEditor.setOutputDeviceInfoProvider([this] { return computeOutputDeviceInfoText(); });

    // Also installed unconditionally, same reasoning: on the Hosted path (ownedAudioEngine ==
    // nullptr) the processor -- not this MainComponent -- calls audioEngine.shutdown(), and nothing
    // enforces that it only does so after this MainComponent (and the parameter attachments its
    // GraphEditor's ModuleComponents hold) has already been destroyed. Wiring the hook here, rather
    // than only inside the `ownedAudioEngine != nullptr` block below, is what closes that gap --
    // detachAllModuleComponents() runs before shutdown() frees the graph's nodes/parameters no
    // matter which path called shutdown().
    audioEngine.onBeforeShutdown = [this] { graphEditor.detachAllModuleComponents(); };

    // Engine lifecycle is the owner's job. On the plugin path the processor already called
    // initialise() (and will call shutdown()), and its graph may already hold host-restored
    // state — re-initialising here would overwrite the user's session with the default patch.
    if (ownedAudioEngine == nullptr) {
        // Plugin path: the graph already holds the host-restored session, whose modules each carry
        // their own saved dualIO value. Forcing the preference over that would rewrite the user's
        // session, which is exactly what restoring state is supposed to avoid.
        graphEditor.updateComponents();
        graphEditor.refreshOutputDeviceInfo();
        return false;
    }

    // One shared startup sequence for both branches below, as a local lambda rather than a new
    // member or free helper -- MainComponent.h is already at its 1,000-line cap. The point of
    // sharing it: a denied permission must still call audioEngine.initialise(), since output never
    // needs the mic. A denial reaches the exact same sequence as a grant -- the only difference is
    // that AudioInputModule then renders silence for a device it was never allowed to open.
    auto bringUpEngine = [this] {
        audioEngine.initialise();
        // This is the app-startup default document -- there is no "restore last session" feature
        // (see docs/architecture/project-bundle.md), so every standalone launch that doesn't go on
        // to load a saved bundle/autosave starts here. New projects use the new law, and an
        // unopened startup document is a new project.
        // openFromFile/loadBundleFromFile/loadAutosaveFromFile below all overwrite this with the
        // file's own value (absent -> Balance) the moment the user opens something real.
        audioEngine.setMixerPanLaw(synth::MixerPanLaw::Compensated);
        applyStoredDualIOPreferenceToPatch();
        graphEditor.updateComponents();
        graphEditor.refreshOutputDeviceInfo();
        openMidiRemoteDevices(); // Engine is up now -- see this function's own comment
    };

    // Automation launch skips the mic-permission request entirely (that is the whole point --
    // requesting it is what triggers the TCC prompt an agent can't dismiss) and always takes the
    // direct, synchronous branch below, exactly like a platform that never requires the permission
    // in the first place.
    //
    // Also skipped whenever the saved device state would not open an input device anyway -- an
    // output-only launch (no saved state at all, or one that only ever named an output device)
    // needs no microphone access, and asking regardless is exactly the unwanted TCC prompt. If the
    // user later ticks an input channel in the Audio tab, macOS prompts for it on its own the
    // moment that input stream actually opens; this gate is only about launch.
    if (!noAudioDevice && juce::RuntimePermissions::isRequired(juce::RuntimePermissions::recordAudio) &&
        !juce::RuntimePermissions::isGranted(juce::RuntimePermissions::recordAudio) &&
        audioEngine.savedDeviceStateEnablesInput()) {
        juce::RuntimePermissions::request(juce::RuntimePermissions::recordAudio,
                                          [bringUpEngine](bool /*granted*/) { bringUpEngine(); });
    } else {
        bringUpEngine();
    }
    return true;
}

namespace {
// The name a screen reader speaks when Tab lands on a focus region. Only fills a root that has no
// title of its own, so a panel that names itself (the toolbar, the mixer) keeps its name.
void nameFocusRegionRoot(juce::Component& root, const juce::String& title) {
    if (root.getTitle().isEmpty())
        root.setTitle(title);
}
} // namespace

void MainComponent::registerFocusRegions() {
    nameFocusRegionRoot(moduleLibrary, "Module library");
    nameFocusRegionRoot(graphEditor, "Patch canvas");
    nameFocusRegionRoot(timelinePanel, "Timeline");
    nameFocusRegionRoot(aiChatComponent, "AI assistant");
    nameFocusRegionRoot(graphEditor.getModMatrix(), "Mod matrix");
    nameFocusRegionRoot(bottomDock.getMidiRemotePanel(), "Controllers");
    rebuildFocusRegions();

    // Repaint whichever region gains/loses focus — see FocusRegion.h's comment on
    // paintFocusRegionOutline for why nothing repaints on its own. Removed in the destructor.
    // ONE-TIME registration: rebuildFocusRegions() re-runs on every detach/redock, but this
    // listener must not — see that method's own call site (bottomDock.onPanelDetachStateChanged).
    juce::Desktop::getInstance().addFocusChangeListener(this);
}
