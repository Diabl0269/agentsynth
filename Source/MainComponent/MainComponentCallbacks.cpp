// MainComponentCallbacks.cpp — MainComponent's change/focus/timer callbacks, hosted-plugin
// latency plumbing, AI patch apply hooks, and the preset/project load & export entry points
// (open/save dialogs, factory presets, patch/audio/stems export). MainComponent is declared in
// MainComponent.h; the rest of its implementation lives in the sibling MainComponent*.cpp units
// next to this one.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponent/MainComponentPunchRecord.h"
#include "MainComponent/MainComponentStatusBarTransport.h"
#include "MainComponent/MainComponentUndoHistory.h"
#include "MainComponentInternal.h"
#include "MainComponentShortcutHints.h"
#include "PatchSaveLocation.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "ProjectBundle.h"
#include "ToastHost.h"
#include "UI/Chrome/UndoHistory/UndoHistoryPanel.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/ControlStyle/ControlStyleCards.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/CanvasWindow/CanvasWindowController.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Mixer/MeterColourStops.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include "UI/ModuleViews/EQCompare/EqCompareSource.h"
#include "UI/ModuleViews/EQScan/EqClashScan.h"
#include "UI/Theme/ControlStyleOverride.h"
#include <cmath>

namespace {
constexpr const char* kControlStyleSeenProperty =
    "controlStyleByTypeSeen"; // GraphEditor property: the setting text its cards last saw

// The file filter both patch dialogs use. A `.agsproj` project bundle only exists in a build that
// has the timeline compiled in — offering it otherwise would let a user save a "project" whose
// timeline half can never be non-empty.
constexpr const char* kPatchFileFilter = "*.json;*.agsproj";
} // namespace

using detail::kExportsFolderName;
using detail::resolveExportSubdirectory;

/** Pushes the saved "split L/R jacks" preference onto the patch the app just opened with.
 *  Must run AFTER AudioEngine::initialise() has built it — the preset loader constructs its
 *  modules with no knowledge of preferences. Standalone only; the plugin keeps its
 *  host-restored session. */
void MainComponent::applyStoredDualIOPreferenceToPatch() {
    // Runs once, right after AudioEngine::initialise() has built the opening patch. Storing the
    // preference on the GraphEditor is not enough on its own: the default preset's modules are
    // constructed by the preset loader, which knows nothing about preferences, so they come up
    // holding their constructor defaults. The voice modules default to dual — so a user who had
    // chosen single jacks got a split Oscillator and Filter on every launch.
    //
    // A patch the user saved carries an explicit dualIO value per module and is applied later by
    // applyJSONToGraph, so this governs the factory patch rather than a reload of their own work.
    graphEditor.applyDualIOToExistingModules(
        appProperties.getUserSettings()->getBoolValue("defaultDualIOForNewModules", false));
}

/** Output-card identity treatment: the text GraphEditor's Audio Output card shows under its
 *  title (see GraphEditor::setOutputDeviceInfoProvider). HostMode::Hosted has no device
 *  manager — see AudioEngine's HostMode doc comment — so that path returns a fixed "Host
 *  audio" string instead of touching it. MESSAGE THREAD ONLY (reads AudioEngine's
 *  AudioDeviceManager, same thread AudioDeviceManager itself requires). Returns an empty
 *  string when there is genuinely nothing to report (no device open yet), which the card
 *  treats as "no line" rather than a blank one. */
juce::String MainComponent::computeOutputDeviceInfoText() const {
    // Hosted mode (plugin): AudioEngine never opens a device or touches deviceManager — the host
    // owns the clock and the hardware (see HostMode::Hosted in
    // docs/architecture/plugin-layer.md#host-modes-audioenginehostmode) — so there is no device to describe, only which
    // world this editor is running in.
    if (audioEngine.isHosted())
        return "Host audio";

    // An automation launch renders on a silent device -- say so explicitly rather than showing the
    // placeholder device's name and rate. A disabled engine (no device at all) still says it is off.
    if (audioEngine.usesSilentAudioDevice())
        return "Silent output (automation launch)";
    if (audioEngine.isAudioDeviceDisabled())
        return "Audio off (automation launch)";

    auto* device = audioEngine.getDeviceManager().getCurrentAudioDevice();
    if (device == nullptr)
        return {}; // No device open yet (headless/CI, or between devices) — the card hides the line.

    const double sampleRateHz = device->getCurrentSampleRate();
    const double khz = sampleRateHz / 1000.0;
    // "48 kHz" for a whole number, "44.1 kHz" when it isn't — matches how the format is normally
    // spoken, rather than always showing a decimal point.
    const juce::String khzText =
        (std::abs(khz - std::round(khz)) < 0.01) ? juce::String((int)std::round(khz)) : juce::String(khz, 1);

    const int numOutputChannels = device->getActiveOutputChannels().countNumberOfSetBits();

    // Plain ASCII separator. A "\xc2\xb7" (UTF-8 U+00B7 MIDDLE DOT) used to sit here, on the theory
    // that an escape survives a non-UTF-8 editor better than a literal byte — but the escape is the
    // same three bytes, and juce::String's `const char*` constructor decodes bytes as LATIN-1, so
    // both spellings reached the status bar as mojibake. ASCII or juce::CharPointer_UTF8; see the
    // string-literal invariant in CLAUDE.md, guarded by scripts/tests/check-nonascii-literals.test.sh.
    return device->getName() + " - " + khzText + " kHz - " + juce::String(numOutputChannels) + "ch";
}

namespace {
constexpr double kDepthFadeMs = 200.0; // inside the house 160-220 ms spec; Reduce Motion takes the plain 80 ms
}

// ---- Change callbacks: theme re-skin, and the live settings-file path ----
// ChangeListener (juce::ChangeListener override) — called when ThemeManager broadcasts.
// Implements the 3-step re-skin pass: applyTheme → sendLookAndFeelChangeMessage → repaint.
void MainComponent::changeListenerCallback(juce::ChangeBroadcaster* source) {
    // The undo manager broadcasts on every perform/undo/redo/new-transaction. This RECOMPUTES the
    // answer from the edit serial rather than blindly setting dirty, because that broadcast is
    // ASYNC (juce::ChangeBroadcaster::sendChangeMessage) and therefore always potentially stale:
    // New Patch clears the timeline and the graph — two real undoable steps — and only then resets
    // the document, so a notification for those steps is still queued when the reset runs. Setting
    // the flag on arrival would re-dirty a brand-new "Untitled" document one message-loop pass
    // after it was created; comparing serials makes the late notification a no-op instead, since
    // markDocumentClean() captured the baseline AFTER those steps.
    // Checked before the settings/theme dispatch below since it is neither of those broadcasters.
    if (source != nullptr && source == &undoManager.getUndoManager()) {
        const bool nowDirty = undoManager.getEditSerial() != savedEditSerial_;
        if (nowDirty != isDirty_) {
            isDirty_ = nowDirty;
            notifyDocumentTitleChanged();
        }
        // Every recorded edit lands here, including a cable patched on the canvas, which rebuilds no
        // components and so never reaches onGraphStructureChanged: a lane's modulator rows follow it,
        // and so do the mixer's inserts (a module patched into a track's chain shows at once).
        timelinePanel.refreshModulators();
        timelinePanel.refreshRoutingPane(); // its Input row names canvas modules
        bottomDock.rebuildIfStaleMixerViews();
        if (auto* compare = graphEditor.getCardKeyboard().getEqCompareSource())
            compare->sendChangeMessage(); // the same cable, or a strip's mute, changes what an EQ can be compared with
        if (auto* history = MainComponentUndoHistory::panelOf(*this); history != nullptr && history->isVisible())
            history->refresh(); // a new step grows in at the top; an undo dims the row it took back
        return;
    }

    // Dispatch on the source, not "assume theme": two broadcasters reach here now. A settings write
    // must NOT trigger a full re-skin (persisting a panel height or a snap division would re-theme
    // the whole window), and a theme switch must not re-read preferences.
    if (source != nullptr && source == appProperties.getUserSettings()) {
        applyNaturalScrollingPreference();
        applyZoomScrollPreference();
        applyTimelineTransportPreferences();
        applyMidiRemotePreferences();
        aiChatComponent.applyFollowUpPreference();
        applyTelemetryPreference();
        applyToolbarLabelPreference();
        // A live Preferences placement change applies immediately, no restart --
        // idempotent (mixerPlacement_ no-ops when the persisted value already matches), so this is
        // also safe against the same broadcast a DetachedPanelWindow's own bounds-persist
        // (moved()/resized()) fires on every drag frame. applyPlacementPreference() only moves the
        // Mixer between its three homes; it does NOT re-evaluate the "mixer"/"timeline" focus-
        // region guards in rebuildFocusRegions() (MainComponentFocusRegions.cpp), so without this call a
        // placement switch away from Tab would leave the "mixer" region pointing at a component
        // that's no longer showing there -- rebuild every time, same as a detach/redock.
        mixerPlacement_.applyPlacementPreference();
        // The "both places" sibling of the call above -- same idempotent-against-its-own-
        // current-state contract, so this is likewise safe against a DetachedPanelWindow's own
        // bounds-persist broadcast.
        bottomDock.applyDetachBothPlacesPreference();
        rebuildFocusRegions();
        // Piano-roll key-label mode and note colour overrides live in the same properties file —
        // re-read them on every settings write so an Appearance-tab edit shows up immediately,
        // the same "re-read on notify" treatment as the two calls above. No startup call needed:
        // TimelinePanelComponent::setApplicationProperties already does the initial load.
        timelinePanel.reloadPianoRollAppearancePrefs();

        // Meter colours live in the same properties file, and AppearanceSettingsTab has no
        // direct pointer to reach a meter painter (unlike cable colours, which push straight into
        // GraphEditor) — SettingsWindow is its own juce::DialogWindow, so a getLookAndFeel() call
        // from inside the tab is not guaranteed to resolve back to THIS AppLookAndFeel instance,
        // especially in the plugin build. Re-reading here on every settings write, same idiom as
        // the two calls above, reaches the one shared AppLookAndFeel unconditionally instead.
        // Repainting bottomDock.getMixerPanel()/timelinePanel directly (not via the component tree)
        // works whether each is currently docked or reparented into its own DetachedPanelWindow —
        // both are stable MainComponent-owned objects; Component::repaint() resolves the correct
        // top-level peer to invalidate wherever the object currently lives, not where it was
        // constructed. A drag inside the editor writes (no forced disk flush) on every frame and
        // only calls saveIfNeeded() at a gesture's commit point (see MeterColourStops.h), so this
        // branch is expected to fire at drag-frame rate without hammering disk.
        lookAndFeel->setMeterColourStopsOverride(
            synth::ui::loadMeterColourStopsOverride(*appProperties.getUserSettings()));
        bottomDock.getMixerPanel().repaint();
        timelinePanel.repaint();
        // Knob style: re-read on every write, but only re-skin when it really changed (a knob is
        // painted into each card's cached image, so a plain repaint of the window is not enough --
        // sendLookAndFeelChange() re-rasters them, and also reaches a mixer / MIDI Remote panel that
        // lives in a detached window).
        const auto knobAppearance = synth::theme::loadKnobAppearance(*appProperties.getUserSettings());
        if (!(knobAppearance == lookAndFeel->getKnobAppearance())) {
            lookAndFeel->setKnobAppearance(knobAppearance);
            if (auto* top = getTopLevelComponent())
                top->sendLookAndFeelChange();
            bottomDock.getMixerPanel().sendLookAndFeelChange();
            bottomDock.getMidiRemotePanel().sendLookAndFeelChange();
            graphEditor.getCardKeyboard().getAllEqs().refreshTheme();
        }
        // Per-module-type control styles: cards repaint only when the stored text really changed.
        const auto byType = appProperties.getUserSettings()->getValue(synth::theme::controlStyleByTypeKey());
        if (graphEditor.getProperties()[kControlStyleSeenProperty].toString() != byType) {
            graphEditor.getProperties().set(kControlStyleSeenProperty, byType);
            synth::refreshAllControlStyles(graphEditor);
        }
        return;
    }

    // Push new theme values into the LookAndFeel (colours / treatment / metrics), then
    // propagate lookAndFeelChanged() + a single repaint so every widget re-skins.
    // A Depth change cross-fades: the window as it was is pictured first and fades out over the re-skinned one
    // (docs/layout/animation.md "Depth change"). A plain theme switch leaves the depth alone and fades nothing.
    const bool depthChanged = themeManager->getActiveTheme().treatment.depth != lookAndFeel->getDepthLevel();
    if (depthChanged) {
        if (!depthFade_) {
            depthFade_ = std::make_unique<synth::ui::FadeOutPicture>();
            depthFade_->setComponentID("depthFadePicture");
            addChildComponent(*depthFade_);
        }
        depthFade_->setVisible(false); // an earlier fade still running is not part of the picture
        depthFade_->capture(*this);
    }
    lookAndFeel->applyTheme(themeManager->getActiveTheme());
    if (auto* top = getTopLevelComponent())
        top->sendLookAndFeelChange();
    syncWindowBackground();
    // A detached Timeline/Mixer/MIDI Remote window is its OWN top-level Component -- the
    // sendLookAndFeelChange() above never reaches it, so without this a theme switch made while a
    // panel is detached left its background/header icon on whichever theme was active when it was
    // last (re)built.
    bottomDock.getTimelineHost().refreshDetachedWindowTheme();
    bottomDock.getMixerHost().refreshDetachedWindowTheme();
    bottomDock.getMidiRemoteHost().refreshDetachedWindowTheme();
    bottomDock.refreshMixerMirrorWindowTheme(); // The "both places" mirror window, if open
    if (canvasWindow_ != nullptr)
        canvasWindow_->refreshTheme();
    graphEditor.getCardKeyboard().getAllEqs().refreshTheme();
    // Re-tint the toolbar / status-bar icons from the already-retinted IconLibrary cache.
    applyToolbarIcons();
    repaint();
    if (depthChanged) {
        depthFade_->toFront(false);
        depthFade_->playAt(getLocalBounds(), kDepthFadeMs);
    }
}

// Fires on EVERY keyboard-focus change in the process, not just ones inside our own regions
// (a focus change elsewhere, e.g. a native file-chooser, still reaches here) — cheap to over-fire
// since this is just repaint() calls on a handful of components, and correctness needs both the
// region losing focus and the one gaining it repainted (a still-focused root never calls repaint()
// on its own, since Component::focusGained/focusLost are no-op virtuals for most components).
// FocusChangeListener (juce::FocusChangeListener override) — fires on every keyboard-focus
// change anywhere in the process. Repaints every registered focus-region root so the accent
// outline (FocusRegion.h's paintFocusRegionOutline) tracks focus moving into or out of it; see
// FocusRegion.h's comment on paintFocusRegionOutline for why this listener is needed at all.
void MainComponent::globalFocusChanged(juce::Component*) {
    for (const auto& region : focusRegions_.getRegions())
        if (region.root != nullptr)
            region.root->repaint();
}

void MainComponent::timerCallback() {
    // Cmd-hold shortcut hints: the backstop that notices Cmd on the timer we already run (no timer of its own at rest).
    synth::ui::sampleMainWindowShortcutHints(shortcutHints_.get(), synth::ui::currentModifiers());
    undoButton.setEnabled(undoManager.canUndo());
    redoButton.setEnabled(undoManager.canRedo());

    // Message-thread driver, on the timer we already run: drains the gesture ring and polls
    // the transport (Write spans open on play; every open span commits on stop). Allocation-free
    // and — like everything else in this callback — completely silent.
    // Armed is derived here and nowhere else. Never from a doc listener: switching off commits open takes, which would
    // record an undo step inside the one that changed the mode.
    automationRecorder.setGlobalRecordEnable(synth::AutomationRecorder::anyLaneRecords(timelineDoc));
    // Not while a render plays the song: it would open the Write lanes and drop them to Touch when it ends.
    if (!isBounceInProgress_)
        automationRecorder.update();
    graphEditor.getCardKeyboard().getEqClashScan()->refresh();

    // Mirrors AutomationRecorder's own playing->stopped edge detection (see its update()) —
    // a MIDI take still open when the transport stops (the user hit Space/Stop rather than the
    // record button itself) commits exactly the same way an explicit Record-off click does. Read
    // unconditionally (cheap, lock-free) rather than only when the panel is visible: recording must
    // not depend on the timeline panel staying open.
    const auto position = audioEngine.getTransport().getDisplaySnapshot();
    // A MIDI take moves its ring into the take on every tick, panel shown or not, so the ring never fills.
    if (midiRecorder.isRecording())
        midiRecorder.drainLive();
    MainComponentPunchRecord::tick(*this); // before the rules below: a punch recording ends by its own
    if (wasTransportPlaying_ && !position.playing && midiRecorder.isRecording())
        commitMidiRecording();

    // The audio half of the same rule — COMMIT ON STOP, mirroring the MIDI one above: a take
    // still open when the transport stops (the user hit Space rather than the record button) commits
    // down the same path. Capture itself starts at the Record-on click, not here; the pre-roll is
    // trimmed at commit time from each capture's own sample-accurate anchor.
    if (wasTransportPlaying_ && !position.playing && !audioTakes_.empty())
        commitAudioRecording();

    // A device/sample-rate change strands whatever take was rolling — unlike the two commit-
    // on-stop checks above, the transport typically keeps PLAYING right through a format change (see
    // TransportService::prepare), so neither of those edge-triggered checks would ever fire. Consumed
    // once here (exchange-back-to-false, same contract as consumeFeedbackGuardTripped) and routed
    // through the SAME commit choke points a manual Record-off or a transport stop already use — see
    // AudioEngine::handleStreamFormatChange, which is what actually sets the flag, at the moment of
    // the change. Both checks can fire: an audio take can run beside MIDI takes on tracks with their
    // own input (see handleRecordToggle).
    if (audioEngine.consumeFormatChangedDuringCapture()) {
        MainComponentPunchRecord::end(*this);
        if (!audioTakes_.empty())
            commitAudioRecording();
        if (midiRecorder.isRecording())
            commitMidiRecording();
        statusBar.showMessage("Recording stopped: audio device changed");
    }

    // Autosave's gate, on the same driver — see maybeAutosave()'s own comment. Placed AFTER the
    // three commit-on-stop checks above (not before): a take that just committed on this very tick
    // must be allowed to autosave immediately, not wait for the take flag to clear on some later
    // tick, and a take still genuinely in flight must still block it.
    maybeAutosave();

    pollTransportEdits(juce::Time::getMillisecondCounter());

    // Polls BounceRunner/StemRunner's progress onto the dialog's progress bar - on the SAME 10 Hz
    // driver as everything else here, rather than a second timer just for this. exportDialog_ is a
    // SafePointer: the dialog can only go away by the user closing the (modal) window, but nothing
    // stops that from racing a tick. Only one of the two runners is ever non-null at once - see
    // isBounceInProgress_'s own comment.
    if (isBounceInProgress_ && exportDialog_ != nullptr) {
        if (bounceRunner_ != nullptr)
            exportDialog_->reportProgress(bounceRunner_->getProgress());
        else if (stemRunner_ != nullptr)
            exportDialog_->reportProgress(stemRunner_->getProgress());
    }

    // A record waiting for Play (Preferences: Record does not start playback) begins its take once the transport
    // rolls; one cancelled by other means (the indicator went off) is dropped.
    if (recordPendingPlay_) {
        if (!timelinePanel.getTransportBar().getRecordButton().getToggleState())
            recordPendingPlay_ = false;
        else if (position.playing) {
            recordPendingPlay_ = false;
            handleRecordToggle(true);
        }
    }

    wasTransportPlaying_ = position.playing;

    // Clears the count-in pre-roll's forced-on click once the transport reaches the punch-in
    // point. Gated on isRecording() so this never fires outside an actual take; idempotent
    // otherwise (setForcedOn(false) on an already-off metronome is a no-op), so polling it every
    // tick while recording costs nothing once the pre-roll has already ended. An audio take's
    // pre-roll rides the same rule, ending at its own punch-in beat.
    if ((midiRecorder.isRecording() && position.ppq >= midiRecorder.getPunchInBeat()) ||
        (!audioTakes_.empty() && position.ppq >= audioTakes_.front().punchInBeat))
        audioEngine.getMetronome().setForcedOn(false);

    // Live input. Each Audio track monitors its own input in the engine (TrackInputMonitor); what this poll keeps
    // honest is the "Record is on" flag Auto monitoring reads (handleRecordToggle raises it before the transport
    // rolls; this lowers it once nothing records any more), and it names every guard trip once: a track whose
    // input clipped too long, and the hand-patched Audio Input module's engine-wide guard.
    // See docs/architecture/audio-engine.md#input-monitoring--feedback-guard.
    audioEngine.setRecordingEngaged(recordPendingPlay_ || isRecordingActive() ||
                                    MainComponentPunchRecord::isWaiting(*this));
    audioEngine.consumeMonitorGuardTrips([this](std::int64_t trackId) {
        if (const auto* track = timelineDoc.getTrack(synth::TrackId{trackId}))
            statusBar.showMessage(track->name + " input muted - sustained clipping");
    });
    if (audioEngine.consumeFeedbackGuardTripped())
        statusBar.showMessage("Input muted - sustained clipping (feedback protection)");

    // The timeline panel's low-rate transport poll, on the same existing timer — no new
    // timer, and nothing at all when the panel is hidden (a collapsed timeline must cost exactly
    // what it did before). This is what starts/stops the playhead's playing-only display-rate strip
    // repaint; see docs/layout/animation.md.
    //
    // isTimelineShowing() is the meters' isMixerShowing() shape: the Timeline tab of a showing dock, its
    // own window, or the main area (on screen whether or not the dock is), composed from local flags
    // without walking up to a real OS peer. Deliberately not isShowing(): it additionally requires the ROOT
    // component to have a real Desktop peer (juce::Component::isShowing()'s own implementation),
    // which is never true in a headless test -- this codebase's own tests construct MainComponent
    // without ever calling addToDesktop().
    if (bottomDock.isTimelineShowing()) {
        // Device-buffer latency only. The graph's own reported latency is deliberately left out:
        // it is report-only, patch-dependent and mostly zero, whereas the output buffer is the term
        // that actually separates "rendered" from "heard".
        const double sampleRate = position.sampleRate > 0.0 ? position.sampleRate : 44100.0;
        const double outputLatencySeconds = (double)audioEngine.getOutputLatencySamples() / sampleRate;
        timelinePanel.updateFromTransport(position, outputLatencySeconds);

        // The clip lane's growing recording strips, one per take, on the same poll. Cheap and a
        // no-op when nothing is capturing — synth::ui::TimelineClipLaneArea::updateLiveRecordings()
        // repaints only when new peak buckets actually arrived, never merely because the transport moved.
        updateLiveRecordingStrips(MainComponentPunchRecord::stripBeat(*this, position.ppq));
    }

    // The status bar's transport buttons follow on every tick: they show with the timeline closed too.
    MainComponentStatusBarTransport::sync(*this);

    // The mixer's meters, on the SAME existing 10 Hz tick -- no new timer, nothing
    // at all while the mixer isn't showing ANYWHERE, exactly the Timeline panel's own precedent
    // just above (docs/layout/rendering.md: "rides MainComponent's existing 10 Hz tick,
    // only while the panel is visible"; isVisible(), not isShowing() -- see that block's own
    // comment). "showing" means docked-and-active (isMixerShowing()'s own
    // check, unchanged) OR detached into its own window (also isMixerShowing() -- Window placement
    // detaches the same host) OR the "Own panel" placement's own strip
    // (mixerPlacement_.isOwnPanelShowing()) -- a detached/own-panel mixer previously never ticked
    // at all, even fully on screen, because the OLD check only ever looked at this DOCKED
    // component's own tab/visibility state.
    if (bottomDock.isMixerShowing() || mixerPlacement_.isOwnPanelShowing())
        bottomDock.refreshMeters();

    // Same "existing 10 Hz tick, only while showing" shape as the mixer meters above -- well
    // under the design doc's <=30 Hz cap, and no free-running timer of its own. MidiRemote has
    // no Own-panel-style placement, so isMidiRemoteShowing() alone (docked-and-active OR
    // detached) is the whole gate (see docs/control/midi-remote-ui.md#surface-centre).
    if (bottomDock.isMidiRemoteShowing())
        bottomDock.refreshMidiRemoteActivity();

    // Status bar polls at 5 Hz (every 2nd tick of the 10 Hz timer). update() is gated — it
    // only repaints the status bar when a displayed value actually changes. ZERO logging.
    if (++statusBarTickCount_ >= 2) {
        statusBarTickCount_ = 0;
        // Hosted (plugin) mode has no device manager of its own — the host owns the device, so
        // getCpuUsage() would report a constant 0. Show 0 rather than a misleading reading.
        const float cpu = audioEngine.isHosted() ? 0.0f : (float)(audioEngine.getDeviceManager().getCpuUsage() * 100.0);
        statusBar.update(cpu, audioEngine.getDisplayVoiceCount(), currentPatchName_);

        // The round-trip readout, on the same 5 Hz tick.
        updateRoundTripLatencyReadout();

        // The always-visible transport cluster (play/stop + position + BPM) — fed from `position`,
        // which is read UNCONDITIONALLY above (before the timelinePanel.isVisible() guard), so this
        // is identical whether the timeline panel is open or closed; see docs/layout/chrome.md. Reuses
        // TimelineTransportBar's own static formatBarBeat() for the "bar.beat.ticks" text rather
        // than reimplementing it — StatusBarComponent can't call it itself (Core cannot depend on
        // AppUI), so this is the one call site that does the formatting.
        statusBar.updateTransport(position.playing,
                                  synth::ui::TimelineTransportBar::formatBarBeat(
                                      position.ppq, position.timeSigNumerator, position.timeSigDenominator,
                                      position.barStartPpq, position.barIndex),
                                  position.bpm);
    }
}

// Status-bar round-trip readout. Called from the 5 Hz poll and from any
// hosted-plugin latency change (which moves the graph term of the sum between polls).
void MainComponent::updateRoundTripLatencyReadout() {
    // Gated by its own string diff inside StatusBarComponent — so calling it more
    // often than the 5 Hz poll (a hosted plugin's latency change does) costs nothing when
    // the number has not moved. Hosted mode has no device of ours to report a round trip for (the
    // host owns both ends), so it shows the placeholder rather than a made-up 0.0 ms.
    const double statusRate = audioEngine.getTransport().getPositionSnapshot().sampleRate;
    const double roundTripMs =
        statusRate > 0.0 ? 1000.0 * (double)audioEngine.getRecordingLatencySamples() / statusRate : 0.0;
    statusBar.updateRoundTripLatency(roundTripMs, !audioEngine.isHosted());
}

// ---- Hosted-plugin latency compensation ----

// Installs MainComponent's onLatencyChanged / onInstanceGoing / onInstancePublished callbacks on every
// HostedPluginModule in the graph. Idempotent, run from GraphEditor::onGraphStructureChanged —
// the one hook every node-adding path already goes through. Never touches onInstanceChanged,
// which HostedPluginEditorWindow owns.
void MainComponent::installHostedPluginObservers() {
    for (auto* node : audioEngine.getGraph().getNodes()) {
        if (node == nullptr)
            continue;
        auto* hosted = dynamic_cast<synth::HostedPluginModule*>(node->getProcessor());
        if (hosted == nullptr)
            continue;

        // SEPARATE slots, none of them onInstanceChanged — that one belongs to
        // HostedPluginEditorWindow and reassigning it here would close the user's plugin
        // window on the next graph change.
        hosted->onLatencyChanged = [this] { rebuildGraphForLatencyChange(); };
        hosted->onInstancePublished = [this] {
            // A lane bound to a hosted-plugin parameter cannot resolve until the instance exists,
            // so re-run the reconcile when an async load completes — otherwise the lane sits
            // orphaned until some unrelated graph edit happens to trigger the next pass.
            reconcileTimelineBindingsOnly();
            // Always, not only when the reconcile changed the doc: a plugin back from sleep or a reload finds its
            // lanes as they were, and they still have to be bound to the new instance's parameters.
            publishTimelineAndRebindRecorder();
            // ...and a publish takes the node's latency 0 -> N, so the graph's compensation delays
            // are stale for exactly the same reason a runtime change leaves them stale.
            rebuildGraphForLatencyChange();
        };
        hosted->onInstanceGoing = [this] {
            // The instance no longer resolves, so each re-bind leaves its parameters out while they are still alive to
            // be unhooked from. The doc is not touched: its lanes wait for the next instance. The drain comes last:
            // when it returns, no block still runs on a table that names them.
            publishTimelineAndRebindRecorder();
            remoteEngine.endAllGestures();
            remoteEngine.reconcile(audioEngine.getGraph());
            audioEngine.drainAudioCallbacks();
        };
        hosted->onModSlotsUnresolved = [this, nodeId = node->nodeID](const juce::StringArray& paramIds) {
            removeUnresolvedHostedModCables(nodeId, paramIds);
        };
    }
}

// The plugin was replaced or updated and some modulated parameters no longer exist. Their cables would drive
// nothing, so they go, as ONE undo step, and a toast says so with an Undo (putting the old plugin back first makes
// the restored cables live again). Cables on parameters that still exist were kept by the module itself.
void MainComponent::removeUnresolvedHostedModCables(juce::AudioProcessorGraph::NodeID nodeId,
                                                    const juce::StringArray& paramIds) {
    auto* node = audioEngine.getGraph().getNodeForId(nodeId);
    auto* hosted = node != nullptr ? dynamic_cast<synth::HostedPluginModule*>(node->getProcessor()) : nullptr;
    if (hosted == nullptr)
        return;
    std::vector<juce::AudioProcessorGraph::NodeID> doomed;
    for (const auto& routing : audioEngine.getActiveModRoutings())
        if (routing.destNodeID == nodeId && paramIds.contains(hosted->modSlotParamId(routing.destChannelIndex)))
            doomed.push_back(routing.attenuverterNodeID);
    if (doomed.empty())
        return;

    undoManager.recordGraphAndMacroChange(audioEngine.getGraph(), graphEditor.getMacros(), [this, &doomed] {
        for (const auto atten : doomed)
            audioEngine.removeModRouting(atten);
    });
    graphEditor.updateComponents();
    const int count = (int)doomed.size();
    toast_->show(
        synth::ToastSurface::canvas,
        (count == 1 ? juce::String("Removed 1 mod cable") : "Removed " + juce::String(count) + " mod cables") +
            ": the plugin no longer has that parameter",
        "Undo", [this] { undoManager.undo(); }, "Put the mod cables back");
}

/** Rebuilds the graph's render sequence so JUCE re-derives its parallel-path delay
 *  compensation from the nodes' CURRENT latencies, then refreshes the status bar's round-trip
 *  readout. Public so a test can drive the exact path a hosted plugin's callback drives. */
void MainComponent::rebuildGraphForLatencyChange() {
    // juce::AudioProcessorGraph bakes {bus layout, latencySamples} per node into
    // its render sequence and only re-derives the parallel-path compensation delays when that
    // sequence is rebuilt — so without this, a plugin reporting 512 samples of lookahead is simply
    // uncompensated and its branch of the patch drifts against every parallel one. rebuild() is
    // public, message-thread-safe (it dispatches to the message thread if called from anywhere
    // else) and a no-op when nothing about the sequence actually changed.
    //
    // Host-agnostic: in a plugin build this is our own INNER graph, which we own in both modes.
    audioEngine.getGraph().rebuild();

    // The graph term of AudioEngine::getRecordingLatencySamples() just moved, so the status bar's
    // number is wrong until its next poll. Same feed as that poll, not a second one.
    updateRoundTripLatencyReadout();
}

// AIIntegrationService::Listener
void MainComponent::aiPatchAboutToApply() {
    // Runs synchronously before the AI patch clears/rebuilds the graph. Detach module components now so
    // their ScopeComponent timers stop and no component references a soon-to-be-freed VisualBuffer.
    graphEditor.detachAllModuleComponents();
    // Everything the apply writes into parameters is programmatic. Assignment closes any scope an
    // earlier, failed apply abandoned (see the member's comment).
    aiApplyScope = std::make_unique<ProgrammaticApplyScope>(*this);
}

// A version step, a card's Undo or Apply again: only the cards of the nodes it frees go, so the rest keep their
// components and glide (AppUndoManager::runAsRestore).
void MainComponent::aiRestoreAboutToStart() { aiApplyScope = std::make_unique<ProgrammaticApplyScope>(*this); }

void MainComponent::aiNodesAboutToGo(const std::vector<juce::AudioProcessorGraph::NodeID>& nodes) {
    graphEditor.detachModuleComponentsFor(nodes);
}

void MainComponent::aiPatchApplied() {
    aiApplyScope.reset();
    ensureCanvasShowing();
    // Inside a restore bracket the cards must be there when it closes: that is when it looks at where everything went.
    // One message later there would be a frame of empty canvas and nothing left to glide.
    const bool inBracket = undoManager.isRestoring();
    if (inBracket)
        undoManager.refreshCanvasInRestore();
    // The graph is fully applied by the time this fires (on the initial apply AND on undo/redo,
    // which reuse this pair as their restore hooks), so bindings can be reconciled straight away —
    // no need to wait for the async updateComponents() below.
    reconcileTimelineAfterGraphChange();
    // No rename here: this pair also runs on undo and redo, and an AI edit must not rename the project;
    // a song build names an unnamed project via nameProjectIfUnnamed.
    if (inBracket)
        return;
    juce::Component::SafePointer<MainComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis]() {
        if (auto* self = safeThis.getComponent())
            self->graphEditor.updateComponents();
    });
}

// Mirrors the loadButton factory-preset call site exactly (load + patch-name update), so
// tests can verify the patch-name side effect without driving the async PopupMenu.
void MainComponent::simulateLoadFactoryPresetForTest(int index) {
    auto presets = synth::PresetManager::getPresetList();
    if (index < 0 || index >= presets.size())
        return;
    loadFactoryPresetAtIndex(index);
    setCurrentPatchName(presets[index].name);
}

// One choke point for "load factory preset N + keep the timeline in step", shared by the Load
// menu and simulateLoadFactoryPresetForTest.
void MainComponent::loadFactoryPresetAtIndex(int index) {
    ProgrammaticApplyScope guard(*this);
    const bool loaded = graphEditor.loadFactoryPreset(index);
    reconcileTimelineAfterGraphChange();
    // A factory preset is not the bundle that was open, so the next Cmd+S must prompt for a new
    // location rather than silently overwrite it — same reasoning as the newPatch case's "A new
    // document is not the old bundle" comment. The timeline stays, so its audio files are still in that bundle.
    if (currentBundleDir_ != juce::File())
        assetSourceDir_ = currentBundleDir_;
    currentBundleDir_ = juce::File();
    refreshAssetRoots();
    if (loaded)
        dropDiscardedAutosave();
    // NOT markDocumentClean(), unlike newPatch/open/save. A factory preset replaces the GRAPH and
    // leaves the live timeline exactly where it was, so "this document now matches something on
    // disk" would be a lie the moment the timeline holds anything: an unsaved arrangement would
    // survive the load with the dirty flag cleared, and quitting after that would discard it
    // without ever asking. The load records no undo transaction of its own (it goes through
    // PresetManager, not AppUndoManager), so leaving the flag alone is also accurate in the other
    // direction - a clean document stays clean, a dirty one stays dirty.
}

// Shared by the Load menu's own factory-preset branch and the welcome screen's "Open
// our default project" button (index 0). hideWelcomeScreen() is the LAST line inside `proceed` —
// never before or after guardUnsavedChanges() itself — so a Cancel answer leaves the welcome screen
// exactly as it was (see DirtyDocumentIsGuardedBeforeWelcomeScreenReplacesIt in
// WelcomeScreenTests.cpp).
// Guarded factory-preset load, shared by the Load menu's own preset branch and the
// welcome screen's "Open our default project" button (index 0). hideWelcomeScreen() runs as the
// LAST line inside the guard's `proceed` continuation — never before or after
// guardUnsavedChanges() itself — so a Cancel answer leaves the welcome screen exactly as it was
// (see DirtyDocumentIsGuardedBeforeWelcomeScreenReplacesIt in WelcomeScreenTests.cpp).
//
// `isNewDocument` is true ONLY for the welcome screen's call (a brand-new, unsaved
// document, so new projects use the new law) and false for the Load
// menu's (a factory preset swapped into whatever project is already open, which must leave that
// project's own pan law alone — same reason the load below never clears the dirty flag). Set
// inside `proceed`, not before the guard: a Cancel answer must leave the current project,
// including its pan law, completely untouched.
void MainComponent::loadPresetGuarded(int index, bool isNewDocument) {
    auto presets = synth::PresetManager::getPresetList();
    if (index < 0 || index >= presets.size())
        return;
    guardUnsavedChanges("Loading a preset", [this, presets, index, isNewDocument] {
        statusBar.showMessage("Loading preset...");
        loadFactoryPresetAtIndex(index);
        if (isNewDocument)
            audioEngine.setMixerPanLaw(synth::MixerPanLaw::Compensated);
        setCurrentPatchName(presets[(size_t)index].name);
        statusBar.showMessage("Loaded: " + presets[(size_t)index].name);
        countUsage(synth::telemetry::Feature::PresetLoaded); // a user loaded a factory preset
        hideWelcomeScreen();
    });
}

// Shared by the Load menu's "Recent Projects" submenu and the welcome screen's recent-
// project rows. Goes through openFromFile like every other recent-project open, so autosave
// recovery and the bundle/plain-preset split both apply unchanged — see openFromFile/
// loadBundleFromFile/loadAutosaveFromFile's own hideWelcomeScreen() calls on their success paths.
// Guarded recent-project open, shared by the Load menu's "Recent Projects" submenu
// and the welcome screen's recent-project rows. Goes through openFromFile like every other
// recent-project open, so autosave recovery and the bundle/plain-preset split both apply
// unchanged.
void MainComponent::openRecentProjectGuarded(const juce::File& file) {
    guardUnsavedChanges("Opening a recent project", [this, file] { openFromFile(file); });
}

// A project handed to the app from outside (a command-line argument, or the OS opening a file with it).
// The same guarded path as every other Open, so unsaved changes are asked about first; a successful bundle
// load hides the welcome screen itself (loadBundleFromFile / loadAutosaveFromFile).
void MainComponent::openProjectFromCommandLine(const juce::File& bundle) {
    guardUnsavedChanges("Opening a project", [this, bundle] { openFromFile(bundle); });
}

// Guards BEFORE the dialog opens — the chooser itself is the post-guard half, below.
// The patch half. Opens a `.json` preset, then asks whether to REPLACE the current
// patch or ADD the loaded one on top of it (promptPatchLoadMode, the patchLoadPrompt seam).
void MainComponent::openPresetFromFile() {
    // No top-level guard here. Loading a patch first offers to REPLACE or APPEND onto the
    // current patch; only the destructive REPLACE arm guards unsaved changes (an append keeps them),
    // so the guard lives inside the Replace branch, reached after the user picked a file.
    launchOpenPresetChooser();
}

// The whole-project half of the Load menu. openPresetFromFile opens a plain `.json`
// patch; this opens a `.agsproj` bundle (graph + timeline) by letting the user select a
// DIRECTORY (the bundle's folder). Same async shape, and the guard runs before the chooser.
void MainComponent::openProjectFromFile() {
    guardUnsavedChanges("Opening a project", [this] { launchOpenProjectChooser(); });
}

// The patch half - a plain `.json` preset, an ordinary file pick (never a directory). Once
// the user has chosen a file, promptPatchLoadMode asks whether to REPLACE the current patch or add
// the loaded one on top of it; openFromFile() branches on that flag.
// The post-guard half of openPresetFromFile() — launches the actual chooser. Split out so
// guardUnsavedChanges can run BEFORE the dialog opens rather than after the user has already
// picked a file.
void MainComponent::launchOpenPresetChooser() {
    fileChooser = std::make_unique<juce::FileChooser>("Load Patch", patchDialogDirectory(), "*.json");
    auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    fileChooser->launchAsync(flags, [this](const juce::FileChooser& fc) {
        auto file = fc.getResult();
        if (file != juce::File{})
            promptPatchLoadMode([this, file](PatchLoadMode mode) {
                switch (mode) {
                case PatchLoadMode::Cancel:
                    return;
                case PatchLoadMode::Append: // keep the current patch, add on top
                    openFromFile(file, /*append=*/true);
                    return;
                case PatchLoadMode::Replace: // destructive, so guard unsaved changes
                default:
                    guardUnsavedChanges("Replacing the patch", [this, file] { openFromFile(file, /*append=*/false); });
                }
            });
    });
}

// The project half - a `.agsproj` bundle is a DIRECTORY (project.json + Audio/ + Peaks/),
// so the browser must let the user pick a directory.
// The post-guard half of openProjectFromFile() — patches open a `.json` FILE, projects
// open a `.agsproj` DIRECTORY, so each gets its own chooser (and its own filter + selection
// mode) rather than one combined `.json;*.agsproj` browser that conflated the two.
void MainComponent::launchOpenProjectChooser() {
    // Empty filter: an extension filter (e.g. `*.agsproj`) would make a macOS NSOpenPanel restrict
    // selection to that file name and refuse to let the user pick the folder itself. No filter lets
    // the OS list directories; openFromFile() is the one gate that validates the pick is a bundle.
    fileChooser = std::make_unique<juce::FileChooser>(
        "Load Project", synth::ProjectBundle::getDefaultProjectsDirectory(), juce::String());
    auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories;
    fileChooser->launchAsync(flags, [this](const juce::FileChooser& fc) {
        auto file = fc.getResult();
        if (file != juce::File{})
            openFromFile(file);
    });
}

// Cmd+S's decision (see the header comment): resave silently to the remembered bundle when one is
// open and the caller isn't forcing the chooser, otherwise prompt. The suggested name defaults to
// `.agsproj` — not because the filter forbids `.json` (it still lists both, and saveToFile still
// branches on whatever extension comes back), but because a first-time saver who just hits Enter
// should land on the bundle format, which is what actually keeps the timeline.
// Cmd+S's actual decision: resave silently to the remembered bundle when one is open and
// `forceChooser` is false, otherwise prompt (defaulting the suggested name to `.agsproj`, which
// is what steers a first save toward the bundle format instead of the legacy plain preset).
// `forceChooser` is what "Save Project As" (Cmd+Shift+S) sets to always prompt even with a bundle
// already open. `onFinished` (optional) reports whether the save actually happened: false for a
// cancelled chooser AND for a save that ran but failed — the unsaved-changes guard's Save arm
// is the only caller that supplies it, since every other call site (menu/toolbar) has nothing
// waiting on the outcome.
void MainComponent::performSaveProject(bool forceChooser, std::function<void(bool saved)> onFinished) {
    if (!forceChooser && currentBundleDir_ != juce::File() && synth::ProjectBundle::isBundle(currentBundleDir_)) {
        const bool ok = saveToFile(currentBundleDir_);
        if (onFinished)
            onFinished(ok);
        return;
    }

    const auto suggested = synth::ProjectBundle::getDefaultProjectsDirectory().getChildFile(
        currentPatchName_ + synth::ProjectBundle::kBundleExtension);
    // Bundle-only filter: with "*.json;*.agsproj" the macOS panel appended the FIRST listed type to
    // a bare typed name, so "Save Project As" silently wrote a plain .json patch.
    fileChooser = std::make_unique<juce::FileChooser>("Save Project", suggested, "*.agsproj");
    auto flags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles;
    fileChooser->launchAsync(flags, [this, onFinished](const juce::FileChooser& fc) {
        auto file = fc.getResult();
        if (file == juce::File{}) {
            if (onFinished)
                onFinished(false);
            return;
        }
        // Whatever the user typed (no extension, or a stray .json), this command saves a project.
        if (file.getFileExtension() != synth::ProjectBundle::kBundleExtension)
            file = file.withFileExtension(synth::ProjectBundle::kBundleExtension);
        const bool ok = saveToFile(file);
        if (onFinished)
            onFinished(ok);
    });
}

// The legacy patch-only export — see the header comment for why this calls graphEditor.savePreset
// directly rather than saveToFile: exporting a snapshot from an open bundle must never look like
// the project itself was (re)saved.
// The legacy patch-only export: calls graphEditor.savePreset directly (never saveToFile), so
// exporting a snapshot from an open BUNDLE project never renames the window title, mutates
// currentBundleDir_, or touches isDirty_ — it's a side export, not a change of what document is
// open.
void MainComponent::exportPatchOnly(const juce::File& file) {
    if (!graphEditor.savePreset(file)) {
        statusBar.showMessage("Export failed: could not write " + file.getFileName());
        return;
    }
    countUsage(synth::telemetry::Feature::PresetSaved); // a user exported a patch file
    statusBar.showMessage("Exported patch: " + file.getFileNameWithoutExtension());
}

// The folder the patch dialogs (Open Patch..., Export Patch Only...) start in, per the "Patch save
// location" preference (synth::PatchSaveLocation): the open project's Patches folder, the shared
// one, or the user's own; per-project falls back to the shared folder while no project is saved.
juce::File MainComponent::patchDialogDirectory() {
    return synth::PatchSaveLocation::resolveFromSettings(appProperties.getUserSettings(), currentBundleDir_,
                                                         synth::ProjectBundle::getDefaultProjectsDirectory());
}

// The chooser-launching wrapper the "Export Patch Only" menu item actually calls.
void MainComponent::promptExportPatchOnly() {
    const auto suggested = patchDialogDirectory().getChildFile(currentPatchName_ + ".json");
    fileChooser = std::make_unique<juce::FileChooser>("Export Patch Only", suggested, "*.json");
    auto flags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles;
    fileChooser->launchAsync(flags, [this](const juce::FileChooser& fc) {
        auto file = fc.getResult();
        if (file != juce::File{})
            exportPatchOnly(file);
    });
}

static constexpr const char* kNoExportWhileRecording = "Can't export while recording";

// The offline bounce/export flow: show the options dialog, then drive a BounceRunner from
// what it reports. See Source/Transport/BounceRunner.h and Source/UI/Chrome/ExportAudioDialog.h for why
// the render is chunked rather than blocking, and docs/architecture/project-bundle.md#autosave-and-crash-recovery for
// the full design. The "Export Audio..." menu item's handler: shows synth::ui::ExportAudioDialog, then drives a
// BounceRunner from its options. See Source/UI/ExportAudioDialog.h.
void MainComponent::promptExportAudio() {
    if (isBounceInProgress_)
        return; // the command is reported inactive while one is running - see getCommandInfo.
    if (isRecordingActive()) {
        statusBar.showMessage(kNoExportWhileRecording);
        return;
    }

    const double arrangementEndBeat = timelineDoc.getArrangementEndBeat();
    const auto position = audioEngine.getTransport().getPositionSnapshot();
    // "Current loop range" is offered as a bounce range whenever the loop LOCATORS describe a
    // non-degenerate region, independent of whether looping is currently ARMED. The region
    // is the source, not the live loop: a disengaged loop still names a real span. TransportService
    // always carries a valid [start, end) (its own default is [0, 4)), so only a collapsed region
    // (end <= start) disables the option; there is no separate "locators unset" state to detect. A
    // bounce renders that span linearly regardless (BounceExporter unloops for the duration and
    // restores it), so arming state never changes what lands in the file.
    const bool hasLoopRange = position.loopEndPpq > position.loopStartPpq;
    const bool projectIsSaved = currentBundleDir_ != juce::File() && synth::ProjectBundle::isBundle(currentBundleDir_);

    auto* dialog = new synth::ui::ExportAudioDialog(
        arrangementEndBeat, hasLoopRange, position.loopStartPpq, position.loopEndPpq, position.bpm, projectIsSaved,
        resolveExportSubdirectory(currentBundleDir_, kExportsFolderName), currentPatchName_);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(dialog);
    options.dialogTitle = dialog->getWindowTitle();
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    // ExportAudioDialog's own keyPressed() override is the ONE Escape route (page-aware —
    // it must route to onCancelRender, not onRequestClose, while a bounce is in flight; see its
    // own comment) — not juce::DialogWindow's default, which cannot tell the two pages apart and
    // would silently orphan a running render.
    options.escapeKeyTriggersCloseButton = false;
    auto* window = synth::ui::PopupMotion::launchDialog(options);
    exportDialog_ = dialog;

    dialog->onRequestClose = [window] {
        if (window != nullptr)
            synth::ui::PopupMotion::dismissModal(*window);
    };
    dialog->onCancelRender = [this] {
        if (bounceRunner_ != nullptr)
            bounceRunner_->cancel();
    };
    dialog->onExport = [this, dialog](synth::BounceOptions bounceOptions, juce::File destination) {
        if (isRecordingActive()) { // a take can start while the dialog is open
            statusBar.showMessage(kNoExportWhileRecording);
            return;
        }
        // Publish unconditionally right before rendering rather than gate on "was it ever
        // published": publishTimeline is cheap and always correct to re-call (see its own header
        // comment), and this makes a stale-binding bug impossible instead of merely detected.
        publishTimelineAndRebindRecorder();

        isBounceInProgress_ = true;
        dialog->showProgressPage();

        bounceRunner_ = std::make_unique<synth::BounceRunner>(audioEngine, destination, bounceOptions,
                                                              [this](synth::BounceResult result) {
                                                                  isBounceInProgress_ = false;
                                                                  bounceRunner_.reset();
                                                                  // exportDialog_ is a SafePointer: if the window was
                                                                  // somehow closed while the render was still going (a
                                                                  // bounce keeps running to completion regardless - it
                                                                  // is owned by MainComponent, not by the dialog), this
                                                                  // is simply null rather than dangling, and the two
                                                                  // lines above are still what matters: the flag clears
                                                                  // and the next Export Audio is not permanently locked
                                                                  // out.
                                                                  if (exportDialog_ != nullptr)
                                                                      exportDialog_->reportComplete(result);
                                                                  statusBar.showMessage(result.message);
                                                              });
    };

    // Genuinely modal, not just visible - New Patch/Open/Load preset/Quit refuse to run while
    // isBounceInProgress_ is true (see guardUnsavedChanges), but nothing stops the user from
    // reaching them if the window itself is merely floating. enterModalState's `deleteWhenDismissed`
    // means the window (and dialog) are freed once exitModalState() runs above.
    window->enterModalState(true, nullptr, true);
}

// The stem export flow (docs/mixer/stem-export.md) — the same options dialog as Export Audio,
// opened in its stems mode, driving a StemRunner instead of a BounceRunner. Mirrors
// promptExportAudio() above closely on purpose: same modal choreography, same isBounceInProgress_
// gate (shared across both — see its own comment), same progress polling in timerCallback().
// The "Export Stems..." menu item's handler (docs/mixer/stem-export.md): same
// synth::ui::ExportAudioDialog, opened in its stems mode, driving a StemRunner instead of a
// BounceRunner. Shows a status message instead of opening the dialog when the patch has no
// mixer channels yet (synth::StemExporter::hasChannelStrips).
void MainComponent::promptExportStems() {
    if (isBounceInProgress_)
        return; // the command is reported inactive while one is running - see getCommandInfo.
    if (isRecordingActive()) {
        statusBar.showMessage(kNoExportWhileRecording);
        return;
    }

    // A patch with no mixer channels has nothing to export - tell the user why instead of opening
    // a dialog whose render would just fail with the same message once Export is pressed.
    if (!synth::StemExporter::hasChannelStrips(audioEngine)) {
        statusBar.showMessage(synth::StemExporter::kNoChannelsMessage);
        return;
    }

    const double arrangementEndBeat = timelineDoc.getArrangementEndBeat();
    const auto position = audioEngine.getTransport().getPositionSnapshot();
    const bool hasLoopRange = position.loopEndPpq > position.loopStartPpq;
    const bool projectIsSaved = currentBundleDir_ != juce::File() && synth::ProjectBundle::isBundle(currentBundleDir_);

    auto* dialog = new synth::ui::ExportAudioDialog(
        arrangementEndBeat, hasLoopRange, position.loopStartPpq, position.loopEndPpq, position.bpm, projectIsSaved,
        resolveExportSubdirectory(currentBundleDir_, kExportsFolderName), currentPatchName_, /*stemsMode=*/true);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(dialog);
    options.dialogTitle = dialog->getWindowTitle();
    options.componentToCentreAround = this;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.escapeKeyTriggersCloseButton = false;
    auto* window = synth::ui::PopupMotion::launchDialog(options);
    exportDialog_ = dialog;

    dialog->onRequestClose = [window] {
        if (window != nullptr)
            synth::ui::PopupMotion::dismissModal(*window);
    };
    dialog->onCancelRender = [this] {
        if (stemRunner_ != nullptr)
            stemRunner_->cancel();
    };
    dialog->onExport = [this, dialog](synth::BounceOptions bounceOptions, juce::File destinationFolder) {
        if (isRecordingActive()) { // a take can start while the dialog is open
            statusBar.showMessage(kNoExportWhileRecording);
            return;
        }
        publishTimelineAndRebindRecorder();

        isBounceInProgress_ = true;
        dialog->showProgressPage();

        stemRunner_ = std::make_unique<synth::StemRunner>(
            audioEngine, destinationFolder, bounceOptions,
            [this](synth::StemResult result) {
                isBounceInProgress_ = false;
                stemRunner_.reset();
                if (exportDialog_ != nullptr)
                    exportDialog_->reportComplete(result.ok, result.message);
                statusBar.showMessage(result.message);
            },
            /*chunkBlocks=*/64, /*tickMs=*/10,
            // Names each stem after the track that feeds it (see docs/mixer/stem-export.md).
            &timelineDoc);
    };

    window->enterModalState(true, nullptr, true);
}
