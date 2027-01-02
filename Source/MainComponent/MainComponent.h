#pragma once

#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/AIProviderRegistry.h"
#include "AI/AccountService.h"
#include "AppUndoManager.h"
#include "AudioEngine/ModulationRoutingTypes.h"
#include "AudioEngine/NodeUuidCache.h"
#include "Branding.h"
#include "MainComponent/CoreSoundSwapper.h"
#include "MainComponent/MainComponentAudioInputSurface.h"
#include "MainComponentCollectArchiveSeams.h"
#include "MainComponentExportMidiSeams.h"
#include "MainComponentRemoteActionInvoker.h"
#include "MainComponentTimelineOpsHost.h"
#include "MainComponentTypes.h"
#include "MidiRemote/MidiLearnController.h"
#include "MidiRemote/MidiRemoteFeedbackOutputs.h"
#include "MidiRemote/RemoteEngine/RemoteEngine.h"
#include "MidiRemote/RemoteModel.h"
#include "Mixer/TrackPresetManager.h"
#include "Modules/RecordTapModule.h"
#include "Plugin/Hosting/HostedPluginWindowManager.h"
#include "Plugin/Hosting/PluginCardLayoutStore.h"
#include "Plugin/Hosting/PluginScanService.h"
#include "PresetManager.h"
#include "Project/ViewDoc.h"
#include "ProjectBundle.h"
#include "RecentProjects.h"
#include "ShortcutManager/ShortcutManager.h"
#include "SnippetManager.h"
#include "SoundPacks/SoundPackInstaller.h"
#include "Telemetry/TelemetryDay.h"
#include "Timeline/AutomationRecorder.h"
#include "Timeline/MidiRecorder.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineOps.h"
#include "Transport/BounceRunner.h"
#include "Transport/StemExporter.h"
#include "Transport/StemRunner.h"
#include "Transport/TransportDoc.h"
#include "Transport/TransportNudge.h"
#include "UI/Assistant/AIChatComponent/AIChatComponent.h"
#include "UI/Chrome/CanvasToolbar/CanvasToolbar.h"
#include "UI/Chrome/ExportAudioDialog.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Chrome/ToolbarComponent.h"
#include "UI/Chrome/WelcomeScreenComponent.h"
#include "UI/Graph/CardBody/ModuleCardLayoutStore.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Layout/FadeOutPicture.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/MainViewHolder.h"
#include "UI/Layout/MainViewSwapMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include "UI/Mixer/MixerPlacementController.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"
#include "UI/Timeline/DeleteTrackConfirm.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackChannelLinkController.h"
#include "Update/UpdateManager.h"
#include "UserSettings.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <vector>
class AudioEngine;
class GraphEditor;
class TimelineMidiSourceModule; // Modules/TimelineMidiSourceModule.h
namespace synth {
class ToastHost;
struct CollectResult;          // Project/ProjectCollector.h
class ModuleCardLayoutBinding; // UI/Graph/CardBody/ModuleCardLayoutBinding.h
namespace midi {
struct ControlSurfaces; // MidiRemote/Surface/SurfaceController.h
}
class HostedPluginSleepGuard; // Plugin/Hosting/HostedPluginSleepGuard.h
class LaneHomeModel;          // MainComponent/LaneHomeModel.h
class SystemSleepWatcher;     // Plugin/Hosting/SystemSleepWatcher.h
namespace telemetry {
class TelemetryService; // Telemetry/TelemetryService.h
}
namespace ui {
class LibrarySidebarViews;    // UI/Library/LibrarySidebarViews.h
enum class SidebarView : int; // UI/Library/LibrarySidebarSwitch.h
enum class AddListOrigin;     // UI/AddList/AddList.h
class ProjectLoadPipeline;    // UI/Graph/ProjectLoad/ProjectLoadPipeline.h
class CanvasWindowController; // UI/Layout/CanvasWindow/CanvasWindowController.h
} // namespace ui
} // namespace synth
class MainComponent
    : public juce::Component
    , public juce::DragAndDropContainer
    , public juce::Timer
    , public juce::ApplicationCommandTarget
    , private juce::ChangeListener
    , private synth::AIIntegrationService::Listener
    , private synth::TimelineDoc::Listener
    , private synth::ui::TrackHeaderHost
    , private juce::FocusChangeListener
    , private synth::PluginScanService::Listener {
public:
    /** Primary ctor: ThemeManager/LookAndFeel injected; provider nullptr = the saved pref. Owns its AudioEngine. */
    MainComponent(synth::theme::ThemeManager& tm, synth::theme::AppLookAndFeel& lf,
                  std::unique_ptr<synth::AIProvider> provider = nullptr);
    /** Plugin ctor: `externalEngine` is owned by the processor, must outlive this, and its lifecycle is untouched. */
    MainComponent(synth::theme::ThemeManager& tm, synth::theme::AppLookAndFeel& lf, AudioEngine& externalEngine,
                  std::unique_ptr<synth::AIProvider> provider = nullptr);
    /** Delegating ctor for tests/legacy call sites: lazily owns default ThemeManager + AppLookAndFeel. */
    explicit MainComponent(std::unique_ptr<synth::AIProvider> provider = nullptr,
                           synth::AIProviderRegistry registry = synth::AIProviderRegistry::createDefault(),
                           synth::ControllerProfileStore profileStore = controllerProfileStoreForCtor());

    ~MainComponent() override;

    static synth::ControllerProfileStore controllerProfileStoreForCtor(); // real folder, or the test override
    static void setControllerProfileTestDirectory(const juce::File& dir); // test-only

    void timerCallback() override;

    void paint(juce::Graphics&) override;
    void parentHierarchyChanged() override { syncWindowBackground(); }
    /** Gives the window the theme's page colour, so nothing behind a fading or sliding pane shows its build colour. */
    void syncWindowBackground();
    void resized() override;

    // ApplicationCommandTarget
    ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands(juce::Array<juce::CommandID>& commands) override;
    void getCommandInfo(juce::CommandID commandID, juce::ApplicationCommandInfo& result) override;
    bool perform(const InvocationInfo& info) override;

    bool keyPressed(const juce::KeyPress& key) override;

    juce::ApplicationCommandManager& getCommandManager() { return commandManager; }
    void updateCommandShortcuts();

    using EditSurface = synth::maincomponent::EditSurface;
    using SlidingPanel = synth::maincomponent::SlidingPanel;
    using UnsavedChangesChoice = synth::maincomponent::UnsavedChangesChoice;
    using AutosaveRecoveryChoice = synth::maincomponent::AutosaveRecoveryChoice;
    using PatchLoadMode = synth::maincomponent::PatchLoadMode;

    EditSurface resolveEditSurface() const;
    /** The component the open-context-menu action starts from: the real keyboard focus. */
    juce::Component* getFocusedComponentForMenu() const;

    bool performRepeatSelection(int count);

    static constexpr int kMinRepeatCount = 1; // Repeat's count bounds (dialog clamp + performRepeatSelection).
    static constexpr int kMaxRepeatCount = 64;

    /** "remote" for a brand-new install, else "ollama". */
    static juce::String resolveDefaultProviderId(bool hasExistingSettingsFile);

    /** The Preferences "Natural scrolling" key. DEFAULT TRUE. */
    static constexpr const char* kNaturalScrollingKey = "naturalScrolling";
    /** Re-reads kNaturalScrollingKey and pushes it into the timeline panel + piano roll; idempotent. */
    void applyNaturalScrollingPreference();

    /** The "Scroll up to zoom in" key. DEFAULT TRUE. */
    static constexpr const char* kZoomScrollUpZoomsInKey = "zoomScrollUpZoomsIn";
    /** Re-reads kZoomScrollUpZoomsInKey and pushes it into the timeline panel; idempotent. */
    void applyZoomScrollPreference();
    /** Pushes the follow-playhead pin point into the timeline and refreshes the record button's tooltip; idempotent. */
    void applyTimelineTransportPreferences();

    /** Re-reads the two MIDI Remote preferences and pushes them into the engine / badge painter; idempotent. */
    void applyMidiRemotePreferences();

    /** Creates the usage statistics service (standalone) for the editors that count; see MainComponentTelemetry.cpp. */
    void startTelemetry();
    /** Re-reads kShareUsageStatsSettingKey and switches recording on or off to match; idempotent. */
    void applyTelemetryPreference();
    /** Counts one use of a feature for usage statistics; a no-op while they are off or in a plugin. */
    void countUsage(synth::telemetry::Feature feature);

    /** Per-press zoom step for the four zoom commands; the out factor is the exact reciprocal. */
    static constexpr double kZoomInFactor = 1.25;
    static constexpr double kZoomOutFactor = 1.0 / kZoomInFactor;

    synth::ui::TimelinePanelComponent& getTimelinePanel() { return timelinePanel; }
    synth::ui::BottomDockComponent& getBottomDock() { return bottomDock; }
    /** The real construction site calls setCreatesNativeWindows(true) on this. */
    synth::HostedPluginWindowManager& getPluginWindowManager() { return pluginWindowManager; }
    /** Opens the dock if hidden (never closes it) and switches to `tab`; a detached tab's window is raised instead. */
    void showBottomDockTab(synth::ui::BottomDockComponent::Tab tab);
    /** Cmd+N for `tab`: showBottomDockTab(), then the strip takes focus (a detached tab's window is raised, a Mixer
     *  outside the dock is left alone, any other target raises the main window first). */
    void showBottomDockTabFromShortcut(synth::ui::BottomDockComponent::Tab tab);
    void showDockTabAtPosition(int position);             // Cmd+N: the tab at place 1..3 of the tab order
    void swapDockTabAtPositionToMain(int position);       // Opt+Cmd+N: the same tab, swapped into the main area
    void focusMainView();                                 // Cmd+0: raises the main window, focuses the main-area view
    static int getMainWindowRaiseCountForTest() noexcept; // all windows; tests compare before and after
    void toggleBottomPanelFromShortcut(); // Cmd+J: an opened pane takes its strip's focus, a closing one hands it on
    /** The open half of showBottomDockTab(), for sites that open without switching tabs. */
    void ensureBottomDockOpen();
    void toastHiddenTimeline(const juce::String& message);   // a closed timeline says so ("Show timeline" opens it)
    void showTimelineMessage(const juce::String& message);   // the timeline's own toast, or the closed one's
    bool forwardGlobalSurfaceKey(const juce::KeyPress& key); // a global surface action on its owner; true if one ran
    int toastShownCountForTest() const;                      // toasts shown since launch
    void ensureCanvasShowing(); // before a card is selected or framed: raises its window, or opens the Canvas tab
    void setCanvasDetached(bool detached); // its own window or back; refused while no view could fill the main area
    synth::ui::CanvasWindowController& getCanvasWindow() { return *canvasWindow_; }
    void dragOperationStarted(const juce::DragAndDropTarget::SourceDetails&) override;
    /** Opens the Add list (tracks, modules, presets) under `anchor`; a pick adds as the row's own button would. */
    void openAddList(synth::ui::AddListOrigin origin, juce::Component& anchor, bool fromKeyboard);
    /** The id of the focus region of the view in the main area ("canvas", "timeline", "mixer", "midiRemote"). */
    juce::String getMainViewFocusRegionId() const;
    /** Opens the dock unless `view` is in the main area (where it shows whether or not the dock is open). */
    void ensureDockOpenFor(synth::ui::BottomDockComponent::Tab view);
    /** Shows or hides the active tab's side pane (a hidden dock opens, pane shown); false when the tab has none. */
    bool toggleActiveSidePane();

    /** The settings key the user-dragged timeline height round-trips through (the theme metric is only the default). */
    static constexpr const char* kTimelinePanelHeightKey = "timelinePanelHeight";
    /** Whether the WHOLE bottom dock is open, not just the Timeline tab. */
    static constexpr const char* kBottomDockVisibleSettingKey = "bottomDockVisible";
    /** The panel's current docked height in px, always clamped. */
    int getTimelinePanelHeight() const noexcept { return timelinePanelHeight_; }

    synth::TimelineDoc& getTimelineDoc() { return timelineDoc; }
    synth::AutomationRecorder& getAutomationRecorder() { return automationRecorder; }
    void automateParameter(juce::AudioProcessorGraph::NodeID nodeId, const juce::String& paramId);
    GraphEditor& getGraphEditor() { return graphEditor; }
    ToolbarComponent& getToolbar() { return toolbar; }
    synth::ui::CanvasToolbar& getCanvasToolbar() { return canvasToolbar_; }
    StatusBarComponent& getStatusBar() { return statusBar; }
    synth::AIChatComponent& getAiChatComponent() { return aiChatComponent; }
    synth::theme::ThemeManager& getThemeManager() { return *themeManager; }
    ShortcutManager& getShortcutManager() { return shortcutManager; }
    AppUndoManager& getUndoManager() { return undoManager; }
    AudioEngine& getAudioEngine() { return audioEngine; }
    const juce::String& getCurrentPatchName() const { return currentPatchName_; }
    /** Fires when the window title text (patch name + dirty marker) should be re-read; MainWindow sets the name. */
    std::function<void(const juce::String&)> onDocumentTitleChanged;

    // ---- Test/automation seams: each prompt callback, when set, REPLACES the real async dialog ----
    std::function<void(const juce::String& actionLabel, std::function<void(UnsavedChangesChoice)> onChoice)>
        unsavedChangesPrompt;
    std::function<void(std::function<void(AutosaveRecoveryChoice)> onChoice)> autosaveRecoveryPrompt;
    std::function<void(std::function<void(PatchLoadMode)> onChoice)> patchLoadPrompt;
    synth::MidiExportSeams midiExportSeams;
    synth::CollectArchiveSeams collectArchiveSeams;

    /** True once an undo-able edit happened since the last save/load; NOT reset by undoing back to the saved state. */
    bool isProjectDirty() const { return isDirty_; }

    /** Asynchronous: `proceed` runs only if the user Saves/Discards, never on Cancel or a failed save. */
    void guardUnsavedChanges(const juce::String& actionLabel, std::function<void()> proceed);
    void dropDiscardedAutosave();

    void openPresetFromFile();
    void openProjectFromFile();
    /** Opens a `.agsproj` named on the command line (or by the OS), guarded like any Open. Message thread only. */
    void openProjectFromCommandLine(const juce::File& bundle);

    void refreshSnippetLibrary();
    void promptSaveSnippet();
    void promptRepeatSelection();
    ModuleLibraryComponent& getModuleLibrary() { return moduleLibrary; }

    // ---- Hosted plugins ----
    /** Always go through this, never the member: on the plugin path the processor's longer-lived service is adopted. */
    synth::PluginScanService& getPluginScanService() noexcept { return *activeScanService; }
    const synth::PluginScanService& getPluginScanService() const noexcept { return *activeScanService; }
    void startPluginScan();
    void maybeStartEagerPluginScan();
    /** Real app only (Main.cpp): unload hosted plugins before the Mac sleeps, reload on wake. Tests never start it. */
    void startPluginSleepWatch();
    synth::HostedPluginSleepGuard* getPluginSleepGuard() noexcept { return pluginSleepGuard_.get(); }
    bool hasSystemSleepWatcherForTest() const noexcept { return systemSleepWatcher_ != nullptr; }
    synth::PluginScanService::ProgressFn makePluginScanProgressReporter(); // the status bar, while a scan runs
    void savePluginScanList();   // writes the scan list into appProperties under kPluginScanListKey
    void refreshPluginLibrary(); // pushes the scan list into the library sidebar's Plugins section
    /** Shared with the plugin processor, which restores the same list. */
    static constexpr const char* kPluginScanListKey = synth::kPluginScanListSettingKey;
    synth::RecentProjects& getRecentProjects() noexcept { return recentProjects; }
    void saveRecentProjects(); // writes the recent-projects list into appProperties under kRecentProjectsKey
    static constexpr const char* kRecentProjectsKey = synth::kRecentProjectsSettingKey;

    void rebuildGraphForLatencyChange();

    // ---- Test-only hooks: see MainComponentTestSeams.cpp for what each one bypasses ----
    synth::midi::MidiLearnController& getMidiLearnControllerForTest() noexcept { return midiLearnController_; }
    synth::midi::RemoteEngine& getRemoteEngineForTest() noexcept { return remoteEngine; }
    synth::telemetry::TelemetryService* getTelemetryServiceForTest() noexcept { return telemetry_.get(); }
    // Plugin instrument loads started but not yet completed and dropped or built into a track.
    int getPendingInstrumentPluginLoadCountForTest() const { return (int)pendingInstrumentPluginLoads_.size(); }
    bool midiRemoteDevicesOpenedAfterEngineUpForTest() const noexcept { return midiRemoteDevicesOpenedAfterEngineUp_; }
    const auto& getCommandTableForTest() const { return commandTable(); } // CommandSpec stays private; read via auto
    // The "Add automation..." host calls (TrackHeaderHost is a private base), plus deleteTrack.
    auto getAutomatableParametersForTest(synth::TrackId track) { return getAutomatableParameters(track); }
    void deleteTrackForTest(synth::TrackId track) { deleteTrack(track); }
    synth::LaneId addAutomationLaneForTest(synth::TrackId track,
                                           const synth::ui::TrackHeaderHost::AutomatableParameter& parameter) {
        return addAutomationLane(track, parameter);
    }
    /** Every lane host call at once, for a test that drives the host as the timeline does. */
    synth::ui::TrackHeaderHost& trackHeaderHostForTest() noexcept { return *this; }
    synth::ui::ToolbarButton& getFeedbackButtonForTest() noexcept { return feedbackButton; }
    void setUrlOpenerForTest(std::function<void(const juce::URL&)> opener);
    std::vector<synth::ui::TrackHeaderHost::MidiDestinationOption> getMidiDestinationOptionsForTest(synth::TrackId id);
    void setMidiDestinationConnectedForTest(synth::TrackId id, juce::uint32 nodeUid, bool connect);
    void setEditSurfaceOverrideForTest(std::optional<EditSurface> surface);
    /** Stands in for the real keyboard focus, which needs a native peer a headless test has none of. */
    void setFocusedComponentOverrideForTest(juce::Component* focused) { focusedComponentOverrideForTest_ = focused; }
    bool isAiPanelConfiguredVisible() const { return isAiPanelVisible; }
    bool isLibraryConfiguredVisible() const { return isLibraryVisible; }
    synth::ui::LibrarySidebarViews& getLibrarySidebarForTest() { return *librarySidebar_; }
    bool isBottomDockConfiguredVisible() const { return isBottomDockVisible; }
    void simulateToggleAiPanelClick();
    void simulateToggleModMatrixClick();
    void simulateToggleMinimapClick();
    void simulateToggleLibraryClick();
    void simulateToggleBottomPanelClick();
    /** Puts `view` in main without the shipped clamp (Canvas: puts the canvas back), lays out; false if refused. */
    bool setMainViewForTest(synth::ui::BottomDockComponent::Tab view);
    juce::Component& getMainViewHolderForTest() noexcept { return mainViewHolder_; }
    synth::ui::MainViewSwapMotion& getMainViewSwapMotionForTest() noexcept { return mainViewSwapMotion_; }
    void applyLoadedCanvasViewForTest(const synth::ViewDoc& view) { applyLoadedCanvasView(view); }
    void simulateNewPatchClick();
    void simulateUndoClick();
    void simulateRedoClick();
    float getPanelOpenProgressForTest(SlidingPanel p) const noexcept;
    void setPanelOpenProgressForTest(SlidingPanel p, float progress);
    synth::ui::PanelSlide& panelSlideForTest(SlidingPanel p) noexcept { return panelSlide(p); }
    bool isPanelSlideAnimatingForTest() const noexcept;
    synth::ui::MixerPlacementController& getMixerPlacementControllerForTest() { return mixerPlacement_; }
    synth::MidiRecorder& getMidiRecorderForTest() { return midiRecorder; }
    void simulateAddMidiTrackClick();
    void simulateAddAudioTrackClick();
    void simulateAddInstrumentTrackClick(int menuId);
    bool saveProjectForTest(const juce::File& file);
    void newPatchForTest();
    bool openProjectForTest(const juce::File& file);
    synth::CoreSoundSwapper& getCoreSoundSwapperForTest() { return *coreSoundSwapper_; }
    bool openPatchForTest(const juce::File& file, bool append);
    void runAutosaveTickForTest();
    void pollTransportEditsForTest(juce::uint32 nowMs);
    void setAutosaveElapsedMsForTest(juce::uint32 elapsedMs);
    bool isRecordingActiveForTest() const;
    void setAudioTakeCapturingForTest(bool capturing);
    bool wouldPromptOnSaveForTest() const;
    void exportPatchOnlyForTest(const juce::File& file);
    juce::File patchDialogDirectoryForTest() { return patchDialogDirectory(); }
    void relinkClipAssetForTest(synth::ClipId id, const juce::File& chosenFile);
    void importAudioFileToClipForTest(synth::TrackId track, double startBeat, const juce::File& file, double bpm = 0.0);
    int cleanUnusedAssetsForTest();
    synth::ui::WelcomeScreenComponent* getWelcomeScreenForTest() const {
        return welcomeScreen_.get();
    } // null in Hosted mode
    void hideWelcomeScreenForTest() { hideWelcomeScreen(); }
    void showWelcomeScreenForTest() { showWelcomeScreen(); }
    bool isWelcomeScreenHiddenForTest() const { return isWelcomeScreenHidden(); }
    void loadPresetGuardedForTest(int index);
    synth::ui::FocusRegionRegistry& getFocusRegionsForTest() { return focusRegions_; }
    synth::ToastHost& getToastHostForTest() { return *toast_; }
    juce::ApplicationProperties& getAppPropertiesForTest() { return appProperties; }
    synth::theme::AppLookAndFeel& getLookAndFeelForTest() { return *lookAndFeel; } // non-null in every ctor
    bool hasTracksNeedingChannelsForTest() const;
    int getStatusBarTickCountForTest() const { return statusBarTickCount_; }
    void simulateLoadFactoryPresetForTest(int index);
    void nameProjectIfUnnamed(const juce::String& suggested); // only while "Default"/"Untitled"/empty
    juce::String insertTrackPresetFromFileForTest(const juce::File& file);
    synth::AIIntegrationService& getAiService() { return aiService; }
    MainComponentTimelineOpsHost& getTimelineOpsHostForTest() { return timelineOpsHost_; }
    synth::ui::ProjectLoadPipeline& getProjectLoadPipeline() { return *projectLoad_; } // never null after construction

private:
    // ---- Command table: backs getAllCommands/getCommandInfo/perform (MainComponentCommandTable.cpp) ----
    struct CommandSpec {
        juce::CommandID id;
        const char *name, *description, *category;
        const char* actionId;                               // nullptr = menu-only, no default keypress
        std::function<bool(const MainComponent&)> isActive; // empty = always active
        std::function<bool(MainComponent&)> run;            // returns what perform() returns for this case
    };
    const std::vector<CommandSpec>& commandTable() const;
    static std::vector<CommandSpec> buildGeneralCommandRows();
    static std::vector<CommandSpec> buildEditAndGraphCommandRows();
    static std::vector<CommandSpec> buildTimelineAndPanelCommandRows();
    static std::vector<CommandSpec> buildSnapNoteValueCommandRows(); // the triplet and dotted Set Grid commands
    static std::vector<CommandSpec> buildFocusAndHelpCommandRows();
    static std::vector<CommandSpec> buildTransportCommandRows();
    static std::function<bool(MainComponent&)> openOnceTimelineShown(std::function<void(MainComponent&)> open);
    static std::vector<CommandSpec> buildSelectionStepCommandRows();
    static std::vector<CommandSpec> buildViewSwapCommandRows();

    // Named perform() bodies.
    bool performLocateMaster();
    bool performSelectAllModules();
    bool performCopySelection();
    bool performPasteSelection(bool growSection = false);
    bool performDuplicateSelection();
    bool performCutSelection();
    bool applySnapCommand(juce::CommandID commandID); // all 10 snap commands; id says which
    bool applyZoomCommand(juce::CommandID commandID); // all 4 zoom commands; id says which

    // Named isActive predicates shared by more than one row.
    bool isExportAvailable() const;
    bool isCollectArchiveAvailable() const;
    bool hasSelection() const;
    bool canGroupSelection() const;
    bool touchesAnyMacro() const;
    bool isEditSurfaceCommandActive(juce::CommandID id) const; // Copy/Paste/Duplicate/Cut/Repeat
    synth::ui::AutomationLaneEditor* activeLaneEditor() const; // where the point commands act
    synth::LaneId activeLane() const;                          // the lane the lane commands (Duplicate) act on
    // Replace Module (Cmd/Ctrl+Alt+R): the card's verb, or a focused lane/modulator row's Change picker.
    const juce::Component* replaceShortcutLaneFocus() const;
    bool canReplaceModuleFromShortcut() const;
    bool replaceModuleFromShortcut();
    bool hasPointSelection() const;
    bool isTimelineReachable() const; // in the open dock or in the main area: the Timeline commands apply
    bool isZoomCommandActive(juce::CommandID id) const;
    bool isWelcomeScreenHidden() const;

    void pluginScanCompleted(const synth::PluginScanService::Result& result) override;
    void aiPatchAboutToApply() override;
    void aiRestoreAboutToStart() override;
    void aiNodesAboutToGo(const std::vector<juce::AudioProcessorGraph::NodeID>& nodes) override;
    void aiPatchApplied() override;

    // ---- Timeline app wiring ----
    void timelineChanged(const synth::TimelineDoc& doc) override;
    void publishTimelineAndRebindRecorder();
    void reconcileTimelineAfterGraphChange();
    void reconcileTimelineBindingsOnly();
    /** True while a full reconcileTimelineAfterGraphChange() is certain to follow (an undo/redo step, a duplicate). */
    bool fullReconcileFollows() const;
    int fullReconcileFollowsDepth_ = 0; // see MainComponentTimeline.cpp's fullReconcileFollows()
    bool fullReconcileRunning_ = false;
    // The one place a lane is bound (MainComponentAutomationLanes.cpp): on `target` or its module's track, ONE undo.
    synth::LaneId addLaneUndoable(const juce::String& uuid, const juce::String& paramId, int paramIndex,
                                  const synth::AutomationLane::RangeSnapshot& range,
                                  std::optional<synth::TrackId> target);
    // addLaneUndoable() for a parameter resolved on the live graph (own module or hosted plugin).
    synth::LaneId addLaneForOption(const synth::ui::TrackHeaderHost::PluginLaneOption& option,
                                   std::optional<synth::TrackId> target);
    void migrateSectionsToAmountLanes(); // load-time, once: retired LFO sections lanes become amount lanes
    bool wasSectionsLane(const synth::Track& track, const synth::AutomationLane& level);
    void migrateSectionsLane(synth::LaneId levelId, synth::TrackId trackId);

    /** Applies the "Split Left/Right jacks" preference to a module a track flow builds (DefaultChannelLayout). */
    std::function<void(juce::AudioProcessor&, const juce::String&)> newModuleHook();

    void buildInstrumentTrackAndChain(std::unique_ptr<juce::AudioProcessor> instrumentProcessor,
                                      const juce::String& trackNamePrefix, bool poly);
    friend class MainComponentTimelineOpsHost; // calls buildInstrumentTrackBody, set{Tempo,SongKey}AsUndoStep
    /** Opens NO undo transaction (the caller must); on nullopt, nothing it created is left behind. */
    std::optional<synth::InstrumentTrackBuildResult>
    buildInstrumentTrackBody(std::shared_ptr<std::unique_ptr<juce::AudioProcessor>> stagedInstrument,
                             const juce::String& trackName, bool poly,
                             const std::vector<synth::InstrumentTrackInsert>& inserts, const juce::var& envelopeParams,
                             const juce::String& envelopeShapeType = {});

    using InstrumentChainBuild = synth::maincomponent::InstrumentChainBuild;
    using LaneEnd = synth::maincomponent::LaneEnd;
    using CarryMode = synth::maincomponent::CarryMode;
    bool createTrackInForInstrumentChain(const juce::String& trackName, InstrumentChainBuild& build);
    bool buildInstrumentInserts(const std::vector<synth::InstrumentTrackInsert>& inserts, InstrumentChainBuild& build);
    /** Applies the op's envelope params to the ADSR the envelope stage built; a no-op without both. */
    void applyInstrumentEnvelopeParams(const juce::var& envelopeParams, const InstrumentChainBuild& build);
    bool adoptInstrumentNodeForChain(std::shared_ptr<std::unique_ptr<juce::AudioProcessor>> stagedInstrument, int index,
                                     bool poly, InstrumentChainBuild& build);
    void buildInstrumentEnvelopeChain(InstrumentChainBuild& build);
    bool buildInstrumentChannelAndMacro(const juce::String& trackName, InstrumentChainBuild& build);
    /** Around an add or a duplicate: the timeline row and the mixer strip it brings grow in, and settle when the scope
     *  ends -- declare it before the undo step and let it end after the caller's reconcile. */
    class TrackGrowInScope {
    public:
        explicit TrackGrowInScope(MainComponent& owner);
        ~TrackGrowInScope();
        TrackGrowInScope(const TrackGrowInScope&) = delete;
        TrackGrowInScope& operator=(const TrackGrowInScope&) = delete;
        /** `copy` duplicates `source`: its row and strip come out of the source's. */
        void noteOrigin(synth::TrackId copy, synth::TrackId source) const;

    private:
        MainComponent& owner_;
    };
    /** duplicateTrack's graph + timeline work (MainComponentTrackDuplicate.cpp); the caller owns the undo step. */
    synth::TrackId duplicateTrackBody(synth::TrackId track, const juce::String& copyName,
                                      std::map<int, juce::AudioProcessorGraph::NodeID>* deferredCopies = nullptr);
    std::vector<juce::AudioProcessorGraph::NodeID> nodesAttachedToTrack(synth::TrackId track);
    /** Shared insert path; opens NO undo transaction of its own -- the caller must. */
    juce::String insertTrackFromPresetVar(const juce::var& preset, synth::TrackPresetKind kind,
                                          const juce::String& trackNamePrefix);
    juce::String insertTrackPresetFromFile(const juce::File& file);
    juce::String insertBusFromPresetVar(const juce::var& preset);
    void handleMacroTrackPresetAction(const juce::String& macroId, bool setAsDefault);
    void saveBusAsPreset(const juce::String& macroId);

    /** Hosted-plugin instrument loads in flight; owns the staged processor until the load completes. */
    std::vector<std::unique_ptr<juce::AudioProcessor>> pendingInstrumentPluginLoads_;
    void dropPendingInstrumentPluginLoad(juce::AudioProcessor* processor);

    void updateRoundTripLatencyReadout();
    void installHostedPluginObservers();
    void removeUnresolvedHostedModCables(juce::AudioProcessorGraph::NodeID node, const juce::StringArray& paramIds);
    void commitMidiRecording();
    // ---- Audio recording ----
    using AudioTake = synth::maincomponent::AudioTake;
    juce::AudioProcessorGraph::Node* ensureMasterRecordTap();
    RecordTapModule* findMasterRecordTap(juce::AudioProcessorGraph::NodeID hint) const;
    bool chooseTakeFiles(AudioTake& take, const std::vector<AudioTake>& taken, const juce::String& stem = "take") const;
    bool resolveAudioTakes(std::vector<AudioTake>& takes, juce::String& notice);
    bool startAudioTakes(std::vector<AudioTake>& takes, double punchInBeat, double sampleRate, double bpm);
    void commitAudioRecording();
    void updateLiveRecordingStrips(double currentBeat);
    /** RAII suspension of automation capture for the duration of a programmatic rewrite. */
    struct ProgrammaticApplyScope {
        explicit ProgrammaticApplyScope(MainComponent& owner)
            : guard(owner.automationRecorder) {}
        synth::AutomationRecorder::ScopedProgrammaticApply guard;
    };

    // ---- TrackHeaderHost ----
    bool openAddList(juce::Component& anchor, bool fromKeyboard) override;
    std::vector<BindingOption> getAvailableTrackInNodes(synth::TrackId forTrack) override;
    juce::String getNodeDisplayName(const juce::String& uuid) override;
    juce::String getParameterDisplayName(const juce::String& uuid, const juce::String& paramId) override;
    juce::StringArray getAmountLaneName(const juce::String& attenuverterUuid) override;
    bool isLaneControlGone(const juce::String& uuid, const juce::String& paramId) override;
    juce::String getParameterValueText(const juce::String& uuid, const juce::String& paramId, double value) override;
    std::optional<double> getParameterValueFromText(const juce::String& uuid, const juce::String& paramId,
                                                    const juce::String& text) override;
    void bindTrackTo(synth::TrackId track, const juce::String& uuid) override;
    void createAndBindTrackInNode(synth::TrackId track) override;
    void selectNodeInGraph(const juce::String& uuid) override;
    void deleteTrackAfterConfirm(synth::TrackId track) override;
    void deleteTrack(synth::TrackId track) override;
    void deleteTrackFromMenu(synth::TrackId track) override;
    /** Every macro delete: true when a track plays a node inside one (it then asks first). */
    bool deleteMacrosOfTracks(const std::vector<juce::String>& macroIds, bool wholeSelection);
    void deleteTrackKeepingMacro(synth::TrackId track, bool keepMacro); // keepMacro: the track row only goes
    void deleteTracksAsking(const std::vector<synth::TrackId>& tracks, bool alwaysAsk);
    void duplicateTrack(synth::TrackId track) override;
    // One track, never the timeline's selection; `focusCopyRow` false leaves the keyboard where it is (the mixer).
    void duplicateOneTrack(synth::TrackId track, bool focusCopyRow);
    bool trackButtonsActOnClickedOnly() const override; // docs/timeline/tracks.md "Selecting several"
    std::vector<synth::TrackId> tracksActedOnBy(synth::TrackId clicked) const override;
    void performTrackGroupEdit(const std::function<void()>& edits) override;
    void copyTracks(const std::vector<synth::TrackId>& tracks) override;
    bool canPasteTracks() const override;
    void pasteTracks(synth::TrackId after) override;
    /** Copies `sources` below `after` as ONE undo step; `growFromSources` false (Paste): rows grow at the slot. */
    void duplicateTracksBelow(const std::vector<synth::TrackId>& sources, synth::TrackId after,
                              const juce::String& verb, bool growFromSources = true);
    std::vector<synth::TrackId> trackClipboard_; // copyTracks' tracks, timeline order
    void performTrackEdit(const std::function<void()>& mutation) override;
    void toggleTrackArm(synth::TrackId id); // one undo step
    void addMidiTrack() override;
    void addAudioTrack() override;
    void addInstrumentTrack(const juce::String& instrumentModuleType, bool poly) override;
    bool hasTracksNeedingChannels() const override;
    void createChannelsForExistingTracks() override;
    bool canMakeChannelForTrack(synth::TrackId track) const override;
    void makeChannelForTrack(synth::TrackId track) override;
    bool canSaveTrackPresetForTrack(synth::TrackId track) const override;
    void saveTrackAsPreset(synth::TrackId track) override;
    void setTrackPresetAsDefault(synth::TrackId track) override;
    void addTrackFromPreset(const juce::String& presetName, synth::TrackPresetKind kind) override;
    void addTrackFromPresetFile() override;
    void addBusFromPreset(const juce::String& presetName) override;
    void makeChannelForNode(juce::AudioProcessorGraph::NodeID source);
    void duplicateIntoChannel(juce::AudioProcessorGraph::NodeID nodeId, const juce::String& macroId);
    std::vector<synth::PluginIdentity> getInstrumentPluginOptions() const override;
    bool isPluginScanInProgress() const override;
    void ensureInstrumentPluginsScanned() override;
    void addInstrumentPluginTrack(const synth::PluginIdentity& identity) override;
    std::vector<synth::ui::TrackHeaderHost::PluginLaneOption> getAvailablePluginLaneOptions() const override;
    synth::LaneId addPluginAutomationLane(const synth::ui::TrackHeaderHost::PluginLaneOption& option) override;
    std::vector<synth::ui::TrackHeaderHost::AutomatableParameter>
    getAutomatableParameters(synth::TrackId track) override;
    synth::LaneId addAutomationLane(synth::TrackId track,
                                    const synth::ui::TrackHeaderHost::AutomatableParameter& parameter) override;
    std::optional<synth::ui::LaneTarget>
    prepareLaneTarget(const synth::ui::TrackHeaderHost::AutomatableParameter& parameter) override;
    std::vector<synth::ui::ModulatorInfo> getModulators(const juce::String& nodeUuid,
                                                        const juce::String& paramId) override;
    std::vector<std::vector<synth::ui::ModulatorInfo>>
    getModulatorsForLanes(const std::vector<std::pair<juce::String, juce::String>>& lanes) override;
    bool canModulate(const juce::String& nodeUuid, const juce::String& paramId) override;
    std::optional<double> cvForParameterValue(const juce::String& nodeUuid, const juce::String& paramId, double base,
                                              double value) override;
    bool createCustomLfoFromRange(synth::LaneId lane, double startBeat, double endBeat) override;
    juce::String addNewModulator(const juce::String& nodeUuid, const juce::String& paramId,
                                 const juce::String& typeName, int sourceChannel) override;
    std::vector<synth::ui::TrackHeaderHost::LfoChoice> getChangeSourceChoices(const juce::String& nodeUuid,
                                                                              const juce::String& paramId) override;
    bool connectModulator(const juce::String& sourceUuid, int sourceChannel, const juce::String& nodeUuid,
                          const juce::String& paramId) override;
    bool canChangeModulatorSource(const synth::ui::ModulatorInfo& modulator) override;
    bool changeModulatorSource(const synth::ui::ModulatorInfo& modulator, const juce::String& sourceUuid,
                               int sourceChannel) override;
    bool changeModulatorSourceToNew(const synth::ui::ModulatorInfo& modulator, const juce::String& typeName,
                                    int sourceChannel) override;
    bool repointModulator(const synth::ui::ModulatorInfo& modulator,
                          const std::function<juce::AudioProcessorGraph::NodeID(float)>& makeRouting);
    void removeModulator(const synth::ui::ModulatorInfo& modulator) override;
    // A lane's modulators following it through Change parameter / Duplicate (MainComponentLaneSubtree.cpp).
    std::vector<synth::ui::TrackHeaderHost::AutomatableParameter>
    getModulationLaneChoices(const juce::String& attenuverterUuid) override;
    synth::LaneId moveModulationLane(synth::LaneId lane, const synth::ui::LaneTarget& target, bool copy);
    bool retargetLaneWithAttachments(synth::LaneId lane, const synth::ui::LaneTarget& target) override;
    synth::LaneId duplicateLaneWithAttachments(synth::LaneId lane, const synth::ui::LaneTarget& target) override;
    std::vector<juce::String> shownModulatorOrder(synth::LaneId lane);
    void carryLaneAttachments(const LaneEnd& from, const LaneEnd& to, synth::TrackId toTrack, CarryMode mode,
                              std::map<juce::String, juce::String>* newKeys = nullptr);
    bool moveModulatorRouting(const synth::ui::ModulatorInfo& modulator, const LaneEnd& to,
                              juce::String* newOrderKey = nullptr);
    bool copyModulatorRouting(const synth::ui::ModulatorInfo& modulator, const LaneEnd& to, synth::TrackId amountTrack,
                              juce::String* newOrderKey = nullptr);
    bool canMoveModulatorToLane(const synth::ui::ModulatorInfo& modulator, synth::LaneId destLane) override;
    bool moveModulatorToLane(const synth::ui::ModulatorInfo& modulator, synth::LaneId destLane, int destIndex) override;
    std::optional<ModulationRouting> findModulatorRouting(const synth::ui::ModulatorInfo& modulator);
    void performRemoveModulator(const synth::ui::ModulatorInfo& modulator, bool deleteLonelyLfo = true);
    /** The mod dot's "Show in timeline": opens the Timeline on its parameter's lane (made, as "Automate" does). */
    void revealModulatorInTimeline(const synth::ui::ModulatorInfo& modulator);
    bool lfoMovesMoreThanOneRouting(juce::AudioProcessorGraph::NodeID lfoId);
    float getNodeParameter(const juce::String& uuid, const juce::String& paramId) override;
    void setNodeParameter(const juce::String& uuid, const juce::String& paramId, float value,
                          synth::ui::ParameterEditPhase phase) override;
    void showNodeOnCanvas(const juce::String& uuid) override;
    void showTrackModule(synth::TrackId track) override;
    void toggleTrackPluginWindow(synth::TrackId track) override;
    juce::ApplicationProperties* getAppProperties() override;
    std::vector<synth::ui::TrackHeaderHost::MidiDestinationOption>
    getMidiDestinationOptions(synth::TrackId forTrack) override;
    void setMidiDestinationConnected(synth::TrackId forTrack, juce::uint32 nodeUid, bool connect) override;
    std::vector<synth::ui::TrackHeaderHost::MidiInputDevice> getMidiInputDevices() override;
    void readTrackInputActivity(synth::TrackId track, synth::ui::TrackInputActivity& activity) override;
    void auditionTrackNote(synth::TrackId forTrack, int pitch, int velocity, bool noteOn) override;
    bool drumKitRows(synth::TrackId track, synth::ui::KitRows* rows) const override;
    bool anyDrumKit() const override;
    void toggleShowAllDrumKitPads(synth::TrackId track) override;
    void setDrumKitPadsShown(synth::TrackId track, const std::vector<int>& pads, bool shown) override;
    bool startClipPreview(synth::TrackId track, double startBeat, double endBeat) override;
    void stopClipPreview(synth::TrackId track) override;
    double clipPreviewBeat(synth::TrackId track) override;
    synth::ui::TrackChannelLinkSurface* getChannelLinkSurface() override;
    std::shared_ptr<void> holdTrackPolyStates() override;
    synth::ui::TrackAudioInputSurface* getAudioInputSurface() override { return &audioInputSurface_; }
    synth::ui::LfoCurveAccess* getLfoCurves() override;
    synth::ui::TrackPolyState getTrackPolyState(synth::TrackId track) override;
    void setTrackPoly(synth::TrackId track, bool poly) override;
    bool everyHeaderRefreshFollows() const override;
    juce::String createTrackInNode();
    juce::String createTrackAudioNode(bool wireDirectlyToMasterBus = true);
    void refreshAssetRoots();
    juce::File assetBundleDir() const; // where "Audio/" refs live; invalid while nothing was saved
    void promptRelinkClipAsset(synth::ClipId id);
    void relinkClipAsset(synth::ClipId id, const juce::File& chosenFile);
    void importAudioFileToClip(synth::ClipRow row, double startBeat, const juce::File& file, double sourceBpm = 0.0);
    friend struct MainComponentAudioImport;      // audio import and the Sounds view's load
    friend struct MainComponentMidiImport;       // Import MIDI (File menu and lane drop)
    friend struct MainComponentSequencerClips;   // a sequencer's pattern as a clip, and a clip as a pattern
    friend struct MainComponentConvertToMelody;  // Convert to MIDI: the analysis result and its one undo step
    friend struct MainComponentRenderToAudio;    // Render to audio track: the offline render and its one undo step
    friend struct MainComponentMakeASound;       // Make a sound: the flatten, its panel and the Sampler track it builds
    std::shared_ptr<void> makeASound_;           // MainComponentMakeASound's panel slot and the file it flattened
    friend struct MainComponentPunchRecord;      // recording by playing through the punch range
    std::shared_ptr<void> punchRecord_;          // its plan for the roll that plays now
    friend struct MainComponentCommandPalette;   // Cmd+K: finds and runs actions, views, modules, tracks and settings
    friend struct MainComponentUndoHistory;      // the Undo History panel: every step, a click jumps there
    friend struct MainComponentProjectTemplates; // Save as Template and New from Template
    friend struct MainComponentReviewChat;       // the chat a project bundle carries for a reviewer
    int cleanUnusedAssets();
    juce::AudioProcessorGraph::Node* findNodeByUuid(const juce::String& uuid) const;
    /** The node a track's "module" is: its instrument when it has one, else its bound node; null when unbound. */
    juce::AudioProcessorGraph::Node* trackModuleNode(synth::TrackId track);
    TimelineMidiSourceModule* trackInSource(synth::TrackId track); // bound to `track`; null when it is no Track In
    /** The first track whose instrument is the node `kit` (a Drum Kit card's), or none. */
    synth::TrackId trackPlayingNode(juce::AudioProcessorGraph::NodeID kit);
    /** Shows the Timeline and opens the drum machine on the track playing the Drum Kit `kit`. */
    void openDrumMachineForKit(juce::AudioProcessorGraph::NodeID kit);
    void wireDrumKitCardHooks();

    bool saveToFile(const juce::File& file);
    bool openFromFile(const juce::File& file, bool append = false);
    bool loadBundleFromFile(const juce::File& bundleDir, bool asTemplate = false);
    bool loadAutosaveFromFile(const juce::File& bundleDir);
    void applyAutosaveRecoveryAnswer(AutosaveRecoveryChoice choice, const juce::File& bundleDir);
    void promptAutosaveRecovery(std::function<void(AutosaveRecoveryChoice)> onChoice);
    void promptPatchLoadMode(std::function<void(PatchLoadMode)> onChoice);
    void performSaveProject(bool forceChooser, std::function<void(bool saved)> onFinished = {});
    void exportPatchOnly(const juce::File& file);
    void promptExportPatchOnly();
    // Start folder of the patch dialogs (Open Patch / Export Patch Only), per the patch-save-location preference.
    juce::File patchDialogDirectory();
    void promptExportAudio();
    void promptExportStems();
    void promptExportMidi();
    // ---- Collect & Archive (MainComponentCollectArchive.cpp); message thread only ----
    void promptCollectAndArchive();
    void startCollect(bool thenZip); // requires currentBundleDir_ to be a saved bundle
    void finishCollect(const synth::CollectResult& result, bool cancelled, bool thenZip);
    void promptArchiveFile();
    void writeProjectArchive(const juce::File& zipFile);
    void runProjectTask(const juce::String& title, bool cancellable, synth::CollectArchiveSeams::Work work,
                        std::function<void(bool)> done);
    void reportCollectArchive(const juce::String& title, const juce::String& message);
    void loadFactoryPresetAtIndex(int index);
    void loadPresetGuarded(int index, bool isNewDocument = false);
    void openRecentProjectGuarded(const juce::File& file);
    void clearTimelineForNewPatch();
    void newPatch();
    void launchOpenPresetChooser();
    void launchOpenProjectChooser();
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;
    void globalFocusChanged(juce::Component* focusedComponent) override;

    /** The Settings dialog; `initialiseTabName` empty = the last-used tab. */
    void launchSettingsWindow(const juce::String& initialTabName);

    void initialiseCommon(std::unique_ptr<synth::AIProvider> provider, synth::AIProviderRegistry registry);

    // ---- initialiseCommon()'s ordered setup steps: declared in call order, and that order IS the contract ----
    void migrateBottomDockVisibleSettingKey();
    void restorePanelPreferences();
    void restoreGraphEditorPreferences();
    void configureAiProvider(std::unique_ptr<synth::AIProvider> provider, synth::AIProviderRegistry registry);
    void wireAiChatAndAccount();
    void wireGraphEditorCallbacks();
    void wirePluginScanAndRecents();
    void wireCommandsAndShortcuts();
    void wireMidiRemoteEngine();
    void wireControlSurfaces(); // the control surfaces' router and controller, from wireMidiRemoteEngine()
    void addCanvasAndPanels();
    void addToolbarChrome();
    void addFileButtons();
    void showLoadMenu();
    void addUndoButtons();
    void wireTimelinePanel();
    void wireTimelinePanelServicesAndShortcuts();
    void wireTimelineHookInventory();
    void wireTimelineClipLaneCallbacks();
    void wireTimelineRecordToggle();
    void handleRecordToggle(bool wantRecording);
    std::vector<synth::MidiRecorder::TakeTarget> collectMidiTakeTargets(synth::TrackId firstArmedMidi);
    void addToolbarToggleButtons();
    void assembleToolbar();
    void wireStatusBar();
    bool initialiseAudioEngine();
    void openMidiRemoteDevices(); // standalone-only continuation of wireMidiRemoteEngine()
    void createWelcomeScreen();
    void registerFocusRegions();
    /** registerFocusRegions()' clear+rebuild; only from there, after a detach/redock or a main-view change. */
    void rebuildFocusRegions();

    void applyToolbarIcons();
    // Sets every toolbar button's screen-reader name, and its visible text unless `iconOnly`.
    void applyToolbarLabels(bool iconOnly);
    /** Re-applies the labels when the "Show button labels" preference changed; called on every settings write. */
    void applyToolbarLabelPreference();
    void applyStoredDualIOPreferenceToPatch();
    juce::String computeOutputDeviceInfoText() const;
    void setLibraryVisible(bool v);
    /** Cmd+B / Cmd+Opt+B: open on `view`, switch to it, or (already showing it) close the column. */
    void toggleLibraryView(synth::ui::SidebarView view);
    void showSoundsSearching(const juce::String& query); // a card's "Find in sound browser"
    void refreshLibraryToggleTooltip();
    // ---- Welcome screen ----
    void hideWelcomeScreen();
    void showWelcomeScreen();
    void showWhatsNewDialog();
    /** Opens the contribute URL through urlOpener_ (default: the system browser). */
    void openContributePage();

    // ---- Timeline panel height (user-resizable, persisted) ----
    int defaultTimelinePanelHeight() const;
    int clampTimelinePanelHeight(int desiredHeight) const;
    void setTimelinePanelHeight(int desiredHeight, bool persist);

    void setCurrentPatchName(const juce::String& name);
    void markDocumentClean();
    // New/Open start with an empty undo stack (no half-restore by Cmd+Z): after the last mutation, never mid-undo.
    void startFreshUndoHistory();
    bool isRecordingActive() const;
    void maybeAutosave();
    void performAutosave();
    void pollTransportEdits(juce::uint32 nowMs);
    void recordTransportStep(const synth::TransportDoc& cur);
    bool setTempoAsUndoStep(double bpm, bool& changed);
    bool setSongKeyAsUndoStep(const std::optional<synth::MusicalScale>& key, bool& changed);
    void applyLoadedTransport(const synth::TransportDoc& loaded);
    void notifyDocumentTitleChanged();

    void promptUnsavedChanges(const juce::String& actionLabel, std::function<void(UnsavedChangesChoice)> onChoice);
    void applyUnsavedChangesAnswer(UnsavedChangesChoice choice, std::function<void()> proceed);

    // ---- Members. DECLARATION ORDER IS LOAD-BEARING (see MainComponent.cpp above the ctors) ----
    std::unique_ptr<synth::theme::ThemeManager> ownedThemeManager; // null unless the delegating ctor ran
    std::unique_ptr<synth::theme::AppLookAndFeel> ownedLookAndFeel;
    synth::theme::ThemeManager* themeManager{nullptr}; // always valid: external or the owned fallback
    synth::theme::AppLookAndFeel* lookAndFeel{nullptr};

    synth::TimelineDoc timelineDoc;               // the app's ONE live timeline; precedes undoManager
    synth::AutomationRecorder automationRecorder; // precedes undoManager
    synth::MidiRemoteProjectDoc midiRemoteDoc;    // precedes undoManager
    synth::MidiRecorder midiRecorder;

    AppUndoManager undoManager;
    AppUndoManager::Gesture nodeParameterGesture_, nodeParameterHand_; // setNodeParameter's drag, Begin to End
    std::unique_ptr<AudioEngine> ownedAudioEngine;                     // standalone paths only
    AudioEngine& audioEngine;                                          // the single access point either way
    mutable synth::NodeUuidCache nodeUuidCache;                        // findNodeByUuid's lookups

    synth::PluginCardLayoutStore pluginCardLayoutStore; // declared before graphEditor: outlives its listeners
    synth::ModuleCardLayoutStore moduleCardLayoutStore; // likewise: every built-in card resolves against it
    std::unique_ptr<GraphEditor> graphEditorOwner_;     // heap-held so this header need not include GraphEditor.h
    GraphEditor& graphEditor;
    std::unique_ptr<synth::LaneHomeModel> laneHomes_; // which track each module's automation lanes sit on
    std::unique_ptr<synth::ModuleCardLayoutBinding> moduleCardLayoutBinding_; // after graphEditor: dies first

    std::unique_ptr<synth::ui::WelcomeScreenComponent> welcomeScreen_; // null in Hosted mode; added last (on top)
    // Fades welcomeScreen_ in and out. Declared after it, so it is destroyed first.
    std::unique_ptr<synth::ui::FadeVisibility> welcomeFade_;
    std::unique_ptr<synth::ui::FadeOutPicture> depthFade_; // the cross-fade over a Depth change ("depthFadePicture")

    synth::HostedPluginWindowManager pluginWindowManager; // declared after the engine + graphEditor so it dies first
    std::unique_ptr<synth::HostedPluginSleepGuard> pluginSleepGuard_;
    std::unique_ptr<synth::SystemSleepWatcher> systemSleepWatcher_; // reset first in ~MainComponent

    ModuleLibraryComponent moduleLibrary;
    std::unique_ptr<synth::ui::LibrarySidebarViews> librarySidebar_; // left column: switch, Sounds, moduleLibrary

    ToolbarComponent toolbar; // the strip; the buttons below stay direct children of MainComponent

    synth::ui::ToolbarButton newButton{"new"};
    synth::ui::ToolbarButton saveButton{"save"};
    synth::ui::ToolbarButton loadButton{"load"};
    synth::ui::ToolbarButton settingsButton{"settings"};
    synth::ui::ToolbarButton feedbackButton{"feedback"};
    synth::ui::ToolbarButton undoButton{"undo"};
    synth::ui::ToolbarButton redoButton{"redo"};
    synth::ui::ToolbarButton toggleAiPanelButton{"toggleAi"};
    // Auto Arrange, Minimap and Matrix live on the canvas's own top row; the names below are the toolbar's buttons.
    synth::ui::CanvasToolbar canvasToolbar_;
    synth::ui::ToolbarButton& toggleModMatrixButton = canvasToolbar_.matrixButton();
    synth::ui::ToolbarButton& toggleMinimapButton = canvasToolbar_.minimapButton();
    synth::ui::ToolbarButton& autoArrangeButton = canvasToolbar_.autoArrangeButton();
    synth::ui::ToolbarButton toggleLibraryButton{"toggleLibrary"};
    synth::ui::ToolbarButton toggleBottomPanelButton{"toggleBottomPanel"};
    synth::ui::ToolbarButton themeToggleButton{"toggleTheme"};
    synth::ui::ToolbarButton searchButton{"search"}; // opens the command palette

    std::unique_ptr<juce::FileChooser> fileChooser;
    juce::ApplicationProperties appProperties; // declared before aiChatComponent, whose ctor reads it
    juce::PropertiesFile::Options propertiesOptions;
    MainComponentTimelineOpsHost timelineOpsHost_{*this}; // before aiService, which holds a pointer to it
    synth::AIIntegrationService aiService;
    synth::AccountService accountService{synth::branding::resolveApiBaseUrl()}; // before aiChatComponent
    // The app-wide sound pack installer; the Sampler picker shares it, so a download shows in both places.
    juce::SharedResourcePointer<synth::soundpacks::SoundPackInstaller> soundPackInstaller_;
    synth::maincomponent::EngineSettingsSource audioSettingsSource_{audioEngine, appProperties}; // Audio tab's view
    synth::AIChatComponent aiChatComponent;
    bool isAiPanelVisible{false}, isLibraryVisible{true}, isAlignmentGuidesEnabled{true};

    synth::ui::TrackChannelLinkController trackChannelLink_{audioEngine, timelineDoc, undoManager, graphEditor};
    synth::maincomponent::AudioInputSurface audioInputSurface_{audioEngine, timelineDoc,
                                                               [this] { launchSettingsWindow("Audio"); }};
    std::unique_ptr<synth::ui::LfoCurveAccess> lfoCurves_; // before timelinePanel, whose rows use it
    synth::ui::TimelinePanelComponent timelinePanel;
    synth::ui::MainViewHolder mainViewHolder_; // before bottomDock: outlives the host the dock may have moved into it
    synth::ui::BottomDockComponent bottomDock{timelinePanel, audioEngine,   timelineDoc, undoManager,
                                              graphEditor,   appProperties, lookAndFeel, &shortcutManager};
    synth::ui::MixerPlacementController mixerPlacement_{bottomDock, appProperties}; // after bottomDock
    bool isBottomDockVisible = false, bottomDockAutoHiddenByEmptyTabs_ = false;     // the latter: its last tab detached
    bool fitMixerAfterDockSlide_ = false;              // set when the dock starts opening; see finishPanelSlide()
    int timelinePanelHeight_ = 0;                      // 0 only before initialiseCommon() resolves it
    bool recordPendingPlay_ = false;                   // record is on, an audio take starts when the transport rolls
    bool wasTransportPlaying_ = false;                 // playing->stopped edge for the MIDI recorder's auto-commit
    synth::TransportNudgeState transportNudge_;        // message-thread memory of the last cursor-move request
    std::vector<AudioTake> audioTakes_;                // every take rolling now, one per recording Audio track
    juce::File currentBundleDir_;                      // invalid File = never saved; decides where a take is written
    juce::File assetSourceDir_, discardedAutosaveDir_; // both usually invalid; see MainComponent.cpp

    std::vector<std::unique_ptr<ProgrammaticApplyScope>> programmaticApplyScopes; // stack: undo/redo restore span
    std::unique_ptr<ProgrammaticApplyScope> aiApplyScope; // AI apply span; own slot, the pair may be unbalanced

    bool toolbarNarrowMode_{false}; // applyToolbarIcons() re-clones icons only on the transition
    bool toolbarLabelsShown_{true}; // the last-applied "Show button labels" preference
    int statusBarTickCount_{0};     // status bar updates every 2nd 10 Hz tick

    juce::String currentPatchName_{"Default"}; // declared before statusBar
    StatusBarComponent statusBar;
    std::unique_ptr<synth::CoreSoundSwapper> coreSoundSwapper_;   // before projectLoad_: dies after it
    std::unique_ptr<synth::ui::ProjectLoadPipeline> projectLoad_; // after the canvas, dock and status bar: dies first
    bool isDirty_ = false;    // recomputed from savedEditSerial_; never write false directly (use markDocumentClean())
    int savedEditSerial_ = 0; // AppUndoManager edit serial at the last save/load/new document
    int documentGeneration_ = 0; // bumped by guardUnsavedChanges() just before `proceed`; stale async loads compare it
    int lastAutosavedEditSerial_ = 0; // autosave's own baseline, separate from savedEditSerial_
    juce::uint32 lastAutosaveMs_ = 0; // wall-clock (getMillisecondCounter) of the last autosave write

    synth::TransportDoc committedTransport_; // the transport state the undo history and document last recorded
    synth::TransportDoc pendingTransport_;   // a changed value waiting out its debounce
    std::pair<int, int> lastTapStep_{0, -1}; // tap series of the latest transport step, its edit serial
    juce::uint32 pendingTransportSinceMs_ = 0;

    bool isBounceInProgress_ = false;  // ONE flag for Export Audio and Export Stems: the offline render is exclusive
    bool isCollectInProgress_ = false; // a Collect copy or archive zip is running behind its progress window
    std::unique_ptr<synth::BounceRunner> bounceRunner_;
    std::unique_ptr<synth::StemRunner> stemRunner_; // at most one of bounceRunner_/stemRunner_ is non-null
    juce::Component::SafePointer<synth::ui::ExportAudioDialog> exportDialog_; // owned by its DialogWindow, never by us

    synth::PluginScanService pluginScanService;
    synth::PluginScanService* activeScanService = &pluginScanService; // ours or the adopted one; never null

    synth::RecentProjects recentProjects;

    ShortcutManager shortcutManager;
    juce::ApplicationCommandManager commandManager;

    synth::midi::MidiRemoteFeedbackOutputs remoteFeedbackOutputs_; // before remoteEngine: it holds a raw sink pointer
    synth::midi::RemoteEngine remoteEngine;
    MainComponentRemoteActionInvoker remoteActionInvoker_{commandManager, audioEngine, undoManager, transportNudge_,
                                                          timelineDoc};
    synth::midi::MidiLearnController midiLearnController_{audioEngine,   graphEditor, remoteEngine,
                                                          midiRemoteDoc, undoManager, statusBar};
    std::unique_ptr<synth::midi::ControlSurfaces> controlSurfaces_; // made by wireControlSurfaces()
    juce::Component::SafePointer<juce::Component> focusedComponentOverrideForTest_;
    std::optional<EditSurface> editSurfaceOverrideForTest_; // consulted first by resolveEditSurface()
    bool midiRemoteDevicesOpenedAfterEngineUp_ = false;     // set by openMidiRemoteDevices(); test-only read

    // Lays the canvas into the main area, or into the Canvas tab's body (hidden when that tab is not showing).
    void layoutCanvas(juce::Rectangle<int> mainArea);
    // Gives the main area to the canvas or, for another main view, to mainViewHolder_.
    void layoutMainView(juce::Rectangle<int> mainArea);
    void handleMainViewChanged();
    // The swap motion (MainComponentMainViewMotion.cpp): pictures the main area before a swap, plays it after.
    void wireMainViewHooks();
    void beginMainViewSwapMotion();
    void playMainViewSwapMotion();
    // True while `view` (Timeline or MIDI Remote) is in the main area or is the open dock's active tab.
    bool isViewOnScreen(synth::ui::BottomDockComponent::Tab view) const;
    void focusMainViewIfOpen();   // a main area left empty has no region open
    void raiseMainWindow();       // toFront(true); counted for tests
    void refreshMinimapButton();  // greys the toggle out while the canvas is under the size floor
    void restoreCanvasMainView(); // the zoom and pan it had in the main area (canvasMainView_)
    // Applies a loaded project's canvas view; while the canvas sits in the panel it becomes the main-area view.
    void applyLoadedCanvasView(const synth::ViewDoc& view);
    void wireKnowledge();                 // makes each Knowledge edit an undo step (MainComponentKnowledge.cpp)
    juce::Rectangle<int> mainAreaBounds_; // where layoutMainView last put the main view
    bool canvasInDockLayout_ = false;     // the canvas was last laid into the dock (not the main area)
    bool canvasRecentrePending_ = false;  // it just moved there: fit its view once it is showing and settled
    // The canvas's zoom and pan as the main area had them, kept while it sits in the panel so it returns as it was.
    std::optional<synth::ViewDoc> canvasMainView_;

    void focusDockTabStripIfShowing(); // the "dockTabs" region; does nothing while it is closed
    void wireCanvasWindow();           // MainComponentCanvasWindow.cpp: the canvas's own window and its dock-back
    void reattachCanvas();             // puts the toolbar and canvas back under the dock, at their old z-order
    std::unique_ptr<synth::ui::CanvasWindowController> canvasWindow_; // borrows the canvas: reset first in the dtor
    synth::ui::FocusRegionRegistry focusRegions_;                     // a plain member, not a Desktop-global singleton
#if JUCE_MAC || JUCE_WINDOWS
    synth::update::UpdateManager updateManager;
#endif

    std::function<void(const juce::URL&)> urlOpener_ = [](const juce::URL& u) { u.launchInDefaultBrowser(); };
    std::unique_ptr<synth::telemetry::TelemetryService> telemetry_; // null in a plugin build

    // ---- Panel slide animations: each panel owns a [0..1] open fraction that resized() derives its size from ----
    juce::VBlankAnimatorUpdater vblankUpdater{this};
    synth::ui::AnimationDriver panelSlideAnim_; // ONE driver moves all three panels
    synth::ui::PanelSlide librarySlide_;
    synth::ui::PanelSlide aiPanelSlide_;
    synth::ui::PanelSlide timelineSlide_;

    static constexpr double kPanelSlideMs = 190.0;            // shared by all three slides
    synth::ui::MainViewSwapMotion mainViewSwapMotion_{*this}; // layers over the main area and the panel body

    const synth::ui::PanelSlide& panelSlide(SlidingPanel p) const noexcept;
    synth::ui::PanelSlide& panelSlide(SlidingPanel p) noexcept;
    /** THE panel-toggle seam: callers flip the flag, persist it, refresh the toolbar, then call this. */
    void beginPanelSlide();
    // Grows the dock or Own panel so the mixer's sections fit; call only when the mixer is newly shown.
    void fitMixerHostToSections();
    void applyPanelSlideFrame(float t);
    void finishPanelSlide();
    void setAlignmentGuidesEnabled(bool enabled);
    std::unique_ptr<synth::ToastHost> toast_; // transient message + Undo, over the surface its source names
    std::unique_ptr<struct MainComponentCommandPalette> commandPalette_; // Cmd+K (MainComponentCommandPalette.cpp)
    std::unique_ptr<struct MainComponentUndoHistory> undoHistory_;       // MainComponentUndoHistory.cpp
    std::unique_ptr<class MainComponentTouchedControl> touchedControl_;  // the AI panel's last-touched chip
    std::unique_ptr<struct MainComponentNameLinks> nameLinks_; // names in Synthy's replies (MainComponentNameLinks.cpp)

    // Constructed last so all child components exist. Do NOT set tooltips here.
    std::unique_ptr<juce::Component> shortcutHints_; // Cmd-hold shortcut hints overlay
    synth::ui::AppTooltipWindow tooltipWindow{this, &appProperties};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
