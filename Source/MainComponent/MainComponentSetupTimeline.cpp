// MainComponentSetupTimeline.cpp -- initialiseCommon()'s timeline-panel wiring step
// (wireTimelinePanel), split by concern into services/shortcuts, the 4-hook TimelineDoc
// inventory, clip-lane callbacks, and the transport-bar record toggle. Split out of the former
// single MainComponent.cpp -- see MainComponent::initialiseCommon in MainComponent.cpp.
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/AuditionMonitor.h"
#include "AudioEngine/MidiInputChoices.h"
#include "LaneHomeModel.h"
#include "MainComponent.h"
#include "MainComponentAudioImport.h"
#include "MainComponentConvertToMelody.h"
#include "MainComponentInternal.h"
#include "MainComponentMakeASound.h"
#include "MainComponentMidiImport.h"
#include "MainComponentPunchRecord.h"
#include "MainComponentRenderToAudio.h"
#include "ShortcutManager/AppCommands.h"
#include "SoundBrowser/KeyAuditionSound.h"
#include "SoundBrowser/LoopStretchFile.h"
#include "Timeline/AudioClipProcess.h"
#include "Timeline/MidiClipFile.h"
#include "Timeline/MidiTakeLog.h"
#include "ToastHost.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/KeyPicker/KeyAuditioner.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Mixer/MixerTrackSelectionHost.h"
#include "UI/ModuleViews/CurveEditor/CurveMarkerStyle.h"
#include "UI/ModuleViews/StepGrid/ChordSymbolStyle.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchSection.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TimelineClipLaneArea/LiveMidiTakeLayer.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"
#include "UI/Timeline/TimelinePanelComponent/ClipEditorReach.h"
#include "UI/Timeline/TrackColourPicker.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include "UI/Timeline/TrackSwitches.h"
#include <algorithm>
#include <limits>

namespace {

// The key pickers' default sound plays through the sound preview: after the master, never in a bounce.
void wireKeyAuditionDefaultSound(AudioEngine& engine, synth::ui::TimelinePanelComponent& panel) {
    for (auto* auditioner : {&panel.getTransportBar().getSongKeyField().getAuditioner(),
                             &panel.getPianoRoll().getScaleAssistPanel().getAuditioner()}) {
        auditioner->playDefaultSound = [&engine](const std::vector<int>& pitches) {
            synth::soundbrowser::playKeyAuditionSound(engine.getSoundPreview(), pitches);
        };
        auditioner->stopDefaultSound = [&engine] { engine.getSoundPreview().stop(); };
        auditioner->isPlaybackRunning = [&engine] { return engine.getTransport().getPositionSnapshot().playing; };
    }
}

} // namespace

void MainComponent::wireTimelinePanel() {
    // A refused time or section edit (a frozen track) says why over the timeline, whichever gesture asked for it.
    undoManager.onTimelineEditRefused = [this](const juce::String& reason) {
        if (toast_)
            toast_->show(synth::ToastSurface::timeline, reason, {}, {}, {},
                         synth::ui::ToastComponent::Severity::warning);
        else
            statusBar.showMessage(reason);
    };
    wireTimelinePanelServicesAndShortcuts();
    wireTimelineHookInventory();
    wireTimelineClipLaneCallbacks();
    wireTimelineRecordToggle();
    // A tempo lane gesture is recorded at once, not by the transport's debounced poll: two quick edits stay two steps.
    timelinePanel.getTempoLane().onEdit = [this](const synth::TransportDoc& doc) {
        if (!audioEngine.getTransport().applyDocumentState(doc))
            return;
        recordTransportStep(doc);
        pendingTransport_ = doc;
    };
    // The mixer strips share the timeline's track selection (one model) and its delete: the delete key and the header
    // menu's Delete ask through deleteTrackAfterConfirm / deleteTrackFromMenu (the selected set when the strip's track
    // is one of several, one undo step), and Option+Left/Right reorders the set in one undo step like a column drop.
    timelinePanel.getCursorGlide().setOnScreenProbe([this] { return bottomDock.isTimelineShowing(); });
    timelinePanel.onTrackSelectionChanged = [this] { bottomDock.syncMixerTrackSelection(); };
    synth::ui::MixerTrackSelectionHost selectionHost;
    // The strips see the selection only while it is the mixer's own: a row picked on the timeline washes no strip, and
    // a delete or move from a strip then acts on that strip's track alone.
    selectionHost.isSelected = [this](synth::TrackId id) {
        return timelinePanel.isTrackSelectionFromMixer() && timelinePanel.isTrackSelected(id);
    };
    selectionHost.selected = [this] {
        return timelinePanel.isTrackSelectionFromMixer() ? timelinePanel.selectedTracks()
                                                         : std::vector<synth::TrackId>{};
    };
    selectionHost.select = [this](synth::TrackId id, const juce::ModifierKeys& mods) {
        timelinePanel.selectTrackFromMixer(id, mods);
    };
    selectionHost.hint = [this](const juce::String& message) {
        if (toast_)
            toast_->show(synth::ToastSurface::timeline, message);
    };
    selectionHost.deleteTracks = [this](synth::TrackId id, bool fromMenu) {
        if (fromMenu && tracksActedOnBy(id).size() < 2)
            deleteTrackFromMenu(id);
        else
            deleteTrackAfterConfirm(id);
    };
    selectionHost.moveTracks = [this](const std::vector<synth::TrackId>& tracks, int direction) {
        performTrackEdit([this, tracks, direction] { timelineDoc.stepTracks(tracks, direction, /*pastTracks=*/true); });
        bottomDock.rebuildMixer();
    };
    selectionHost.switchSelected = [this](synth::TrackId acted, synth::ui::TrackSwitch which,
                                          const std::function<void()>& actOnStrip, bool fromKey) {
        const bool each = trackButtonsActOnClickedOnly();
        if (each && !fromKey) {
            actOnStrip();
            return;
        }
        performTrackGroupEdit([&] {
            actOnStrip();
            const bool on = synth::ui::trackSwitchState(timelineDoc, &trackChannelLink_, acted, which);
            for (const auto id : tracksActedOnBy(acted))
                if (id != acted)
                    synth::ui::setTrackSwitch(
                        timelineDoc, &trackChannelLink_, id, which,
                        each ? !synth::ui::trackSwitchState(timelineDoc, &trackChannelLink_, id, which) : on,
                        [this](const std::function<void()>& edit) { performTrackEdit(edit); });
        });
    };
    bottomDock.setTrackSelectionHost(std::move(selectionHost));
    // Preferences > Chord symbols: the saved style applies from the first Poly Sequencer card.
    synth::ui::stepgrid::setChordSymbolStyle(synth::ui::stepgrid::chordSymbolStyleFromString(
        appProperties.getUserSettings()->getValue(synth::ui::stepgrid::kChordSymbolStyleKey, "standard")));
    synth::ui::setCurveMarkerStyle(synth::ui::curveMarkerStyleFromString(
        appProperties.getUserSettings()->getValue(synth::ui::kCurveMarkerStyleKey)));
}

// An edit a piano roll panel tries out is played at once (AudioEngine/TimelineAudition.h).
static void playTriedEdits(synth::ui::PianoRollComponent& roll, AudioEngine& engine, const synth::TimelineDoc& doc) {
    roll.onTryEdit = [&engine, &doc](const auto& edit) {
        engine.setTimelineAudition(edit);
        engine.publishTimeline(doc);
    };
}

// Each panel's ONE detached-window focus region (docs/control/shortcuts.md) --
// stored on the host now, applied to whichever DetachedPanelWindow it builds later. Re-running
// MainComponent's own registration pass on every detach/redock (rather than reordering/renaming
// anything already registered above) is the guard rule the plan's focus section spells out.
static void nameDetachedFocusRegions(synth::ui::BottomDockComponent& bottomDock,
                                     synth::ui::TimelinePanelComponent& timelinePanel) {
    bottomDock.getMidiRemoteHost().setHostedPanelFocusRegion("midiRemote", bottomDock.getMidiRemotePanel());
    bottomDock.getTimelineHost().setHostedPanelFocusRegion("timeline", timelinePanel);
    bottomDock.getMixerHost().setHostedPanelFocusRegion("mixer", bottomDock.getMixerPanel());
}

void MainComponent::wireTimelinePanelServicesAndShortcuts() {
    addAndMakeVisible(toggleAiPanelButton);
    toggleAiPanelButton.setComponentID("toggleAiPanel");
    toggleAiPanelButton.onClick = [this] {
        isAiPanelVisible = !isAiPanelVisible;
        // Persist BEFORE the slide so a crash during layout doesn't lose the user's choice.
        appProperties.getUserSettings()->setValue("aiPanelVisible", isAiPanelVisible ? "1" : "0");
        appProperties.getUserSettings()->saveIfNeeded();
        applyToolbarIcons();
        // Everything geometric — showing/hiding the panel, the slide, the synchronous landing when
        // there is no VBlank to slide on — belongs to the one shared seam.
        beginPanelSlide();
    };

    // Wire the panel to the real transport + persisted settings.
    timelinePanel.setTransport(&audioEngine.getTransport());
    audioEngine.getTransport().onTimeSignatureChanged = [this] {
        publishTimelineAndRebindRecorder(); // swing steps
        timelinePanel.timeSignatureChanged();
    };
    timelinePanel.getTransportBar().onPlayStarted = [this] {
        countUsage(synth::telemetry::Feature::TimelineUsed); // Play / Stop button or Space started the timeline
        MainComponentPunchRecord::playPressed(*this);
    };
    // The cursor glide accumulates with the cursor nudge actions through one shared state.
    timelinePanel.setTransportNudgeState(&transportNudge_);
    timelinePanel.setMetronome(&audioEngine.getMetronome());
    playTriedEdits(timelinePanel.getPianoRoll(), audioEngine, timelineDoc);
    timelinePanel.setApplicationProperties(&appProperties);
    wireKeyAuditionDefaultSound(audioEngine, timelinePanel);
    // Preferences > Animations: the saved choice applies from the first frame (the Preferences tab applies changes).
    synth::ui::setAnimationMode(synth::ui::animationModeFromString(
        appProperties.getUserSettings()->getValue(synth::ui::kAnimationModeKey, "follow")));

    // The dock's own persisted-tab key, read once and written on every tab click
    // (docs/layout/chrome.md's "Panel collapse and persistence" table); the graph-topology-mutated and
    // Direct's "Make channel" callbacks route the mixer's own actions through the SAME funnels
    // every other "Make channel" trigger and every other graph-structural edit already use.
    bottomDock.setApplicationProperties(&appProperties);
    bottomDock.setOnGraphTopologyChanged([this] { reconcileTimelineAfterGraphChange(); });
    bottomDock.setOnMakeChannelForNode(
        [this](juce::AudioProcessorGraph::NodeID source) { makeChannelForNode(source); });
    nameDetachedFocusRegions(bottomDock, timelinePanel);
    shortcutManager.visibleEditorTakesKey = [this](const juce::KeyPress& key) {
        return bottomDock.isTimelineShowing() && synth::ui::openClipEditorTakesKey(timelinePanel, shortcutManager, key);
    };
    // App-wide shortcuts (Cmd+J, Cmd+1..9) still fire while a detached tab's own window has
    // focus -- see DetachedPanelWindow::onAppShortcut's own comment on why it can't just reach
    // MainComponent::keyPressed directly.
    auto appShortcutFallback = [this](const juce::KeyPress& key) { return keyPressed(key); };
    bottomDock.getTimelineHost().onAppShortcutFallback = appShortcutFallback;
    bottomDock.getMixerHost().onAppShortcutFallback = appShortcutFallback;
    bottomDock.getMidiRemoteHost().onAppShortcutFallback = appShortcutFallback;
    // Keeps isBottomDockVisible in sync with bottomDock.hasAnyVisibleTab() -- see
    // bottomDockAutoHiddenByEmptyTabs_'s own comment (MainComponent.h) for why the reopen half is
    // gated on that flag rather than firing on every "a tab came back" edge.
    bottomDock.onPanelDetachStateChanged = [this] {
        rebuildFocusRegions();
        if (!bottomDock.hasAnyVisibleTab()) {
            if (isBottomDockVisible) {
                isBottomDockVisible = false;
                bottomDockAutoHiddenByEmptyTabs_ = true;
                appProperties.getUserSettings()->setValue(kBottomDockVisibleSettingKey, "0");
                appProperties.getUserSettings()->saveIfNeeded();
                applyToolbarIcons();
                beginPanelSlide();
            }
        } else if (bottomDockAutoHiddenByEmptyTabs_) {
            ensureBottomDockOpen(); // clears the flag itself once it actually reopens the dock
        }
    };
    // Placement preference (Tab/Own panel/Window, docs/mixer/panel.md) -- read once here (both
    // panels already exist by this point in initialiseCommon()'s ORDER) and again on every
    // settings-file write, see MainComponent::changeListenerCallback's settings branch.
    mixerPlacement_.applyPlacementPreference();
    // The mixer's fader/pan bindings are raw pointers into live processor
    // parameters, exactly like ModuleComponent's own -- so they unbind through the SAME seam
    // ModuleComponent already uses (GraphEditor::onBeforeDetachAllModuleComponents, fired at the
    // top of detachAllModuleComponents() -- every graph-replacing path funnels through it,
    // undo/redo's lazy preRestore included). Without this, a graph-structural undo/redo that frees
    // a ChannelStripModule while the mixer still held its gain param destroys the stale
    // MixerColumnComponent from bottomDock.rebuildMixer() (reconcileTimelineAfterGraphChange(),
    // called from the AFTER-restore hook) AFTER the restore already freed the param --
    // MixerFader::unbind()'s removeListener() on that freed memory is what hung the Linux CI build
    // (deadlock inside CriticalSection::enter on freed memory) that this fixes.
    // A pick-target session also ends here -- its candidates are components this rebuild is
    // about to free, and a click on one must never assign to a node that no longer exists.
    graphEditor.onBeforeDetachAllModuleComponents = [this] {
        midiLearnController_.cancelPickTarget();
        // Unbinds the "both places" mirror view too, when one is open -- Source/UI/CLAUDE.md's
        // mixer-unbind invariant applies to every live MixerPanelComponent, not only the docked one.
        bottomDock.unbindAllMixerViews();
    };
    // A restore that frees only some nodes (an undo of a duplicate, a redo of a delete) unbinds only the mixer
    // columns bound to them; the rest stay bound and the rebuild after the restore keeps them.
    graphEditor.onBeforeDetachModuleComponentsFor =
        [this](const std::vector<juce::AudioProcessorGraph::NodeID>& doomed) {
            midiLearnController_.cancelPickTarget();
            bottomDock.unbindMixerViewsFor(doomed);
        };
    // The channel chip's click (TrackChannelLinkSurface::revealChannelForTrack, the mixer-reveal hook
    // per its own comment): open the dock (ensureBottomDockOpen()) before revealColumnForStrip
    // switches tabs and scrolls to the column -- a closed dock has nothing on screen to scroll to yet.
    trackChannelLink_.setMixerRevealHook([this](juce::AudioProcessorGraph::NodeID stripId) {
        ensureDockOpenFor(synth::ui::BottomDockComponent::Tab::Mixer);
        return bottomDock.revealColumnForStrip(stripId);
    });

    trackChannelLink_.setCanvasRevealHook([this] { ensureCanvasShowing(); });
    bottomDock.getMixerPanel().onRevealCanvas = [this] { ensureCanvasShowing(); };
    bottomDock.onCanvasBodyChanged = [this] { resized(); };
    wireMainViewHooks();

    // The user's bindings for the surfaces that resolve their OWN keys (see PianoRollComponent::setShortcutManager
    // for the strict-resolution contract). They are installed together and MUST stay together: with a manager
    // installed, an action id missing from ShortcutManager::resetToDefaults() has NO key at all, so installing the
    // manager before registering an id makes that key silently inert. ShortcutManagerTest's surface-id tripwire pins
    // the id list these consult against the defaults table.
    timelinePanel.setShortcutManager(&shortcutManager);
    timelinePanel.getPianoRoll().setShortcutManager(&shortcutManager);
    timelinePanel.getDrumMachine().setShortcutManager(&shortcutManager);
    timelinePanel.getClipLaneArea().setShortcutManager(&shortcutManager);
    // The mixer panel resolves the SAME "timelineMuteFocusedTrack"/"timelineSoloFocusedTrack"/
    // "timelineArmFocusedTrack" action ids the track-header row above already binds -- a user's
    // rebind of M/S/R applies to whichever of the two surfaces has focus. Not part of the "MUST
    // stay together" strict-resolution group above: the mixer panel falls back to hardcoded bare
    // letters with no manager installed (MixerPanelComponent::matchesAction), same "no manager
    // installed" contract every other surface action in this app follows, rather than requiring
    // every id it consults to be pre-registered.
    bottomDock.getMixerPanel().setShortcutManager(&shortcutManager);
    // The canvas's card keys (arrows select, Alt+arrows move, Return enters) -- the same contract.
    graphEditor.getCardKeyboard().setShortcutManager(&shortcutManager);
    // Arm reaches the focused strip's linked track through the SAME performTrackEdit
    // one-undo-step path the Timeline header row's own R key uses -- never a direct TimelineDoc
    // write (that would skip the undo bracket every other track edit goes through). Routed through
    // setOnArmTrack, the sibling forwarder to setOnGraphTopologyChanged/setOnMakeChannelForNode
    // above, rather than reaching through getMixerPanel() to set the panel's callback directly.
    bottomDock.setOnArmTrack([this](synth::TrackId id) { toggleTrackArm(id); });

    // A mixer track column dropped in a new place reorders the timeline's tracks too (the mixer lists
    // track strips in timeline order): the same one-undo-step path the track list's own drag uses.
    // The mixer is rebuilt afterwards because a pure doc edit never reaches the graph reconcile.
    bottomDock.setOnMoveTrack([this](synth::TrackId id, int newIndex) {
        performTrackEdit([this, id, newIndex] { timelineDoc.moveTrack(id, newIndex); });
        bottomDock.rebuildMixer();
    });
    // A strip's right-click "Duplicate Track" is the timeline row's action (Cmd+D), copy and mixer channel together.
    bottomDock.setOnDuplicateTrack([this](synth::TrackId id) { duplicateOneTrack(id, /*focusCopyRow=*/false); });

    graphEditor.getMacroController().onMacroColourShown = [this] { bottomDock.refreshMixerTrackColours(); };
    // A mixer column's colour dot opens the SAME picker the track's Timeline swatch does (preview with no undo, one
    // undo step on commit, the track's channel macro following), so a pick recolours the track everywhere. The
    // mixer re-tints from timelineChanged like it does for a Timeline-side pick.
    bottomDock.setOnBuildTrackColourPicker([this](synth::TrackId id) {
        juce::Component::SafePointer<MainComponent> safeThis(this);
        synth::ui::TrackColourPickerContext context;
        context.doc = &timelineDoc;
        context.favourites = appProperties.getUserSettings();
        context.link = &trackChannelLink_;
        context.performEdit = [safeThis](const std::function<void()>& mutation) {
            if (auto* self = safeThis.getComponent())
                self->performTrackEdit(mutation);
        };
        context.isAlive = [safeThis] { return safeThis != nullptr; };
        return synth::ui::buildTrackColourPicker(context, id);
    });

    // The dock's top-edge drag (one handle for every tab, not the Timeline panel's own)
    // reports a desired TOTAL dock-carve height, measured from the dock's pinned bottom edge --
    // exactly what setTimelinePanelHeight owns, so no translation. THIS component clamps it, lays
    // out live, and persists once the drag ends (not per pixel).
    bottomDock.onResizeHeight = [this](int desiredHeight) { setTimelinePanelHeight(desiredHeight, /*persist=*/false); };
    bottomDock.onResizeHeightCommitted = [this](int desiredHeight) {
        setTimelinePanelHeight(desiredHeight, /*persist=*/true);
    };

    // A mixer section divider dragged past the fader's minimum grows whichever strip hosts the
    // mixer through that strip's OWN resize path (the dock's height above, or the Own panel's), so
    // the clamp and persistence stay in one place. A detached window cannot be grown from here: the
    // panel scrolls its content instead (docs/mixer/panel.md#shared-sections).
    auto& mixerPanel = bottomDock.getMixerPanel();
    // In the main area it fills the space the canvas had: nothing to grow, and the dock's height is not its own.
    mixerPanel.canGrowHost = [this] {
        return !bottomDock.getMixerHost().isDetached() &&
               !bottomDock.isInMainArea(synth::ui::BottomDockComponent::Tab::Mixer);
    };
    mixerPanel.growHost = [this](int extraPx, bool commit) {
        if (bottomDock.isInMainArea(synth::ui::BottomDockComponent::Tab::Mixer))
            return;
        if (mixerPlacement_.getPlacement() == synth::ui::MixerPlacementController::Placement::OwnPanel)
            mixerPlacement_.setOwnPanelHeight(mixerPlacement_.getOwnPanelHeight() + extraPx, commit);
        else
            setTimelinePanelHeight(timelinePanelHeight_ + extraPx, commit);
    };
}

void MainComponent::wireTimelineHookInventory() {
    // This component owns the app's one live TimelineDoc, so it owns the four hooks that
    // keep the rest of the system in step with it. The full inventory is in
    // docs/architecture/app-wiring.md#app-wiring--who-owns-the-timeline-and-every-hook-that-keeps-it-in-step
    // ("App wiring") — keep the two in sync.
    //
    //  1. PUBLISH-ON-CHANGE: every effective doc mutation notifies us, and we republish the
    //     snapshot to the audio thread and rebuild the recorder's lane bindings.
    //  2. RECORDER: attached to (doc, undo, transport) and registered with the engine so the
    //     applier can see its gesture claims; driven by update() on the existing 10 Hz timer.
    //  3. RESTORE HOOKS: undo/redo suspends capture for the span of the restore and reconciles
    //     bindings afterwards (both domains — see AppUndoManager::setRestoreHooks).
    //  4. PANEL: the track-header column reads the doc and calls back into us (TrackHeaderHost)
    //     to create, re-bind and delete the Track In nodes its chips name.
    timelinePanel.getTransportBar().getSongKeyField().auditionMonitor = [this](synth::TrackId track, bool running) {
        const auto* entry = timelineDoc.getTrack(track);
        auto* node = entry != nullptr && entry->bindingUuid.isNotEmpty() ? findNodeByUuid(entry->bindingUuid) : nullptr;
        if (node == nullptr)
            return;
        if (running)
            audioEngine.getAuditionMonitor().begin(node->nodeID);
        else
            audioEngine.getAuditionMonitor().end();
    };
    timelineDoc.addListener(this);
    automationRecorder.attachTo(timelineDoc, undoManager, audioEngine.getTransport());
    audioEngine.setAutomationRecorder(&automationRecorder);
    undoManager.setRestoreHooks(
        [this] { programmaticApplyScopes.push_back(std::make_unique<ProgrammaticApplyScope>(*this)); },
        [this] {
            if (!programmaticApplyScopes.empty())
                programmaticApplyScopes.pop_back();
            reconcileTimelineAfterGraphChange();
        });
    // Lanes sit where their module sits: every graph or macro edit that changes a module's home moves its lanes in
    // the same undo step.
    laneHomes_ = std::make_unique<synth::LaneHomeModel>(audioEngine, timelineDoc, graphEditor.getMacros());
    undoManager.setLaneRehomer(
        &timelineDoc, [this](const juce::var& macrosBefore) { return laneHomes_->prepareRehome(macrosBefore); });
    timelinePanel.getAutomationLanes().patchSectionsSource = [this] { return laneHomes_->patchSections(); };
    timelinePanel.getAutomationLanes().sharedUsersSource = [this] { return laneHomes_->sharedLaneUsers(); };

    // 5. TRACK LIST MOTION: a track an undo/redo removes or brings back shrinks away or grows in, on the timeline and
    // in
    //    the mixer (the same two calls deleteTrack makes around its own removal).
    undoManager.setTrackListHooks(
        [this] {
            timelinePanel.noteTracksLeaving();
            bottomDock.getMixerPanel().noteColumnsLeaving();
        },
        [this] {
            timelinePanel.finishTrackListChange();
            bottomDock.getMixerPanel().finishColumnChange();
        });
    timelinePanel.setTrackHeaderHost(this);
    timelinePanel.setTimelineDoc(&timelineDoc);
    // Same undo stack every graph/timeline mutation already shares — a clip drag/trim/
    // split/duplicate/delete is one more AppUndoManager::recordTimelineChange call, same as every
    // other timeline-only edit.
    timelinePanel.setUndoManager(&undoManager);
}

void MainComponent::wireTimelineClipLaneCallbacks() {
    // A channel strip's M or S is module state, not a doc edit, so the timeline hears of it here and redraws every
    // surface the drawn-muted rule dims (an in-place refresh: the doc is unchanged).
    const auto refreshMuteLooks = [this] {
        static_cast<synth::TimelineDoc::Listener&>(getTimelinePanel()).timelineChanged(timelineDoc);
    };
    trackChannelLink_.setLinkedStateHook([this, refreshMuteLooks] {
        refreshMuteLooks();
        bottomDock.getMixerPanel().refreshLiveMixerVisuals(); // the strip's M and dot, written from the timeline
    });
    bottomDock.onMixerMuteSoloChanged = refreshMuteLooks;
    // The SAME resolution the audio streamer uses (AudioClipStreamer::resolveAssetRef),
    // re-targeted at the peaks sidecar via peaksRefForAssetRef() — see that function's comment.
    // One shared resolver: the clip-lane area never re-derives bundle-vs-Recordings root logic.
    timelinePanel.getClipLaneArea().setPeaksResolver([this](const juce::String& assetRef) -> juce::File {
        return audioEngine.getAudioClipStreamer().resolveAssetRef(detail::peaksRefForAssetRef(assetRef));
    });
    // The audio file's header rate: the waveform's buckets count FILE samples.
    timelinePanel.getClipLaneArea().setAssetSampleRateResolver([this](const juce::String& assetRef) -> double {
        const auto file = audioEngine.getAudioClipStreamer().resolveAssetRef(assetRef);
        return file == juce::File() ? 0.0 : synth::AudioClipStreamer::readFileSampleRate(file);
    });
    // The file's length, for drawing the edge ramp of a clip that ends inside it.
    timelinePanel.getClipLaneArea().setAssetSecondsResolver([this](const juce::String& assetRef) -> double {
        const auto file = audioEngine.getAudioClipStreamer().resolveAssetRef(assetRef);
        return file == juce::File() ? 0.0 : synth::AudioClipStreamer::readFileSeconds(file);
    });
    // The raw samples of a finished asset, read from the same file playback uses: what the waveform draws when a clip
    // is zoomed in past one peak bucket per pixel.
    timelinePanel.getClipLaneArea().setAssetSamplesResolver([this](const juce::String& assetRef,
                                                                   std::int64_t startSample, int numSamples,
                                                                   juce::AudioBuffer<float>& out) -> bool {
        const auto file = audioEngine.getAudioClipStreamer().resolveAssetRef(assetRef);
        return file != juce::File() && synth::PeaksFile::readAudioSamples(file, startSample, numSamples, out);
    });
    // Same resolution playback uses, answering existence rather than handing back a File —
    // what paints the missing-asset placeholder instead of an (impossible) waveform.
    timelinePanel.getClipLaneArea().setAssetExistsResolver([this](const juce::String& assetRef) -> bool {
        return audioEngine.getAudioClipStreamer().resolveAssetRef(assetRef) != juce::File();
    });
    // "Relink audio…" bubbles up here rather than being handled inside the lane area itself
    // — it needs a host FileChooser and synth::AssetManager import, neither of which that class has.
    timelinePanel.getClipLaneArea().onRelinkAudioRequested = [this](synth::ClipId id) { promptRelinkClipAsset(id); };
    timelinePanel.getClipLaneArea().onConvertToMelodyRequested = [this](synth::ClipId id, bool snapToKey) {
        MainComponentConvertToMelody::request(*this, id, snapToKey);
    };
    // Reverse and Normalize: the lane area picks the audio clips; the render and the measuring are the host's.
    timelinePanel.getClipLaneArea().clipProcess().onReverse = [this](std::vector<synth::ClipId> ids) {
        MainComponentAudioImport::reverseAudioClips(*this, ids);
    };
    timelinePanel.getClipLaneArea().clipProcess().onNormalize = [this](std::vector<synth::ClipId> ids) {
        MainComponentAudioImport::normalizeAudioClips(*this, ids);
    };
    timelinePanel.getClipLaneArea().clipProcess().normalizeLevel = [this] {
        const auto* settings = appProperties.getUserSettings();
        return synth::normalizeLevelFrom(settings != nullptr ? settings->getValue(synth::kNormalizeLevelSettingKey)
                                                             : juce::String());
    };
    timelinePanel.getClipLaneArea().clipProcess().setNormalizeLevel = [this](double level) {
        if (auto* settings = appProperties.getUserSettings()) {
            settings->setValue(synth::kNormalizeLevelSettingKey, synth::normalizeLevelText(level));
            appProperties.saveIfNeeded();
        }
    };
    // The same two on a part selected in the audio clip editor, which cuts the clip as part of the same step.
    timelinePanel.getClipLaneArea().clipProcess().onReversePart = [this](const auto& parts, const auto& cut) {
        MainComponentAudioImport::reverseClipParts(*this, parts, cut);
    };
    timelinePanel.getClipLaneArea().clipProcess().onNormalizePart = [this](const auto& parts, const auto& cut) {
        MainComponentAudioImport::normalizeClipParts(*this, parts, cut);
    };
    // "Render to audio track": the lane area works out the spans; which of those tracks have a mixer channel, and the
    // render itself, need the graph and the engine, so both are answered here.
    timelinePanel.getClipLaneArea().renderableTracks = [this](const std::vector<synth::TrackId>& tracks) {
        return MainComponentRenderToAudio::renderableTracks(*this, tracks);
    };
    timelinePanel.getClipLaneArea().onRenderToAudioRequested = [this](std::vector<synth::ui::RenderSpan> spans) {
        MainComponentRenderToAudio::request(*this, spans);
    };
    // Make a sound (docs/timeline/take-comping.md#make-a-sound): a track header's menu, a clip's menu and the key all
    // end here, which flattens what plays and opens the panel out of where it was asked from.
    timelinePanel.onMakeSoundRequested = [this](synth::TrackId track, juce::Component& header) {
        if (const auto span = MainComponentMakeASound::spanOfTrack(*this, track))
            MainComponentMakeASound::open(*this, *span, header.getScreenBounds(), &header);
        else
            statusBar.showMessage("Nothing to make a sound from: this track has no clips that play");
    };
    timelinePanel.getClipLaneArea().onMakeSoundRequested = [this](synth::ClipId clip, juce::Rectangle<int> area) {
        auto& lanes = timelinePanel.getClipLaneArea();
        // A long or scrolled clip's middle can be far off the lanes, so the panel points at the part on screen.
        const auto shown = area.getIntersection(lanes.getScreenBounds());
        if (const auto span = MainComponentMakeASound::spanOfClip(*this, clip))
            MainComponentMakeASound::open(*this, *span, shown.isEmpty() ? area : shown, nullptr, &lanes);
    };
    // Freeze and unfreeze (docs/timeline/freeze.md): the panel decides which (the chip, the menu item, the key, the
    // clip menu); the render and the one undo step are the host's.
    timelinePanel.freezeUi().onFreezeRequested = [this](synth::TrackId id) {
        MainComponentRenderToAudio::freezeTrack(*this, id);
    };
    timelinePanel.freezeUi().onUnfreezeRequested = [this](synth::TrackId id) {
        MainComponentRenderToAudio::unfreezeTrack(*this, id);
    };
    timelinePanel.freezeUi().onMessage = [this](const juce::String& message) {
        MainComponentRenderToAudio::refuse(*this, message);
    };
    // Same division of labour for the authoring gestures: the lane area decides WHICH audio track
    // and WHICH beat (double-click on an empty audio row, or an OS file drop on one), and this owns
    // the import + clip creation, because only it knows the bundle root.
    timelinePanel.getClipLaneArea().onAudioFileDropped = [this](synth::ClipRow row, double startBeat, juce::File file) {
        importAudioFileToClip(row, startBeat, file, synth::soundbrowser::rememberedLoopTempo(file));
    };
    // A Stretch edge drag of an audio clip: only this can render and import the stretched copy.
    timelinePanel.getClipLaneArea().onAudioClipStretchRequested = [this](synth::ClipId clip, double startBeat,
                                                                         double lengthBeats) {
        MainComponentAudioImport::stretchAudioClip(*this, clip, startBeat, lengthBeats);
    };
    // A file dropped under the last track makes a new audio track with the clip, in one undo step.
    timelinePanel.getClipLaneArea().onAudioFileDroppedBelowTracks = [this](double startBeat, juce::File file) {
        MainComponentAudioImport::addAudioTrackWithClip(*this, startBeat, file,
                                                        synth::soundbrowser::rememberedLoopTempo(file));
    };
    // A .mid dropped on a MIDI row, or under the last track (no track: new ones).
    timelinePanel.getClipLaneArea().onMidiFileDropped = [this](std::optional<synth::TrackId> track, double startBeat,
                                                               juce::File file) {
        MainComponentMidiImport::importFile(*this, file, track, startBeat);
    };
    timelinePanel.getClipLaneArea().midiFileParts = [](const juce::File& file) {
        std::vector<int> parts;
        for (const auto& track : synth::MidiClipFile::importFromFile(file).tracks)
            parts.push_back(track.part);
        return parts;
    };
    // P on the clip lanes = loop the selection. The lane area knows the span; only this owns the
    // transport (same division as every other callback above). Whether P also ARMS looping is the
    // "timelineLoopSelectionArms" preference (default yes; off = place the locators, keep the
    // current loop state) — the same key TimelinePanelComponent's own P fallback reads.
    timelinePanel.getClipLaneArea().onLoopRangeRequested = [this](double startBeat, double endBeat) {
        auto& transport = audioEngine.getTransport();
        bool arm = true;
        if (auto* settings = appProperties.getUserSettings())
            arm = settings->getBoolValue("timelineLoopSelectionArms", true);
        transport.setLoop(startBeat, endBeat, arm || transport.getDocumentState().loopEnabled);
    };
    // A clip handle drag's live values (TimelineDoc::setClipMixPreview) reach the audio thread through the same
    // publish as every doc change (snapshot first, bindings second), so the drag is heard while it moves. Not
    // timelineChanged: the preview is not a document change, so the recorder's bindings, the mixer colours and the
    // dirty state have nothing to do.
    timelineDoc.onMixPreviewChanged = [this] { audioEngine.publishTimeline(timelineDoc); };
    // BEFORE the first publish below — publishTimeline() syncs the clip streamer, and it can
    // only resolve an asset ref once it knows the roots.
    refreshAssetRoots();
    // One publish before anything else happens, so the audio thread starts from this document
    // rather than from the exchange's never-published empty fallback.
    publishTimelineAndRebindRecorder();
}

void MainComponent::wireTimelineRecordToggle() {
    // MidiRecorder is now app-wired
    // (docs/architecture/app-wiring.md#app-wiring--who-owns-the-timeline-and-every-hook-that-keeps-it-in-step gains a
    // fifth entry) — this component owns the one live MidiRecorder, since it is the only thing
    // that can see both the armed tracks (timelineDoc) and the transport bar's record button.
    audioEngine.setMidiCaptureSink(&midiRecorder);
    // While a MIDI take records, every playhead frame drains it and draws the notes it has so far (the same pairing
    // the commit uses); with nothing recording the layer gets an empty list and changes nothing.
    timelinePanel.getClipLaneArea().getLiveMidiTakes().setFeed([this] {
        if (!midiRecorder.isRecording())
            return std::vector<synth::TakeClip>{};
        midiRecorder.drainLive();
        return midiRecorder.livePreview();
    });
    timelinePanel.getTransportBar().onRecordToggled = [this](bool wantRecording) { handleRecordToggle(wantRecording); };
    timelinePanel.getTransportBar().onPunchToggled = [this] {
        commandManager.invokeDirectly(AppCommands::transportTogglePunch, false);
    };
    // Return to Start runs the command itself, so the button shares its locate-and-track-nudge behaviour.
    timelinePanel.getTransportBar().onReturnToStart = [this] {
        commandManager.invokeDirectly(AppCommands::transportReturnToStart, false);
    };
}

// The transport bar's onRecordToggled body, extracted out of wireTimelineRecordToggle().
void MainComponent::handleRecordToggle(bool wantRecording) {
    if (MainComponentPunchRecord::recordPressed(*this, wantRecording))
        return;
    if (!wantRecording) {
        // Both are no-ops unless their own kind of take is in flight, so Record-off can call
        // them unconditionally and neither path has to know the other exists.
        commitAudioRecording();
        commitMidiRecording();
        recordPendingPlay_ = false;
        audioEngine.setRecordingEngaged(false);
        timelinePanel.getTransportBar().setRecordingState(false); // a waiting record has no take to do it
        return;
    }

    audioEngine.getTransport().giveWay(); // a scan ends here, before anything below reads where the transport is

    // Raised before anything can start the transport, so an Auto-monitored track never drops its input for the
    // first blocks of the take; the 10 Hz poll lowers it again if nothing ends up recording.
    audioEngine.setRecordingEngaged(true);

    // Record does NOT require an armed track (see docs/timeline/transport.md#recording) —
    // pressing Record always rolls the transport with the record indicator lit,
    // capturing on whichever track (if any) happens to be armed. With nothing armed this is
    // identical to Play plus a lit record indicator, plus a transient status-bar notice so the
    // silence isn't mistaken for a bug.
    //
    // FIRST-ARMED WINS only among the MIDI tracks that record from every MIDI input (they would all
    // record the same notes). A MIDI track with its own input records alongside (collectMidiTakeTargets),
    // and EVERY armed Audio track records from its own input (resolveAudioTakes). Automation tracks are
    // not recordable. An armed Audio track counts as armed even when it records nothing (no input), so
    // the status bar names why instead of saying nothing is armed.
    synth::TrackId firstEveryInputMidi;
    bool anyAudioArmed = false;
    for (const auto& track : timelineDoc.getTracks()) {
        if (!track.armed)
            continue;
        if (track.kind == synth::TrackKind::Audio)
            anyAudioArmed = true;
        else if (!firstEveryInputMidi.isValid() && track.kind == synth::TrackKind::Midi &&
                 track.recordsEveryMidiInput())
            firstEveryInputMidi = track.id;
    }
    const auto midiTargets = collectMidiTakeTargets(firstEveryInputMidi);
    const bool anyArmed = anyAudioArmed || !midiTargets.empty();

    // "Record also starts playback" (Preferences, default on). Off, from a stop: Record only engages recording and
    // the transport is left alone. A MIDI take starts at once, since MidiRecorder::captureBlock captures nothing
    // while the transport is stopped; an audio take's tap would record the stopped input, so it waits (the 10 Hz poll
    // re-enters here once the transport rolls).
    auto& transport = audioEngine.getTransport();
    const auto snap = transport.getDisplaySnapshot();
    const auto* userSettings = appProperties.getUserSettings();
    const bool waitForPlay = !snap.playing && userSettings != nullptr &&
                             !userSettings->getBoolValue(synth::ui::kRecordStartsPlaybackKey, true);
    if (waitForPlay && anyAudioArmed) {
        recordPendingPlay_ = true;
        timelinePanel.getTransportBar().setRecordingWaiting();
        statusBar.showMessage("Record is on - press Play to start the audio take");
        return;
    }

    // The audio takes' sources and destination files are resolved BEFORE the transport moves: a
    // request that cannot be honoured must not leave the transport rolling.
    std::vector<AudioTake> takes;
    juce::String audioNotice;
    if (anyAudioArmed && !resolveAudioTakes(takes, audioNotice))
        return;

    // Record implies roll (DAW convention): starting a take also starts the transport if it
    // isn't already running (unless the preference above says otherwise).

    // Re-anchor the 10 Hz commit-on-stop poll's edge-detector (timerCallback's
    // wasTransportPlaying_) to what we just read, before starting anything below. When starting
    // from a stop, transport.play() below only POSTS a command -- the published snapshot doesn't
    // reflect it until the next processHostBlock -- while MidiRecorder::startRecording()/AudioTake
    // capture start synchronously, right here. A poll tick landing in that gap would otherwise see
    // a stale wasTransportPlaying_==true left over from an earlier roll, the snapshot still
    // reporting not-playing, and the take that just started as "isRecording()==true", and mistake
    // it for an unrelated take stopping -- cancelling a take it never even saw start.
    // Anchoring to snap.playing (false here) closes that gap; anchoring to snap.playing rather than
    // an unconditional false also preserves the mid-roll case just below (Record pressed while
    // already playing, no transport.play() posted) -- there wasTransportPlaying_ must stay true so
    // a stop shortly after Record still auto-commits on the very next tick.
    wasTransportPlaying_ = snap.playing;

    const int countInBars = timelinePanel.getTransportBar().getCountInBars();

    // Punch (docs/timeline/punch.md): the range is read once, here, so a take is never changed by editing it mid-take.
    // Pressed from a stop with the playhead already past the range, Record rolls in from a lead-in before it (the
    // count-in, or one bar without one), as Cubase and Logic do; pressed while playing past it, nothing can record.
    const auto punchDoc = transport.getDocumentState();
    const bool punching = punchDoc.punching();
    const double beatsPerBar = (double)snap.timeSigNumerator * 4.0 / (double)std::max(1, snap.timeSigDenominator);
    double startBeat = snap.ppq;
    if (punching && !snap.playing && !waitForPlay && startBeat >= punchDoc.punchEndBeat) {
        startBeat = std::max(0.0, punchDoc.punchStartBeat - (countInBars > 0 ? 0.0 : beatsPerBar));
        statusBar.showMessage("Punch is on: recording starts before the punch range");
    }

    // Count-in pre-roll, only from a full stop — a record engaged while already playing
    // gets no pre-roll (the user is already mid-performance) and no forced click, matching
    // today's plain "record implies roll" behaviour exactly.
    double punchInBeat = snap.ppq;
    if (waitForPlay) {
        // The transport stays stopped. Punch-in 0 filters nothing, so a locate before Play cannot drop notes.
        punchInBeat = 0.0;
    } else if (!snap.playing && countInBars > 0) {
        punchInBeat = startBeat;
        const double preRollStart = std::max(0.0, punchInBeat - (double)countInBars * beatsPerBar);
        transport.locateBeat(preRollStart);
        // Forced audible through the pre-roll regardless of the user's own metronome toggle;
        // cleared by the 10 Hz poll once the transport reaches punchInBeat (see timerCallback)
        // and unconditionally by commitMidiRecording() on stop.
        audioEngine.getMetronome().setForcedOn(true);
        transport.play();
    } else if (!snap.playing && startBeat != snap.ppq) {
        transport.locateBeat(startBeat);
        transport.play();
        punchInBeat = startBeat;
    } else {
        if (!snap.playing)
            transport.play();
        punchInBeat = transport.getDisplaySnapshot().ppq;
    }

    // The range this take records into: from the later of its start and where the take begins (the count-in's end
    // included) to the range's end. A take that begins after the range's end is held at the end, so it records nothing.
    synth::PunchWindow window;
    double rangeStart = 0.0, rangeEnd = std::numeric_limits<double>::infinity();
    if (punching && !waitForPlay) {
        rangeStart = std::min(std::max(punchDoc.punchStartBeat, punchInBeat), punchDoc.punchEndBeat);
        rangeEnd = punchDoc.punchEndBeat;
        window = {rangeStart, rangeEnd, 60.0 / (snap.bpm > 0.0 ? snap.bpm : 120.0), true};
        if (rangeStart >= rangeEnd && snap.playing && !snap.looping)
            statusBar.showMessage("Punch is on, but the playhead is past the punch range - nothing will record");
    }

    // The captures start HERE, at record-on, after the locate/play above -- see startAudioTakes.
    for (auto& take : takes) {
        take.punchStartBeat = rangeStart;
        take.punchOutBeat = rangeEnd;
    }
    if (!takes.empty() && !startAudioTakes(takes, punchInBeat, snap.sampleRate, snap.bpm))
        return;
    if (!midiTargets.empty()) {
        // punchInBeat is BOTH the recorder's own bookkeeping and the audio-thread filter
        // threshold — captureBlock() drops everything before it, so the pre-roll bars the
        // performer plays along with the click are heard but never committed.
        midiRecorder.startRecording(midiTargets, punchInBeat, window);
    } else if (!anyArmed) {
        // Nothing armed: the transport is rolling and the indicator is about to light, but no
        // take of either kind starts. Arming a track MID-ROLL does not retroactively start one
        // either — TimelineDoc::setTrackArmed() has no listener watching for this; the user has
        // to stop and press Record again once something is armed.
        statusBar.showMessage("Recording started - no track is armed");
    }
    if (audioNotice.isNotEmpty())
        statusBar.showMessage(audioNotice);

    // Lit regardless of arming — a bare "record" is still record-on.
    timelinePanel.getTransportBar().setRecordingState(true);
    countUsage(synth::telemetry::Feature::TimelineUsed); // a take started: every early return above is a refusal
}

// The MIDI take's targets: the first-armed track that records every input (when the contest above picked a MIDI
// one), then every armed MIDI track with an input of its own, in document order. A device's lane is reserved here
// even while the device is unplugged, so the take records it the moment it returns; until then it records
// nothing, and never falls back to every input.
std::vector<synth::MidiRecorder::TakeTarget> MainComponent::collectMidiTakeTargets(synth::TrackId firstArmedMidi) {
    std::vector<synth::MidiRecorder::TakeTarget> targets;
    if (firstArmedMidi.isValid())
        targets.push_back({firstArmedMidi, synth::MidiRecorder::kAnySource, 0});
    for (const auto& track : timelineDoc.getTracks()) {
        if (!track.armed || track.kind != synth::TrackKind::Midi || track.recordsEveryMidiInput())
            continue;
        // A replugged device can come back under a new identifier: the saved name finds it again.
        const auto inputId =
            synth::resolveMidiInputId(track.midiInputId, track.midiInputName, audioEngine.getAvailableMidiInputs());
        const int source =
            inputId.isEmpty() ? synth::MidiRecorder::kAnySource : audioEngine.getMidiInputSources().sourceFor(inputId);
        targets.push_back({track.id, source, track.midiInputChannel});
    }
    return targets;
}
