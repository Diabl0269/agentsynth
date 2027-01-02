// MainComponentFileIO.cpp — MainComponent's save/open file I/O (.json patch and .agsproj
// bundle), autosave-recovery and patch-load-mode prompts, and the document-lifecycle helpers
// (dirty tracking, guardUnsavedChanges, autosave scheduling). MainComponent is declared in
// MainComponent.h; the rest of its implementation lives in the sibling MainComponent*.cpp units
// next to this one.
#include "AI/KnowledgeStore.h"
#include "AudioEngine/AudioEngine.h"
#include "LaneHomeModel.h"
#include "MainComponent.h"
#include "MainComponentAudioImport.h"
#include "MainComponentInternal.h"
#include "Mixer/MixerSends/MixerBusHead.h"
#include "Plugin/Hosting/HostedPluginBackend.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ProjectLoad/ProjectLoadPipeline.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"

#include "MainComponentProjectTemplates.h"
#include "MainComponentPunchRecord.h"
#include "MainComponentReviewChat.h"
#include "Project/ProjectTemplates.h"
#include "ProjectBundle.h"
#include "Timeline/AssetManager.h"
#include "UI/Chrome/SaveTemplateDialog.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include "UI/ModuleViews/EQScan/EqClashScan.h"
#include "UserSettings.h"

namespace {

// Autosave preferences, read directly (no cached member — the 10 Hz timerCallback() cost of a
// juce::PropertiesFile lookup is negligible, and a direct read means Preferences can never go stale
// between a settings write and the next tick). Duplicated from PreferencesSettingsTab's own key
// constants, the same "one-line string not worth a header dependency" reasoning as
// kNaturalScrollingKey there. DEFAULT ON at 2 minutes: autosave is a safety net, not an opt-in.
constexpr const char* kAutosaveEnabledKey = "autosaveEnabled";
constexpr const char* kAutosaveIntervalMinutesKey = "autosaveIntervalMinutes";
constexpr int kDefaultAutosaveIntervalMinutes = 2;
// Cubase-style rotating backup history (see ProjectBundle::saveAutosave) - how many PREVIOUS
// sidecars are kept as numbered autosave-<n>.json files alongside the live autosave.json. 0
// disables rotation (plain overwrite); clamped to [0, 50] the same way the combo/slider limits it.
constexpr const char* kAutosaveBackupCountKey = "autosaveBackupCount";
constexpr int kDefaultAutosaveBackupCount = 5;

} // namespace

// ---- Save / open: one `.json` preset path, one `.agsproj` bundle path ----

// `file` is whatever the chooser returned; the .agsproj branch is what makes a bundle a bundle.
// Returns whether the save actually succeeded — guardUnsavedChanges' Save arm only continues
// past a save that returned true.
bool MainComponent::saveToFile(const juce::File& file) {
    statusBar.showMessage("Saving...");

    if (file.getFileExtension() == synth::ProjectBundle::kBundleExtension) {
        // Adopt any Recordings/-convention takes (recorded before this project had ever
        // been saved) into THIS bundle's own Audio/ BEFORE serialising below, so project.json is
        // written with the post-adoption refs — the reserved Recordings/ prefix must never end up
        // inside a saved bundle. A plain, direct doc mutation: saving must never create undo
        // history (see synth::AssetManager::adoptRecordingsAssets's own comment). Safe to call
        // every save, including a resave with nothing left to adopt (a no-op — see that method).
        const auto recordingsRoot = synth::userSettingsRootDirectory().getChildFile(detail::kRecordingsFolderName);
        // A take still rolling writes into the old bundle, so it ends here and its file comes along with the rest.
        if (isRecordingActive() && currentBundleDir_ != juce::File() && file != currentBundleDir_)
            handleRecordToggle(false);
        const auto timelineBeforeSave = timelineDoc.toVar();
        const auto revisionBeforeSave = timelineDoc.getRevision();
        // Save As to a different bundle: bring the clips' Audio/ + Peaks/ along, or the new project
        // would point at files that only exist in the old one. Old files are never deleted. BEFORE the
        // adoption: an adopted take has an "Audio/" ref too, and must not be looked up in the old bundle.
        synth::AssetManager::carryAssetsToBundle(timelineDoc, assetBundleDir(), file);
        synth::AssetManager::adoptRecordingsAssets(timelineDoc, recordingsRoot, file);

        // The bundle carries the graph, timeline AND macros; PatchDocument comes from the graph
        // editor so the unknown-top-level-key stash a plain preset load filled is re-merged here too.
        const synth::ViewDoc canvasView = graphEditor.getViewDoc();
        const synth::KnowledgeProjectDoc knowledgeDoc = aiChatComponent.getKnowledgeStore().projectDoc();
        const auto result = synth::ProjectBundle::save(
            file, audioEngine.getGraph(), timelineDoc, graphEditor.getPatchDocument(), graphEditor.getMacros(),
            midiRemoteDoc, audioEngine.getMixerPanLaw(), &bottomDock.getMixerPanel().getViewDoc(),
            &audioEngine.getTransport().getDocumentState(), &canvasView, &knowledgeDoc);
        if (!result.ok) {
            // The document did not become this bundle, so its refs go back to the files they still play from.
            if (timelineDoc.getRevision() != revisionBeforeSave && timelineDoc.fromVar(timelineBeforeSave))
                reconcileTimelineAfterGraphChange();
            statusBar.showMessage("Save failed: " + result.message);
            return false;
        }
        // From here on this document IS a bundle, so the next take is written into it
        // (Audio/ + Peaks/) rather than into app data.
        currentBundleDir_ = file;
        assetSourceDir_ = juce::File();
        refreshAssetRoots(); // Clip playback resolves against the bundle we just became
        // A fresh explicit save supersedes any pending autosave sidecar — project.json now carries
        // everything the sidecar would have offered to recover.
        synth::ProjectBundle::discardAutosave(file);
        recentProjects.addProject(file);
        saveRecentProjects();
        // Clear BEFORE setCurrentPatchName, which is what fires the title notify — the notify must
        // see the just-saved, clean state.
        markDocumentClean();
        setCurrentPatchName(file.getFileNameWithoutExtension());
        statusBar.showMessage("Saved: " + file.getFileNameWithoutExtension());
        countUsage(synth::telemetry::Feature::PresetSaved); // a user save of a project bundle succeeded
        return true;
    }

    // Plain preset save — byte-identical to what it has always written.
    if (!graphEditor.savePreset(file)) {
        statusBar.showMessage("Save failed: could not write " + file.getFileName());
        return false;
    }
    markDocumentClean();
    setCurrentPatchName(file.getFileNameWithoutExtension());
    statusBar.showMessage("Saved: " + file.getFileNameWithoutExtension());
    countUsage(synth::telemetry::Feature::PresetSaved); // a user save of a plain patch succeeded
    return true;
}

bool MainComponent::openFromFile(const juce::File& file, bool append) {
    statusBar.showMessage("Loading preset...");

    if (file.isDirectory() || file.getFileExtension() == synth::ProjectBundle::kBundleExtension) {
        if (!synth::ProjectBundle::isBundle(file)) {
            statusBar.showMessage("Not a project bundle: " + file.getFileName());
            return false;
        }

        // A prior session left a sidecar this bundle's project.json has never seen (autosave, or a
        // crash before the next explicit save) — ask BEFORE either file loads, rather than loading
        // project.json and silently discarding a possibly-newer autosave. Asynchronous, so this
        // reports "handled" rather than the eventual load's own success/failure; the only reader of
        // openFromFile's return today (openProjectForTest) is exercised exclusively by tests that
        // don't pre-seed a sidecar, so this branch changes nothing about any existing synchronous
        // assertion — new autosave-recovery tests drive autosaveRecoveryPrompt directly instead, the
        // same idiom promptUnsavedChanges's own tests already use.
        // A bundle whose unsaved work was just discarded is not asked about again: loading it deletes that autosave.
        if (synth::ProjectBundle::hasAutosave(file) && file != discardedAutosaveDir_) {
            juce::Component::SafePointer<MainComponent> safeThis(this);
            promptAutosaveRecovery([safeThis, file](AutosaveRecoveryChoice choice) {
                if (auto* self = safeThis.getComponent())
                    self->applyAutosaveRecoveryAnswer(choice, file);
            });
            return true;
        }

        return loadBundleFromFile(file);
    }

    ProgrammaticApplyScope guard(*this);
    synth::HostedPluginBackend::ScopedClearSkips endPluginSkips; // see loadBundleFromFile
    // Nothing loaded means nothing about the document changes: not its name, its bundle or its unsaved state.
    if (const auto error = graphEditor.loadPreset(file, append); error.isNotEmpty()) {
        statusBar.showMessage("Load failed: " + file.getFileName());
        if (isShowing())
            juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::WarningIcon, "Load Failed", error);
        return false;
    }
    countUsage(synth::telemetry::Feature::PresetLoaded); // a user opened a plain patch file
    reconcileTimelineAfterGraphChange();
    // "Add on top" is an edit of the open document: its name, bundle and undo history stay, and the recorded
    // undo step is what makes it dirty.
    if (append) {
        statusBar.showMessage("Added: " + file.getFileNameWithoutExtension());
        hideWelcomeScreen();
        return true;
    }
    // A legacy patch is not a bundle, so the document that is now open has no bundle to resave to;
    // leaving the previous bundle's path installed would make the next Cmd+S overwrite a project
    // this patch was never part of, timeline included. (The .agsproj branch above already sets
    // currentBundleDir_ = file, so only this plain-preset tail needs the reset.) The timeline stays,
    // so its audio files are still in that bundle.
    if (currentBundleDir_ != juce::File())
        assetSourceDir_ = currentBundleDir_;
    currentBundleDir_ = juce::File();
    refreshAssetRoots();
    startFreshUndoHistory(); // opening replaces the document
    markDocumentClean();
    setCurrentPatchName(file.getFileNameWithoutExtension());
    statusBar.showMessage("Loaded: " + file.getFileNameWithoutExtension());
    // Covers the plain-.json patch load (the menu-only "Open Patch") that still
    // routes through this tail when the welcome screen is up. The "Open an existing project" button now
    // opens a .agsproj bundle, which returns through loadBundleFromFile/loadAutosaveFromFile instead,
    // each with its own call on its own success tail.
    hideWelcomeScreen();
    return true;
}

// The actual bundle load (graph + timeline from `<bundleDir>/project.json`), extracted out of
// openFromFile's bundle branch so the autosave-recovery continuation below can also reach it on
// the Discard arm without duplicating the load/reconcile/markDocumentClean sequence.
//
// `asTemplate` opens the bundle as a new, untitled project (New from Template): it is read from the template folder
// but never becomes the open bundle, so a save asks where to go and autosave never writes into the template; it is not
// a recent project, and the audio of kept clips is copied to the unsaved-project Recordings/ so it plays and the
// first save adopts it.
bool MainComponent::loadBundleFromFile(const juce::File& bundleDir, bool asTemplate) {
    ProgrammaticApplyScope guard(*this);
    synth::HostedPluginBackend::ScopedClearSkips endPluginSkips; // "Open without it" covers this load only
    // On screen the open comes to life as it loads: the audio gate closes, samples and wavetables decode off the
    // message thread, and the canvas reveal starts once it is built (ProjectLoadPipeline.h). Off screen: null.
    auto* deferredAssets = projectLoad_->beginLoad();
    // Detach BEFORE the load frees the current graph's processors — the same ordering
    // GraphEditor::loadPreset uses, and for the same reason (a live ScopeComponent timer would
    // otherwise read a freed VisualBuffer).
    graphEditor.getCardKeyboard().closeForAnotherProject();
    graphEditor.detachAllModuleComponents();

    // The roots move to the new bundle BEFORE the load, not after it. ProjectBundle::load moves
    // the timeline into the live doc, and that fires timelineChanged synchronously — publishing
    // to the engine and the clip streamer while the load is still running. With the old roots
    // still installed, that publish resolves this bundle's clip refs against the PREVIOUS
    // bundle's Audio/ folder: the wrong file, or silence. Takes recorded from here on belong to
    // this bundle for the same reason.
    const juce::File previousBundleDir = currentBundleDir_;
    currentBundleDir_ = bundleDir;
    refreshAssetRoots();

    synth::MixerPanLaw loadedPanLaw = synth::MixerPanLaw::Balance;
    synth::MixerViewDoc loadedMixerView;
    synth::TransportDoc loadedTransport;
    synth::KnowledgeProjectDoc loadedKnowledge;
    // Seeded with the current view: a project that never saved one leaves it where it is.
    synth::ViewDoc loadedView = graphEditor.getViewDoc();
    const auto result = [&] {
        const synth::DeferredAssetLoads::Scope deferDecodes(deferredAssets);
        return synth::ProjectBundle::load(
            bundleDir, audioEngine.getGraph(), timelineDoc, graphEditor.getPatchDocument(), graphEditor.getMacros(),
            midiRemoteDoc, &loadedPanLaw, &loadedMixerView, &loadedTransport, &loadedView, &loadedKnowledge);
    }();
    // Reconcile the view whatever happened: on failure the load left the graph exactly as it
    // was, and the components still have to come back after the detach above.
    if (result.ok)
        audioEngine.updateModuleNames(); // a loaded second Diva reads "Diva 2" right away, not on the next edit
    graphEditor.updateComponents();
    if (!result.ok) {
        // load() is all-or-nothing, so a failure has to leave the previous project intact —
        // roots included, or the still-open document would start resolving its clips against a
        // bundle it was never part of.
        currentBundleDir_ = previousBundleDir;
        refreshAssetRoots();
        statusBar.showMessage("Load failed: " + result.message);
        projectLoad_->graphBuilt(false);
        return false;
    }
    automationRecorder.onDocumentReplaced();
    assetSourceDir_ = juce::File(); // the timeline came from this bundle too
    // The engine's own pan law follows the just-loaded bundle -- absent means Balance
    // (an existing project's mix is never changed underfoot), never left at whatever the
    // previously open document happened to have.
    if (asTemplate) {
        synth::ProjectTemplates::stageClipAudio(
            timelineDoc, bundleDir, synth::userSettingsRootDirectory().getChildFile(detail::kRecordingsFolderName));
        currentBundleDir_ = juce::File();
        refreshAssetRoots();
    }
    audioEngine.setMixerPanLaw(loadedPanLaw);
    // Likewise the mixer's pinned / hidden channels: absent means every column scrolling and shown. The
    // mixer is rebuilt from this by reconcileTimelineAfterGraphChange() below.
    bottomDock.getMixerPanel().getViewDoc() = std::move(loadedMixerView);
    applyLoadedTransport(loadedTransport);
    applyLoadedCanvasView(loadedView); // a view change only: no undo step, never marks the document unsaved
    aiChatComponent.getKnowledgeStore().loadProjectDoc(loadedKnowledge);

    // A freshly loaded project starts every profile on page 1 -- this is a NEW project's
    // assignments, not the ordinary edits publishAssignments() below also handles, which must
    // never jump the user's active page (see docs/control/midi-remote.md#pages).
    remoteEngine.resetActivePages();
    // ProjectBundle::load just replaced midiRemoteDoc wholesale — the engine's
    // own copy (and the module cards' MIDI Learn badges) must follow before the reconcile below
    // re-resolves targets against it.
    midiLearnController_.publishAssignments();
    // Lanes saved unassigned go to where their module sits, before the
    // reconcile below so it republishes (and rebinds the recorder against) the final layout.
    timelinePanel.getAutomationLanes().forgetPlacedBlocks(); // a load is drawn in place, not glided to
    laneHomes_->moveUnassignedLanesHome();
    // A project saved with LFO sections plays them as amount lanes from now on (once, here, not an undo step).
    migrateSectionsToAmountLanes();
    // A bus saved with its sends on the strip gets them moved onto its chain head (once, here, not an undo step).
    synth::routeAllBusFeedsThroughChains(audioEngine.getGraph());
    // ProjectBundle::load already reconciled once; this republishes the freshly loaded document
    // (and rebinds the recorder) against the graph as it now stands.
    reconcileTimelineAfterGraphChange();
    startFreshUndoHistory();
    markDocumentClean();
    if (!asTemplate) {
        recentProjects.addProject(bundleDir);
        saveRecentProjects();
    }
    setCurrentPatchName(asTemplate ? juce::String("Untitled") : bundleDir.getFileNameWithoutExtension());
    statusBar.showMessage(asTemplate ? "New project from template: " + bundleDir.getFileNameWithoutExtension()
                                     : "Loaded: " + bundleDir.getFileNameWithoutExtension());
    // Covers both the welcome screen's "Open an existing project" bundle path AND its
    // recent-project rows (both go through openFromFile -> here).
    hideWelcomeScreen();
    // Projects saved before imports wrote a waveform sidecar get theirs now, off this thread.
    MainComponentAudioImport::backfillMissingPeaks(*this);
    countUsage(synth::telemetry::Feature::ProjectOpened); // a user opened a project bundle (not during startup wiring)
    projectLoad_->graphBuilt(true); // last: the view is restored, so the reveal starts where the user will look
    if (!asTemplate)
        MainComponentReviewChat::showFrom(*this, bundleDir);
    return true;
}

// The Restore arm: loads `<bundleDir>/autosave.json` in place of project.json and deliberately
// does NOT call markDocumentClean() — the loaded state is not what's on disk, so the document
// must read as dirty. isDirty_ is set true directly here, the one exception to "never write
// isDirty_ outside the recompute-from-serial path" (see markDocumentClean()'s comment): there is
// no undo action to derive dirtiness from, since this mutates the graph/timeline the same
// programmatic way ProjectBundle::load always has.
bool MainComponent::loadAutosaveFromFile(const juce::File& bundleDir) {
    ProgrammaticApplyScope guard(*this);
    synth::HostedPluginBackend::ScopedClearSkips endPluginSkips; // see loadBundleFromFile
    auto* deferredAssets = projectLoad_->beginLoad();            // see loadBundleFromFile
    graphEditor.getCardKeyboard().closeForAnotherProject();
    graphEditor.detachAllModuleComponents();

    const juce::File previousBundleDir = currentBundleDir_;
    currentBundleDir_ = bundleDir;
    refreshAssetRoots();

    synth::MixerPanLaw loadedPanLaw = synth::MixerPanLaw::Balance;
    synth::MixerViewDoc loadedMixerView;
    synth::TransportDoc loadedTransport;
    synth::KnowledgeProjectDoc loadedKnowledge;
    synth::ViewDoc loadedView = graphEditor.getViewDoc(); // seeded: see loadBundleFromFile
    const auto result = [&] {
        const synth::DeferredAssetLoads::Scope deferDecodes(deferredAssets);
        return synth::ProjectBundle::loadAutosave(
            bundleDir, audioEngine.getGraph(), timelineDoc, graphEditor.getPatchDocument(), graphEditor.getMacros(),
            midiRemoteDoc, &loadedPanLaw, &loadedMixerView, &loadedTransport, &loadedView, &loadedKnowledge);
    }();
    if (result.ok)
        audioEngine.updateModuleNames(); // a loaded second Diva reads "Diva 2" right away, not on the next edit
    graphEditor.updateComponents();
    if (!result.ok) {
        currentBundleDir_ = previousBundleDir;
        refreshAssetRoots();
        statusBar.showMessage("Recovery failed: " + result.message);
        projectLoad_->graphBuilt(false);
        return false;
    }
    automationRecorder.onDocumentReplaced();
    assetSourceDir_ = juce::File();
    // Same "follows the just-loaded state" rule as loadBundleFromFile.
    audioEngine.setMixerPanLaw(loadedPanLaw);
    bottomDock.getMixerPanel().getViewDoc() = std::move(loadedMixerView);
    applyLoadedTransport(loadedTransport);
    applyLoadedCanvasView(loadedView); // a view change only: no undo step, never marks the document unsaved
    aiChatComponent.getKnowledgeStore().loadProjectDoc(loadedKnowledge);

    // Same "new project's assignments, reset to page 1" rule as loadBundleFromFile above.
    remoteEngine.resetActivePages();
    // loadAutosave just replaced midiRemoteDoc wholesale, same as loadBundleFromFile above.
    midiLearnController_.publishAssignments();
    timelinePanel.getAutomationLanes().forgetPlacedBlocks(); // a load is drawn in place, not glided to
    laneHomes_->moveUnassignedLanesHome();                   // same load-time lane move as loadBundleFromFile
    migrateSectionsToAmountLanes();                          // same load-time migration as loadBundleFromFile
    synth::routeAllBusFeedsThroughChains(audioEngine.getGraph());
    reconcileTimelineAfterGraphChange();
    startFreshUndoHistory(); // after the load mutations; the dirty flag below is set directly, not from the serial
    // Deliberately NOT markDocumentClean(): the recovered state is not what's on disk (project.json
    // still holds the older, last-explicitly-saved content), so the document must read as dirty —
    // see the header comment on loadAutosaveFromFile for why isDirty_ is written directly here
    // rather than through the usual recompute-from-serial path.
    isDirty_ = true;
    // Rebase both autosave baselines to this instant: the in-memory state now exactly matches what
    // the sidecar holds, so nothing "new" exists to autosave yet — the next
    // autosave should only fire once the user edits further, same as right after an explicit save.
    lastAutosavedEditSerial_ = undoManager.getEditSerial();
    lastAutosaveMs_ = juce::Time::getMillisecondCounter();
    recentProjects.addProject(bundleDir);
    saveRecentProjects();
    // setCurrentPatchName() calls notifyDocumentTitleChanged() at its end and nowhere else in this
    // file (see that function's comment) — isDirty_ is set BEFORE this call so the notify's " *"
    // marker reflects the just-restored dirty state, not a stale one.
    setCurrentPatchName(bundleDir.getFileNameWithoutExtension());
    statusBar.showMessage("Recovered unsaved changes: " + bundleDir.getFileNameWithoutExtension());
    // The autosave-recovery Restore arm is one more way a recent-project row (or "Open
    // an existing project") can finish opening a bundle — see openFromFile's own comment.
    hideWelcomeScreen();
    countUsage(synth::telemetry::Feature::ProjectOpened); // a user restored a project from its autosave
    projectLoad_->graphBuilt(true);
    MainComponentReviewChat::showFrom(*this, bundleDir);
    return true;
}

// openFromFile's bundle branch, continued: reached either immediately (no sidecar) or from the
// async autosaveRecoveryPrompt's answer.
void MainComponent::applyAutosaveRecoveryAnswer(AutosaveRecoveryChoice choice, const juce::File& bundleDir) {
    if (choice == AutosaveRecoveryChoice::Restore) {
        // The sidecar stays: until the next save it is the only copy on disk of the work just
        // recovered. A corrupt/invalid one must not strand the user on whatever was open before, so
        // that falls back to the normal load.
        if (!loadAutosaveFromFile(bundleDir))
            loadBundleFromFile(bundleDir);
        return;
    }
    // Discard: the sidecar goes once the saved project is really open. If that load fails, the
    // sidecar may be the only readable copy left, and the next open offers it again.
    if (loadBundleFromFile(bundleDir))
        synth::ProjectBundle::discardAutosave(bundleDir);
}

// The real dialog behind the has-autosave branch of openFromFile, same async/test-hook shape as
// promptUnsavedChanges below.
void MainComponent::promptAutosaveRecovery(std::function<void(AutosaveRecoveryChoice)> onChoice) {
    if (autosaveRecoveryPrompt) {
        autosaveRecoveryPrompt(std::move(onChoice));
        return;
    }

    auto options = juce::MessageBoxOptions()
                       .withIconType(juce::MessageBoxIconType::WarningIcon)
                       .withTitle("Recover Unsaved Changes")
                       .withMessage("An autosave from a previous session was found for this project. "
                                    "Restore it, or discard it and open the last saved version?")
                       .withButton("Restore")
                       .withButton("Discard");
    // ASYNC, never a modal loop — same reasoning as promptUnsavedChanges.
    juce::Component::SafePointer<MainComponent> safeThis(this);
    juce::AlertWindow::showAsync(options, [safeThis, onChoice](int result) {
        if (safeThis.getComponent() == nullptr)
            return;
        // juce::AlertWindow::showAsync's documented TWO-button result convention (see its header
        // comment — different from the three-button one promptUnsavedChanges uses): button[0]
        // ("Restore") returns 1, button[1] ("Discard") returns 0 — and a dismissed/closed window
        // ALSO returns 0, which lands on Discard here. That is deliberately the non-destructive arm:
        // project.json, the last known-good state, is what a dismissed prompt falls back to, never a
        // silent Restore the user never asked for.
        onChoice(result == 1 ? AutosaveRecoveryChoice::Restore : AutosaveRecoveryChoice::Discard);
    });
}

// Ask whether loading a patch should REPLACE the current one or ADD it on top of it.
// Mirrors promptUnsavedChanges' three-button async shape: the FIRST .withButton ("Add on top")
// returns 1, the next ("Replace") returns 2, and "Cancel" AND a dismissed/closed window return 0,
// so the non-destructive Cancel arm is the safe fallback for a keyboard-closed window.
// Ask whether to replace the current patch or add the loaded one on top of it. Same
// async/test-hook shape as promptAutosaveRecovery; routes through the patchLoadPrompt seam when set.
void MainComponent::promptPatchLoadMode(std::function<void(PatchLoadMode)> onChoice) {
    if (patchLoadPrompt) {
        patchLoadPrompt(std::move(onChoice));
        return;
    }

    auto options = juce::MessageBoxOptions()
                       .withIconType(juce::MessageBoxIconType::QuestionIcon)
                       .withTitle("Load Patch")
                       .withMessage("Replace the current patch, or add this one on top of it?")
                       .withButton("Add on top")
                       .withButton("Replace")
                       .withButton("Cancel");
    // ASYNC, never a modal loop - a headless run has no message loop to answer a real modal.
    juce::Component::SafePointer<MainComponent> safeThis(this);
    juce::AlertWindow::showAsync(options, [safeThis, onChoice](int result) {
        if (safeThis.getComponent() == nullptr)
            return;
        PatchLoadMode mode = PatchLoadMode::Cancel;
        if (result == 1)
            mode = PatchLoadMode::Append;
        else if (result == 2)
            mode = PatchLoadMode::Replace;
        onChoice(mode);
    });
}

// ---- Patch name (status bar) ----
// Update the displayed patch name (status bar). Immediate repaint, no timer delay.
void MainComponent::setCurrentPatchName(const juce::String& name) {
    currentPatchName_ = name;
    statusBar.repaint();
    notifyDocumentTitleChanged();
}

// "Default" (app start) and "Untitled" (File > New) are the two names a project has before the user names or saves it.
// The AI's suggested title (a song plan's) is only ever a default for an unnamed project: a name the user
// chose, or a saved project's file name, is never replaced.
void MainComponent::nameProjectIfUnnamed(const juce::String& suggested) {
    const bool unnamed =
        currentPatchName_.trim().isEmpty() || currentPatchName_ == "Default" || currentPatchName_ == "Untitled";
    if (unnamed && suggested.trim().isNotEmpty())
        setCurrentPatchName(suggested.trim());
}

// Fires onDocumentTitleChanged with currentPatchName_ plus a " *" dirty marker. Called at the
// end of setCurrentPatchName() and nowhere else — every save/load/new-patch path already routes
// through it.
void MainComponent::notifyDocumentTitleChanged() {
    if (onDocumentTitleChanged)
        onDocumentTitleChanged(currentPatchName_ + (isDirty_ ? juce::String(" *") : juce::String()));
}

// The ONE way the document becomes clean — every save/load/new-document path calls this instead of
// writing isDirty_ directly. Capturing the undo manager's serial here is what makes the flag
// immune to the async change broadcast (see changeListenerCallback): the baseline is taken AFTER
// whatever edits the caller just made, so a notification still queued for those edits recomputes
// to "clean" rather than undoing this reset. Callers clear BEFORE setCurrentPatchName(), which is
// what fires the title notify — the notify has to see the settled state.
// The ONE way the document becomes clean: clears isDirty_ AND rebases savedEditSerial_ on the
// undo manager's current serial, which is what makes the reset survive an async change
// notification that was already queued when it ran. Never write isDirty_ = false directly.
// Also rebases autosave's OWN baseline (lastAutosavedEditSerial_/lastAutosaveMs_) to match: the
// document now matches what's on disk (an explicit save/load/new-patch), so there is nothing an
// autosave sidecar would capture beyond it, and resetting the elapsed-time baseline stops the
// very next qualifying tick from firing off a stale "elapsed since epoch" gap. This does NOT
// couple autosave to isDirty_/savedEditSerial_ in the other direction — maybeAutosave() never
// reads either of those, and performAutosave() never writes them.
void MainComponent::markDocumentClean() {
    savedEditSerial_ = undoManager.getEditSerial();
    isDirty_ = false;
    // See the header comment: autosave's own baseline rebases here too, both fields, so the very
    // next qualifying tick doesn't fire off zero real edits or a stale elapsed-time gap.
    lastAutosavedEditSerial_ = savedEditSerial_;
    lastAutosaveMs_ = juce::Time::getMillisecondCounter();
}

// True while an audio or MIDI take is actively capturing — checked by the autosave gate so it
// never fires mid-take (see docs/architecture/project-bundle.md#autosave-and-crash-recovery). No public accessor for
// the underlying AudioTake/MidiRecorder state on purpose; go through isRecordingActiveForTest() in tests.
bool MainComponent::isRecordingActive() const { return !audioTakes_.empty() || midiRecorder.isRecording(); }

// The autosave gate, run once per timerCallback() tick (no second juce::Timer). Fires
// performAutosave() only when ALL of: enabled in preferences, a bundle is open, no take is
// recording, the undo edit serial has moved since the last autosave (NOT isDirty_/
// isProjectDirty() — see markDocumentClean()'s comment: isDirty_ is never cleared by autosave,
// so gating on it alone would rewrite the sidecar every interval forever with zero new edits),
// and the configured interval has elapsed. Also gates on isBounceInProgress_: a bounce now
// renders in chunks via BounceRunner, ticking a juce::Timer between chunks instead of blocking
// the message thread for the whole take (see Transport/BounceRunner.h), so timerCallback() DOES
// run mid-render and this check is what stops a sidecar write from firing into it.
void MainComponent::maybeAutosave() {
    if (!synth::ProjectBundle::isBundle(currentBundleDir_))
        return; // an unsaved project has no bundle to put a sidecar in — inert until first save.
    if (isRecordingActive())
        return;
    if (isBounceInProgress_)
        return; // see isBounceInProgress_'s comment - a bounce is chunked over timer ticks now.

    auto* settings = appProperties.getUserSettings();
    const bool enabled = settings == nullptr || settings->getBoolValue(kAutosaveEnabledKey, true);
    if (!enabled)
        return;

    if (undoManager.getEditSerial() == lastAutosavedEditSerial_)
        return; // nothing new since the last autosave (or the last explicit save/load).

    const int intervalMinutes =
        settings == nullptr ? kDefaultAutosaveIntervalMinutes
                            : settings->getIntValue(kAutosaveIntervalMinutesKey, kDefaultAutosaveIntervalMinutes);
    const juce::uint32 intervalMs = (juce::uint32)juce::jmax(1, intervalMinutes) * 60000u;
    if (juce::Time::getMillisecondCounter() - lastAutosaveMs_ < intervalMs)
        return;

    performAutosave();
    // Bumped regardless of performAutosave()'s outcome: a persistently failing write (disk full,
    // permissions) must not retry every single tick, only every interval.
    lastAutosaveMs_ = juce::Time::getMillisecondCounter();
}

// Writes the sidecar via ProjectBundle::saveAutosave and, only on success, rebases
// lastAutosavedEditSerial_. Never calls markDocumentClean() — isDirty_/savedEditSerial_ and
// project.json itself are untouched by autosave.
void MainComponent::performAutosave() {
    auto* settings = appProperties.getUserSettings();
    const int backupCount =
        settings == nullptr
            ? kDefaultAutosaveBackupCount
            : juce::jlimit(0, 50, settings->getIntValue(kAutosaveBackupCountKey, kDefaultAutosaveBackupCount));
    const synth::ViewDoc canvasView = graphEditor.getViewDoc();
    const synth::KnowledgeProjectDoc knowledgeDoc = aiChatComponent.getKnowledgeStore().projectDoc();
    const auto result = synth::ProjectBundle::saveAutosave(
        currentBundleDir_, audioEngine.getGraph(), timelineDoc, graphEditor.getPatchDocument(), graphEditor.getMacros(),
        backupCount, midiRemoteDoc, audioEngine.getMixerPanLaw(), &bottomDock.getMixerPanel().getViewDoc(),
        &audioEngine.getTransport().getDocumentState(), &canvasView, &knowledgeDoc);
    if (result.ok)
        lastAutosavedEditSerial_ = undoManager.getEditSerial();
    else
        statusBar.showMessage("Autosave failed: " + result.message);
}

// ---- Unsaved-changes guard ----

/** THE gate every document-replacing action goes through: runs `proceed` straight away on a clean
 *  document, otherwise asks first and runs it only on Save (successful) or Discard. Asynchronous by
 *  nature - the caller must treat `proceed` as "maybe later, maybe never" and must not do the
 *  destructive work itself. */
void MainComponent::guardUnsavedChanges(const juce::String& actionLabel, std::function<void()> proceed) {
    if (!proceed)
        return;
    graphEditor.getCardKeyboard().getEqClashScan()->cancel();
    if (isBounceInProgress_) {
        // New Patch/Open/Load preset/Quit all fund through here - none of them may mutate or
        // replace the graph while BounceRunner's offline driver owns it. Refuse rather than queue:
        // the export's own progress window is modal, so the user cannot even reach this path
        // without first cancelling or waiting for it to finish.
        statusBar.showMessage(actionLabel + " must wait for the export to finish, or cancel it first.");
        return;
    }

    // A running take is unsaved work of THIS document: it ends and becomes a clip before anything asks or
    // replaces, or it would be lost, or land in the document that opens next.
    if (isRecordingActive() || MainComponentPunchRecord::isWaiting(*this))
        handleRecordToggle(false);
    discardedAutosaveDir_ = juce::File(); // an earlier Discard whose action never went ahead

    // Wrapped ONCE here so every arm below that actually goes ahead (not-dirty,
    // Discard, Save-succeeded) bumps documentGeneration_ right before replacing the document — never
    // on Cancel, a failed Save, or a cancelled Save chooser, all of which return without calling
    // `proceed` at all. See documentGeneration_'s own comment for what reads this.
    std::function<void()> proceedAndBumpGeneration = [this, proceed] {
        ++documentGeneration_;
        aiChatComponent.documentReplacing(); // an agent's AI request in flight is not applied to the new document
        proceed();
    };

    // isDirty_ follows an async broadcast, so an edit made just now (the take above) shows in the serial first.
    if (!isDirty_ && undoManager.getEditSerial() == savedEditSerial_) {
        proceedAndBumpGeneration();
        return;
    }
    promptUnsavedChanges(actionLabel, [this, proceedAndBumpGeneration](UnsavedChangesChoice choice) {
        applyUnsavedChangesAnswer(choice, proceedAndBumpGeneration);
    });
}

// The real dialog behind guardUnsavedChanges, split from applyUnsavedChangesAnswer for exactly
// the reason PianoRollComponent::promptExtendClipToFitNotes is split from
// applyExtendPromptAnswer: a headless test has no message loop to answer a real AlertWindow with,
// so the ANSWER logic has to be reachable without one. Async (never a modal loop) and
// SafePointer-guarded — the answer can arrive after this component is gone.
void MainComponent::promptUnsavedChanges(const juce::String& actionLabel,
                                         std::function<void(UnsavedChangesChoice)> onChoice) {
    if (unsavedChangesPrompt) {
        unsavedChangesPrompt(actionLabel, std::move(onChoice));
        return;
    }

    auto options = juce::MessageBoxOptions()
                       .withIconType(juce::MessageBoxIconType::WarningIcon)
                       .withTitle("Unsaved Changes")
                       .withMessage(actionLabel + " will discard unsaved changes to \"" + currentPatchName_ + "\".")
                       .withButton("Save")
                       .withButton("Discard")
                       .withButton("Cancel");
    // ASYNC, never a modal loop — same reasoning as PianoRollComponent::promptExtendClipToFitNotes.
    // SafePointer because the answer can arrive after this component is gone (Quit's own
    // continuation destroys it).
    juce::Component::SafePointer<MainComponent> safeThis(this);
    juce::AlertWindow::showAsync(options, [safeThis, onChoice](int result) {
        // onChoice (via guardUnsavedChanges) closes over `this`, so the guard below is what keeps
        // a dismissed component from having a member function invoked on it after destruction —
        // the same SafePointer role PianoRollComponent::promptExtendClipToFitNotes's callback plays.
        if (safeThis.getComponent() == nullptr)
            return;
        // Verified against JUCE's own showAsync plumbing (build/_deps/juce-src/modules/
        // juce_gui_basics/lookandfeel/juce_LookAndFeel_V2.cpp, createAlertWindow's 3-button branch):
        // button 1 (the FIRST .withButton, "Save") returns 1, button 2 ("Discard") returns 2, button
        // 3 ("Cancel") returns 0 — and 0 is also what a dismissed/closed window returns, so anything
        // but 1 or 2 has to fall back to Cancel rather than a destructive arm.
        UnsavedChangesChoice choice = UnsavedChangesChoice::Cancel;
        if (result == 1)
            choice = UnsavedChangesChoice::Save;
        else if (result == 2)
            choice = UnsavedChangesChoice::Discard;
        onChoice(choice);
    });
}

// What each arm of the dialog DOES. `proceed` is invoked LAST in every arm that continues, so a
// continuation that destroys this component (Quit does exactly that) can never return into a
// method that still touches members.
void MainComponent::applyUnsavedChangesAnswer(UnsavedChangesChoice choice, std::function<void()> proceed) {
    switch (choice) {
    case UnsavedChangesChoice::Cancel:
        return;
    case UnsavedChangesChoice::Discard:
        // The autosave sidecar holds the discarded content, so it must go or the next open would offer
        // it again. Not yet, though: `proceed` may only open a chooser, and cancelling that keeps this
        // document. dropDiscardedAutosave() runs once the document is replaced.
        discardedAutosaveDir_ = currentBundleDir_;
        proceed();
        return;
    case UnsavedChangesChoice::Save:
        // A failed save (or a cancelled chooser, which reports saved=false) must not continue —
        // the whole point of the guard is that Save only counts once it actually happened.
        performSaveProject(false, [proceed](bool saved) {
            if (saved)
                proceed();
        });
        return;
    }
}

// Deletes the autosave the user gave up by answering Discard; only once its document is replaced or gone.
void MainComponent::dropDiscardedAutosave() {
    if (discardedAutosaveDir_ == juce::File())
        return;
    synth::ProjectBundle::discardAutosave(discardedAutosaveDir_);
    discardedAutosaveDir_ = juce::File();
}

// ---- Project templates: Save as Template and New from Template (the list is in MainComponentAddList.cpp) ----
// A save never touches the open document (no bundle path, no recent entry, no clean flag, no clip rewrite); the new
// project is loaded through the same bundle load an Open uses, then cut loose from the template folder.

bool MainComponentProjectTemplates::available(const MainComponent& mc) { return mc.ownedAudioEngine != nullptr; }

synth::TemplateSaveResult MainComponentProjectTemplates::saveNow(MainComponent& mc, const juce::File& dir,
                                                                 const juce::String& name, bool keepClips,
                                                                 bool replace) {
    const synth::ViewDoc canvasView = mc.graphEditor.getViewDoc();
    const synth::KnowledgeProjectDoc knowledgeDoc = mc.aiChatComponent.getKnowledgeStore().projectDoc();
    const synth::TemplateSource source{mc.audioEngine.getGraph(),
                                       mc.timelineDoc,
                                       mc.graphEditor.getPatchDocument(),
                                       mc.graphEditor.getMacros(),
                                       mc.midiRemoteDoc,
                                       mc.audioEngine.getMixerPanLaw(),
                                       &mc.bottomDock.getMixerPanel().getViewDoc(),
                                       &mc.audioEngine.getTransport().getDocumentState(),
                                       &canvasView,
                                       &knowledgeDoc,
                                       mc.assetBundleDir(),
                                       synth::userSettingsRootDirectory().getChildFile(detail::kRecordingsFolderName)};
    return synth::ProjectTemplates::save(dir, name, keepClips, replace, source);
}

namespace {
void reportSave(MainComponent& mc, const synth::TemplateSaveResult& result) {
    if (result.ok())
        mc.getStatusBar().showMessage("Saved template \"" + result.name + "\"");
    else
        mc.getStatusBar().showMessage("Template not saved - " + result.message);
}

// A taken name asks before it replaces; Cancel leaves the old template alone.
void askReplace(juce::Component::SafePointer<MainComponent> safe, juce::String name, bool keepClips) {
    auto* window = new juce::AlertWindow("Replace template?", "A template named \"" + name + "\" already exists.",
                                         juce::AlertWindow::NoIcon);
    window->addButton("Replace", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    synth::ui::PopupMotion::attach(*window);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, name, keepClips](int result) {
                                const std::unique_ptr<juce::AlertWindow> owned(window);
                                if (result != 1 || safe == nullptr)
                                    return;
                                reportSave(*safe, MainComponentProjectTemplates::saveNow(
                                                      *safe, synth::ProjectTemplates::getDefaultTemplatesDirectory(),
                                                      name, keepClips, true));
                            }),
                            false);
}
} // namespace

void MainComponentProjectTemplates::saveAsTemplate(MainComponent& mc) {
    if (!available(mc))
        return;
    const auto current = mc.currentPatchName_;
    const juce::String suggested =
        (current.isEmpty() || current == "Untitled" || current == "Default") ? juce::String("My template") : current;
    auto built = std::make_shared<synth::ui::SaveTemplateWindow>(synth::ui::buildSaveTemplateWindow(suggested));
    juce::Component::SafePointer<MainComponent> safe(&mc);
    synth::ui::PopupMotion::attach(*built->window);
    built->window->enterModalState(true, juce::ModalCallbackFunction::create([safe, built](int result) {
                                       const bool keepClips = built->wantsClips();
                                       const auto typed = built->window->getTextEditorContents("name");
                                       const std::unique_ptr<juce::AlertWindow> closing(std::move(built->window));
                                       if (result != 1 || safe == nullptr)
                                           return;
                                       const auto dir = synth::ProjectTemplates::getDefaultTemplatesDirectory();
                                       const auto saved = saveNow(*safe, dir, typed, keepClips, false);
                                       if (saved.status == synth::TemplateSaveStatus::NameTaken)
                                           askReplace(safe, saved.name, keepClips);
                                       else
                                           reportSave(*safe, saved);
                                   }),
                                   false);
}

void MainComponentProjectTemplates::newFromTemplate(MainComponent& mc, const juce::File& bundle) {
    if (!available(mc))
        return;
    juce::Component::SafePointer<MainComponent> safe(&mc);
    mc.guardUnsavedChanges("New from template", [safe, bundle] {
        if (safe != nullptr)
            safe->loadBundleFromFile(bundle, /*asTemplate=*/true);
    });
}
