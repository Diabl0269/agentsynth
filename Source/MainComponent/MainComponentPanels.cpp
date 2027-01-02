// MainComponentPanels.cpp — plugin/snippet library refresh, repeat-selection, keyboard/focus
// arbitration (resolveEditSurface/keyPressed), resized()/toolbar icons, timeline panel slide
// animation, welcome screen, and the natural-scrolling/zoom-scroll preference toggles.
// MainComponent is declared in MainComponent.h; the rest of its implementation lives in the
// sibling MainComponent*.cpp units next to this one.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponent/MainComponentStatusBarTransport.h"
#include "MainComponent/MainComponentUndoHistory.h"
#include "MidiRemote/MidiRemotePreferences.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "ShortcutManager/AppCommands.h"
#include "ToastHost.h"
#include "UI/Chrome/UndoHistory/UndoHistoryPanel.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/PointEditing/PointZoomView.h"
#include "UI/Layout/PointEditorDuplicate.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorComponent.h"
#include "UI/Timeline/HandWaitSetting.h"
#include "WhatsNewData.h"
#include <algorithm>

namespace {

// True when `candidate` IS `ancestor` or sits anywhere inside its component subtree. The
// "click grabs focus" idiom (GraphEditor::mouseDown and every timeline sub-component that copies
// it) means the currently-focused component is always either a surface's root component itself or
// one of its rare children, never a cousin — checking both keeps resolveEditSurface() correct even
// if a sub-widget ever grows its own focusable child.
bool isOrIsChildOf(const juce::Component* candidate, const juce::Component& ancestor) noexcept {
    return candidate != nullptr && (candidate == &ancestor || ancestor.isParentOf(candidate));
}

} // namespace

void MainComponent::updateCommandShortcuts() {
    commandManager.commandStatusChanged();
    // Tooltips embed the resolved key ("Save preset  (Cmd+S)"), so a rebind has to re-run them or
    // every toolbar hint — and the minimap's — keeps advertising the old binding until some
    // unrelated toggle happens to refresh it.
    applyToolbarIcons();
}

// ---- Hosted plugins ----

void MainComponent::refreshPluginLibrary() {
    moduleLibrary.setPlugins(getPluginScanService().getKnownPluginIdentities());
}

void MainComponent::savePluginScanList() {
    if (auto xml = getPluginScanService().toXml()) {
        appProperties.getUserSettings()->setValue(kPluginScanListKey, xml->toString());
        appProperties.saveIfNeeded();
    }
}

// ---- Recent projects ----

void MainComponent::saveRecentProjects() {
    if (auto xml = recentProjects.toXml()) {
        appProperties.getUserSettings()->setValue(kRecentProjectsKey, xml->toString());
        appProperties.saveIfNeeded();
    }
}

/** The status-bar message both scan triggers post per candidate — factored out so the
 *  eager startup scan, which previously ran silently, reports progress exactly like the sidebar's
 *  manual row always has. */
synth::PluginScanService::ProgressFn MainComponent::makePluginScanProgressReporter() {
    return [this](const juce::String& fileOrIdentifier, int scanned, int total) {
        // Trailing segment, not File::getFileName(): an AudioUnit's identifier is not a path.
        statusBar.showMessage("Scanning plugins " + juce::String(scanned) + "/" + juce::String(total) + ": " +
                              fileOrIdentifier.fromLastOccurrenceOf("/", false, false));
    };
}

/** Starts a background scan of every format this build can host, reporting through the status
 *  bar and refreshing the library's Plugins section (and the saved list) when it finishes.
 *  Ignored while a scan is already running, and refused outright when the engine is Hosted —
 *  the scan re-launches `currentExecutableFile`, which inside a VST3/AU is the HOST's binary. */
void MainComponent::startPluginScan() {
    // Never inside a host. The scan re-launches `currentExecutableFile`, which in a VST3/AU build is
    // the HOST's binary — one extra copy of the DAW per candidate plugin. The host owns plugin
    // discovery in that world anyway. The scan LIST is still loaded and installed in hosted mode
    // (see the constructor): a session that hosts a plugin has to be able to resolve its identity,
    // it just cannot rebuild the list from here.
    if (audioEngine.isHosted()) {
        statusBar.showMessage("Plugin scanning is only available in the standalone app");
        return;
    }

    if (getPluginScanService().isScanning()) {
        statusBar.showMessage("Already scanning for plugins...");
        return;
    }

    statusBar.showMessage("Scanning for plugins...");

    // Progress arrives on the message thread (PluginScanService posts it), so touching the status
    // bar from here is safe. Completion is NOT wired here — pluginScanCompleted() (registered as a
    // Listener in the constructor) handles it uniformly for every trigger path, this button
    // included, so the eager startup scan gets exactly the same sidebar refresh and persisted save.
    getPluginScanService().scanAsync(synth::hostedPluginFormatNames(), makePluginScanProgressReporter(), nullptr);
}

/** The eager-population entry point, called ONCE by `Main.cpp` right after the real
 *  standalone window is created — never by this class's own constructor, and never for the
 *  plugin-hosted path (see below). Delegates to `getPluginScanService().ensureScanned(...)`,
 *  which is itself a one-shot-per-service no-op past the first call: a second call (a test, or a
 *  future picker that also wants to make sure the list is populated) is always safe to make.
 *
 *  Hosted mode (`AudioEngine::isHosted()`) is a deliberate no-op, matching `startPluginScan()`'s
 *  own refusal: `currentExecutableFile` inside a VST3/AU build is the HOST's binary, so scanning
 *  there would launch a copy of the DAW per candidate plugin, and the host owns plugin discovery
 *  in that world regardless. A hosted session still RESOLVES identities — against whatever list
 *  the constructor already restored from settings — it just never scans one itself; see
 *  docs/architecture/plugin-layer.md#plugin-scanning--a-crash-must-kill-a-child-not-the-app.
 *
 *  Passes a progress callback to `ensureScanned()` so the eager scan is not silent between start
 *  and the ONE completion message. `ensureScanned()`'s return says whether THIS call actually started the scan (false
 * for a redundant later call), so the "Scanning for plugins..." banner only appears when it is true. */
void MainComponent::maybeStartEagerPluginScan() {
    // See this method's header comment: hosted mode never scans, eagerly or otherwise.
    if (audioEngine.isHosted())
        return;
    if (getPluginScanService().ensureScanned(synth::hostedPluginFormatNames(), makePluginScanProgressReporter()))
        statusBar.showMessage("Scanning for plugins...");
}

// synth::PluginScanService::Listener — fired once per real scan, no matter which caller
// (the sidebar's row, maybeStartEagerPluginScan(), a future picker) actually triggered it.
// Consolidates what used to be startPluginScan()'s own inline completion lambda, so every
// trigger path gets the same status-bar message, sidebar refresh and persisted save.
void MainComponent::pluginScanCompleted(const synth::PluginScanService::Result& result) {
    savePluginScanList();
    refreshPluginLibrary();

    if (result.cancelled) {
        statusBar.showMessage("Plugin scan cancelled");
        return;
    }

    const int found = getPluginScanService().getNumKnownPlugins();
    juce::String message = "Found " + juce::String(found) + " plugin" + (found == 1 ? "" : "s");
    if (result.added > 0)
        message += " (" + juce::String(result.added) + " new)";
    if (result.failed > 0)
        message += "; " + juce::String(result.failed) + " could not be loaded and were skipped";
    statusBar.showMessage(message);
}

// ---- Snippets -----------------

/** Re-reads the snippets directory and pushes the list into the library sidebar. */
void MainComponent::refreshSnippetLibrary() {
    moduleLibrary.setSnippets(
        synth::SnippetManager::listSnippets(synth::SnippetManager::getDefaultSnippetsDirectory()));
}

// ---- Repeat ----

/** The repeat verb's ACTUAL work, split out from the command so it can be driven without the
 *  count dialog — tests call it directly, and a future scripting/AI caller gets the same door.
 *  Routed by the same resolveEditSurface() every other edit verb uses: TimelineClips repeats
 *  the clip selection, PianoRoll repeats the note selection, and Graph is deliberately
 *  unsupported (there is no "one block length further along" on a spatial canvas — Duplicate
 *  is the graph's answer, which is why getCommandInfo reports the command inactive there).
 *  `count` is clamped to [kMinRepeatCount, kMaxRepeatCount]; the callee owns its own undo
 *  transaction, so this must never be wrapped in another one.
 *  @return whatever the surface's verb returned — true when something was actually created. */
bool MainComponent::performRepeatSelection(int count) {
    // Clamped here as well as in the dialog: this is the public door (tests, and any future
    // scripting caller), and neither of those goes through the AlertWindow's own validation.
    const int repeats = juce::jlimit(kMinRepeatCount, kMaxRepeatCount, count);

    switch (resolveEditSurface()) {
    case EditSurface::TimelineClips:
        // Both surface verbs own their single recordTimelineChange for the WHOLE repeat — one
        // Cmd+Z undoes all N copies, so nothing here may open a transaction of its own.
        return timelinePanel.repeatSelectedClips(repeats);
    case EditSurface::PianoRoll:
        return timelinePanel.getPianoRoll().repeatSelectedNotes(repeats);
    case EditSurface::AudioEditor:
    case EditSurface::Mixer:
    case EditSurface::AutomationLane:
    case EditSurface::Graph:
        break;
    }
    // Graph: deliberately unsupported. Repeat tiles copies along a time axis the canvas doesn't
    // have; Duplicate is the graph's equivalent gesture, and getCommandInfo already reports the
    // command inactive here so the key never reaches this line in normal use. Mixer has no
    // "another one of these" gesture at all -- same inactive treatment, no equivalent to point to.
    return false;
}

/** Asks for a repeat count (async juce::AlertWindow, exactly promptSaveSnippet's modal idiom)
 *  and hands it to performRepeatSelection(). No-op (with a status-bar note) when the focused
 *  surface has nothing selected. Kept separate from performRepeatSelection so nothing but the
 *  keyboard/menu path ever has to pump a modal loop. */
void MainComponent::promptRepeatSelection() {
    juce::String subject;
    switch (resolveEditSurface()) {
    case EditSurface::TimelineClips:
        if (timelinePanel.hasClipSelection())
            subject = "selected clips";
        break;
    case EditSurface::PianoRoll:
        if (timelinePanel.getPianoRoll().hasNoteSelection())
            subject = "selected notes";
        break;
    case EditSurface::AudioEditor:
    case EditSurface::Mixer:
    case EditSurface::AutomationLane:
    case EditSurface::Graph:
        break;
    }

    if (subject.isEmpty()) {
        statusBar.showMessage("Repeat works on the timeline - select some clips or notes first");
        return;
    }

    auto* window =
        new juce::AlertWindow("Repeat", "How many copies of the " + subject + "?", juce::AlertWindow::NoIcon);
    window->addTextEditor("count", juce::String(kMinRepeatCount), "Repeats:");
    window->addButton("Repeat", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    // SafePointer + a unique_ptr taken inside the callback — promptSaveSnippet's modal idiom
    // exactly; see its comment for why the dialog can outlive this component.
    juce::Component::SafePointer<MainComponent> safeThis(this);

    synth::ui::PopupMotion::attach(*window);
    window->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, window](int result) {
                                std::unique_ptr<juce::AlertWindow> owned(window);
                                if (result != 1)
                                    return;

                                auto* self = safeThis.getComponent();
                                if (self == nullptr)
                                    return;

                                // getIntValue() returns 0 for anything unparseable, which the
                                // clamp turns into the minimum — an empty or garbage field
                                // repeats once rather than failing with a modal error.
                                const int requested = owned->getTextEditorContents("count").getIntValue();
                                const int repeats = juce::jlimit(kMinRepeatCount, kMaxRepeatCount, requested);
                                if (self->performRepeatSelection(repeats))
                                    self->statusBar.showMessage("Repeated " + juce::String(repeats) +
                                                                (repeats == 1 ? " time" : " times"));
                                else
                                    self->statusBar.showMessage("Nothing was repeated");
                            }),
                            false);
}

juce::Component* MainComponent::getFocusedComponentForMenu() const {
    if (focusedComponentOverrideForTest_ != nullptr)
        return focusedComponentOverrideForTest_.getComponent();
    return juce::Component::getCurrentlyFocusedComponent();
}

// ---- Keyboard/focus arbitration ----
// ---- Keyboard/focus arbitration ----
// Which surface currently owns Cmd+C/V/D (Space's togglePlayback is deliberately
// surface-independent — see ShortcutManager's binding comment and docs/control/shortcuts.md).
// TimelineClips/PianoRoll require BOTH the timeline panel to be visible AND real keyboard
// focus (juce::Component::getCurrentlyFocusedComponent()) to sit inside the clip-lane area /
// piano roll respectively — a hidden panel never owns the verbs, whatever a stale focus
// pointer points at. Every one of those surfaces already grabs focus on mouseDown (the canvas
// idiom GraphEditor::mouseDown established, followed by TimelineClipLaneArea/
// PianoRollComponent/AutomationLaneEditor), so "last-clicked surface owns the verbs" falls out
// of ordinary JUCE focus tracking with no extra bookkeeping in this class.
//
// Mixer follows the same "check it's actually showing before trusting a stale focus
// pointer" shape, but the mixer has THREE placements (MixerPlacementController::Placement) —
// docked on the tab strip, an "Own panel" strip, or detached into its own window — so its
// showing check is the same OR MainComponent::timerCallback already uses to gate meter ticks
// (bottomDock.isMixerShowing() covers Tab-docked-and-active and Window; mixerPlacement_.
// isOwnPanelShowing() covers Own panel); the timeline surfaces ask bottomDock.isTimelineShowing() (the
// active tab of a showing dock, its own window, or the main area). MixerPanelComponent is the mixer's single focusable
// leaf (every column's own controls are setWantsKeyboardFocus(false)), so isOrIsChildOf covers a column's controls too,
// not just the panel root itself. Public: both perform()/getCommandInfo() and FocusArbitrationTests.cpp call it
// directly.
MainComponent::EditSurface MainComponent::resolveEditSurface() const {
    if (editSurfaceOverrideForTest_.has_value())
        return *editSurfaceOverrideForTest_;

    // A hidden panel never owns the verbs, whatever a stale focus pointer inside it points at —
    // check visibility BEFORE even asking what's focused (the real focus, or a test's stand-in).
    if (bottomDock.isTimelineShowing()) {
        if (auto* focused = getFocusedComponentForMenu()) {
            if (isOrIsChildOf(focused, timelinePanel.getPianoRoll()) ||
                isOrIsChildOf(focused, timelinePanel.getDrumMachine()))
                return EditSurface::PianoRoll; // the drum machine shares the roll's verbs and zoom
            if (isOrIsChildOf(focused, timelinePanel.getAudioClipEditor()))
                return EditSurface::AudioEditor;
            // The panel itself holds the keys after a press on its ruler or bare chrome: the clips keep the verbs, so
            // "copy, click the ruler, paste" pastes there.
            if (isOrIsChildOf(focused, timelinePanel.getClipLaneArea()) ||
                (focused == &timelinePanel && !timelinePanel.clipEditorOpen()))
                return EditSurface::TimelineClips;
            if (timelinePanel.getAutomationLanes().laneOwning(focused).isValid() ||
                timelinePanel.getAutomationLanes().modulatorSourceOwning(focused).isNotEmpty())
                return EditSurface::AutomationLane;
        }
    }
    if (bottomDock.isMixerShowing() || mixerPlacement_.isOwnPanelShowing()) {
        if (auto* focused = getFocusedComponentForMenu()) {
            if (isOrIsChildOf(focused, bottomDock.getMixerPanel()))
                return EditSurface::Mixer;
        }
    }
    return EditSurface::Graph;
}

bool MainComponent::keyPressed(const juce::KeyPress& key) {
    // Esc cancels an armed MIDI Learn (docs/control/midi-remote-ui.md#the-learn-interaction),
    // ahead of everything below -- including GraphEditor's own canvas Escape (clears the selection),
    // which only reaches here at all when nothing is selected.
    if (key == juce::KeyPress::escapeKey && midiLearnController_.isPickingTarget()) {
        midiLearnController_.cancelPickTarget();
        return true;
    }
    if (key == juce::KeyPress::escapeKey && midiLearnController_.isArmed()) {
        midiLearnController_.cancelArmed();
        return true;
    }

    // The LAST stop for a key: JUCE bubbles an unhandled keyPressed up the parent chain, so
    // everything the focused surface wanted has already had its turn. Commands first, then the
    // global surface actions (below).
    //
    // The shortcut table also holds SURFACE actions — bare arrows, J/P/F, the tool digits — which
    // the components resolve themselves. A bare Left arrow that reached us means no surface claimed
    // it; it is not global, so it falls through untouched. The command resolution is "the first
    // action bound to this key that HAS a command", not "the first action bound to this key" —
    // otherwise a surface id sharing a key with a command in another category would shadow it,
    // silently, in whichever order the table happened to list them.
    for (const auto& action : shortcutManager.getActionsForKeyPress(key)) {
        const auto cmdId = AppCommands::getCommandForAction(action);
        if (cmdId == AppCommands::kNoCommand)
            continue;
        return commandManager.invokeDirectly(cmdId, true);
    }

    // Not a command: a global surface action of another area (the timeline's tool digits, J, P and F, ...) runs on
    // its owner, since the focused area passed the key on (MainComponentCommands.cpp).
    return forwardGlobalSurfaceKey(key);
}

void MainComponent::resized() {
    mainViewSwapMotion_.finishNow(); // the layers' rectangles belong to the layout they were pictured in
    // CANONICAL LAYOUT (docs/layout/chrome.md#application-chrome). Carve in order: toolbar strip, status bar,
    // AI panel and Undo History (right), mixer Own panel and bottom dock (bottom), library sidebar (left), canvas
    // (remainder). Dimensions come from the
    // themed Metrics tokens, with literal fallbacks for the headless test path.
    //
    // Each panel's SIZE is its open fraction times its full size, NOT a binary read of its
    // visible/hidden flag (docs/layout/animation.md). That is what makes this pass correct whenever it
    // runs — window resize, theme change, a timeline height drag mid-slide — and what lets a
    // toggle animate by moving the fraction and calling straight back in here (see
    // beginPanelSlide()). A fraction resting at 0 or 1 lays out pixel-identically to the old
    // binary carve; sidebarCollapsedWidth is the library's own 0.
    int tbH = 44, sbH = 24; // 44 matches Theme::Metrics::toolbarHeight's default (see Theme.h)
    int libClosedW = 0, libOpenW = 200, aiOpenW = 300;
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel())) {
        const auto& m = lf->getTheme().metrics;
        tbH = m.toolbarHeight;
        sbH = m.statusBarHeight;
        libClosedW = m.sidebarCollapsedWidth;
        libOpenW = m.librarySidebarWidth;
        aiOpenW = m.aiPanelWidth;
    }
    libOpenW = librarySidebar_->openWidth(libOpenW); // wider while Sounds shows, eased between the two views
    const int libW = librarySlide_.sizeBetween(libClosedW, libOpenW);
    const int aiW = aiPanelSlide_.sizeBetween(0, aiOpenW);

    auto bounds = getLocalBounds();
    auto toolbarBounds = bounds.removeFromTop(tbH);
    toolbar.setBounds(toolbarBounds);

    // Gate the Drawable clone work to narrow-mode transitions only: layoutButtons() updates
    // toolbar.isNarrowMode(); we only re-run applyToolbarIcons() when the mode actually flips.
    const bool prevNarrow = toolbarNarrowMode_;
    toolbar.layoutButtons(toolbarBounds);
    toolbarNarrowMode_ = toolbar.isNarrowMode();
    if (toolbarNarrowMode_ != prevNarrow)
        applyToolbarIcons();

    statusBar.setBounds(bounds.removeFromBottom(sbH));

    // The right-hand column is carved first, so the AI panel (outermost) and the Undo History run from the toolbar to
    // the status bar and the bottom strips below stop at their left edge.
    //
    // The `|| isVisible()` on each panel here and below is the frame-0 case: a panel that has just been
    // made visible for an opening slide still measures 0 px, and must be pinned to a zero-size
    // rect at its docked edge rather than left showing the bounds it had when it was last open.
    // A panel that is both closed AND hidden is skipped entirely — its bounds are dead state, and
    // removeFrom*(0) would carve nothing from the canvas anyway.
    if (aiW > 0 || aiChatComponent.isVisible())
        aiChatComponent.setBounds(bounds.removeFromRight(aiW));
    // The Undo History sits between the canvas and the AI panel, on the shared slide (docs/layout/undo-history.md).
    if (auto* history = MainComponentUndoHistory::panelOf(*this);
        history != nullptr && (history->slide().getProgress() > 0.0f || history->isVisible()))
        history->setBounds(
            bounds.removeFromRight(history->slide().sizeBetween(0, synth::ui::UndoHistoryPanel::kWidth)));

    // The bottom dock sits above the status bar, across what the right-hand column left. Its height is the
    // USER's height (not the theme metric) scaled by the fraction, so the slide is up from — and
    // back down to — a zero-height rect against a pinned bottom edge.
    //
    // The Mixer's "Own panel" placement -- a second, INDEPENDENT bottom strip BELOW
    // the bottom dock carved next. It slides and has a user height like the dock, but
    // through its OWN PanelSlide inside MixerPlacementController (which calls back into this pass
    // each frame), so its carve is asked for rather than derived from a member here. Same "|| showing"
    // frame-0 guard as every other panel above. Carved FIRST (before the bottom dock below)
    // so it claims the window's actual bottom edge -- carving it second would instead stack it
    // ABOVE the bottom dock, the opposite of docs/mixer/panel.md's own layout.
    const int dockMinHeight = defaultTimelinePanelHeight();
    const bool dockOpen = timelineSlide_.getProgress() > 0.0f || bottomDock.isVisible();
    mixerPlacement_.setLayoutContext(getHeight(), dockOpen ? dockMinHeight : 0);
    const int ownCarve = mixerPlacement_.getCarveHeight();
    if (ownCarve > 0 || mixerPlacement_.isOwnPanelShowing())
        mixerPlacement_.setBounds(bounds.removeFromBottom(ownCarve));

    if (dockOpen) {
        // Re-clamped every pass: the window may have shrunk since the height was set (or persisted
        // on a larger one), and the canvas must stay usable.
        timelinePanelHeight_ = clampTimelinePanelHeight(timelinePanelHeight_);
        // With the Own panel open too, the two strips share the same 3/4-of-the-window budget: the
        // dock gives way (never below its own minimum) rather than eat the canvas. Local only --
        // the stored, persisted height is the user's wish and comes back when the Own panel closes.
        const int dockHeight =
            getHeight() > 0 ? std::min(timelinePanelHeight_, std::max(dockMinHeight, (getHeight() * 3) / 4 - ownCarve))
                            : timelinePanelHeight_;
        bottomDock.setBounds(bounds.removeFromBottom(timelineSlide_.sizeBetween(0, dockHeight)));
    }

    if (libW > 0 || librarySidebar_->isVisible())
        librarySidebar_->setBounds(bounds.removeFromLeft(libW));

    layoutMainView(bounds);
    if (toast_)
        toast_->setCanvasArea(bounds);

    // Full window bounds on EVERY layout pass, whether or not it's currently visible —
    // it must always cover the toolbar/canvas the moment it's shown, and a stale rect from before
    // the last resize would leave gaps around the edges.
    if (welcomeScreen_)
        welcomeScreen_->setBounds(getLocalBounds());
}

// ---- Toolbar icon + text application ----
// Give every toolbar button its glyph and colour group (the button rebuilds its art from the active
// theme, so this also re-colours the bar on a theme switch), push the status-bar master-mute glyph,
// and manage icon-only vs icon+text text per narrow mode. Headless (no AppLookAndFeel) the buttons
// simply have no art.
void MainComponent::applyToolbarIcons() {
    using synth::theme::Icon;
    using Group = synth::ui::ToolbarGroup;

    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());

    // In narrow mode the buttons are 32 px wide — icon only, no text. In wide mode the
    // toggle buttons carry stateful text; the rest carry a static label.
    const bool iconOnly = toolbarNarrowMode_;

    toggleLibraryButton.setIcon(Icon::ToggleLibrary, Group::View);
    newButton.setIcon(Icon::ActionNew, Group::File);
    saveButton.setIcon(Icon::ActionSave, Group::File);
    loadButton.setIcon(Icon::ActionLoad, Group::File);
    settingsButton.setIcon(Icon::ActionSettings, Group::Housekeeping);
    feedbackButton.setIcon(Icon::ActionFeedback, Group::Feedback);
    undoButton.setIcon(Icon::ActionUndo, Group::Edit);
    redoButton.setIcon(Icon::ActionRedo, Group::Edit);
    searchButton.setIcon(Icon::ToolbarSearch, Group::View);
    canvasToolbar_.addButton().setIcon(Icon::ToolbarAddTrack, Group::Edit);
    autoArrangeButton.setIcon(Icon::ActionAutoArrange, Group::Edit);
    toggleModMatrixButton.setIcon(Icon::ToggleMatrix, Group::View);
    toggleMinimapButton.setIcon(Icon::ToggleMinimap, Group::View);
    toggleAiPanelButton.setIcon(Icon::ToggleAI, Group::AI);
    toggleBottomPanelButton.setIcon(Icon::TogglePanel, Group::View);
    themeToggleButton.setIcon(Icon::ThemeToggle, Group::Housekeeping);

    // Muted lights in the warning colour, as a module card's Mute does.
    if (lf != nullptr)
        statusBar.getMasterMuteButton().setOnColour(lf->getTheme().colors.warning);

    // The lit (solid chip) state AppLookAndFeel::drawToolbarButton paints.
    // dontSendNotification: onClick already flips the visibility flag by hand; sendNotification
    // would re-fire the button's own listener and double-toggle.
    toggleLibraryButton.setToggleState(isLibraryVisible, juce::dontSendNotification);
    toggleMinimapButton.setToggleState(graphEditor.isMinimapVisible(), juce::dontSendNotification);
    toggleModMatrixButton.setToggleState(graphEditor.isModMatrixVisible(), juce::dontSendNotification);
    toggleAiPanelButton.setToggleState(isAiPanelVisible, juce::dontSendNotification);
    toggleBottomPanelButton.setToggleState(isBottomDockVisible, juce::dontSendNotification);

    applyToolbarLabels(iconOnly);

    // Tooltips remain available even in icon-only mode; include shortcut hints where applicable.
    auto hint = [&](const juce::String& base, const juce::String& action) {
        return synth::ui::formatShortcutHint(
            base, ShortcutManager::keyPressToDisplayString(shortcutManager.getBinding(action)));
    };

    newButton.setTooltip(hint("New patch", "newPatch"));
    saveButton.setTooltip(hint("Save project", "savePreset"));
    loadButton.setTooltip(hint("Load a patch or project", "openProject"));
    settingsButton.setTooltip(hint("Open settings", "openSettings"));
    feedbackButton.setTooltip(hint("Send feedback", "openFeedback"));
    undoButton.setTooltip(hint("Undo", "undo"));
    redoButton.setTooltip(hint("Redo", "redo"));
    searchButton.setTooltip(hint("Search everything (type + to add)", "openCommandPalette"));
    canvasToolbar_.addButton().setTooltip(hint("Add a track, module, preset or marker", "openAddTrackMenu"));
    autoArrangeButton.setTooltip(hint("Auto-arrange modules", "autoArrange"));
    themeToggleButton.setTooltip("Toggle light/dark mode");

    const juce::String matrixBase = graphEditor.isModMatrixVisible() ? "Hide Mod Matrix" : "Show Mod Matrix";
    toggleModMatrixButton.setTooltip(hint(matrixBase, "toggleModMatrix"));

    refreshMinimapButton();
    // The map itself advertises the same binding on hover. MinimapComponent has no ShortcutManager
    // dependency, so the display string is resolved here and pushed down.
    graphEditor.getMinimap().setShortcutHint(
        ShortcutManager::keyPressToDisplayString(shortcutManager.getBinding("toggleMinimap")));

    const juce::String aiBase = isAiPanelVisible ? "Hide AI Panel" : "Show AI Panel";
    toggleAiPanelButton.setTooltip(hint(aiBase, "toggleAiPanel"));

    aiChatComponent.setKnowledgeSwitchTooltip(hint("Use Knowledge for this song", "toggleKnowledge"));

    const juce::String bottomPanelBase = isBottomDockVisible ? "Hide Panel" : "Show Panel";
    toggleBottomPanelButton.setTooltip(hint(bottomPanelBase, "toggleBottomPanel"));
    const auto sidePaneKey = ShortcutManager::keyPressToDisplayString(shortcutManager.getBinding("toggleSidePane"));
    bottomDock.getMixerPanel().getSidePaneButton().setShortcutText(sidePaneKey);
    bottomDock.getMixerPanel().refreshShortcutHints();
    timelinePanel.getSidePaneButton().setShortcutText(sidePaneKey);
    // The swap icons' keys are positional (they follow the tab order), so the dock asks for each binding itself.
    bottomDock.setShortcutTextSource([this](const juce::String& actionId) {
        return ShortcutManager::keyPressToDisplayString(shortcutManager.getBinding(actionId));
    });
    bottomDock.refreshShortcutTexts();

    refreshLibraryToggleTooltip();
    MainComponentStatusBarTransport::refreshTooltips(*this);
}

// ---- Timeline panel height (user-resizable, persisted) ----

// Metrics::timelinePanelHeight (220 headless) — the DEFAULT height and the MINIMUM the user can
// drag down to, never the fixed height it used to be.
int MainComponent::defaultTimelinePanelHeight() const {
    if (auto* lf = dynamic_cast<const synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        return lf->getTheme().metrics.timelinePanelHeight;
    return 220; // headless literal fallback, same pattern as resized()
}

// [defaultTimelinePanelHeight(), 75% of the window height]. Applied on every layout pass, so a
// height saved on a big window can never swallow a smaller window's canvas. Before the first
// layout (window height still 0) only the floor applies — otherwise construction would clamp a
// persisted height away against a window that doesn't exist yet.
int MainComponent::clampTimelinePanelHeight(int desiredHeight) const {
    const int minHeight = defaultTimelinePanelHeight();
    // Window not laid out yet: only the floor applies, so a persisted height survives construction
    // and is capped by the first real resized() instead.
    const int maxHeight =
        getHeight() > 0 ? std::max(minHeight, (getHeight() * 3) / 4) : std::max(minHeight, desiredHeight);
    return juce::jlimit(minHeight, maxHeight, desiredHeight);
}

// Clamps, stores and re-lays-out (live, once per drag callback — user-driven, not a
// free-running repaint). `persist` writes kTimelinePanelHeightKey; the drag does that only on
// mouse-up.
void MainComponent::setTimelinePanelHeight(int desiredHeight, bool persist) {
    const int clamped = clampTimelinePanelHeight(desiredHeight);
    if (clamped != timelinePanelHeight_) {
        timelinePanelHeight_ = clamped;
        // One layout pass per drag callback — user-driven, so it is not a free-running repaint.
        resized();
    }
    if (persist) {
        appProperties.getUserSettings()->setValue(kTimelinePanelHeightKey, timelinePanelHeight_);
        appProperties.saveIfNeeded();
    }
}

// ---- Panel slides (one driver, three fractions) ----

// The three fractions, addressed by name (test seams above; nothing else needs this).
const synth::ui::PanelSlide& MainComponent::panelSlide(SlidingPanel p) const noexcept {
    switch (p) {
    case SlidingPanel::Library:
        return librarySlide_;
    case SlidingPanel::AiChat:
        return aiPanelSlide_;
    case SlidingPanel::Timeline:
        break;
    }
    return timelineSlide_;
}

synth::ui::PanelSlide& MainComponent::panelSlide(SlidingPanel p) noexcept {
    return const_cast<synth::ui::PanelSlide&>(static_cast<const MainComponent*>(this)->panelSlide(p));
}

void MainComponent::beginPanelSlide() {
    // A panel that is OPENING must be visible before its first frame; a panel that is CLOSING
    // stays visible for the whole slide and disappears only in finishPanelSlide(). Hiding it here
    // instead is what used to make "close" not an animation at all — it just vanished.
    if (isLibraryVisible)
        librarySidebar_->setVisible(true);
    if (isAiPanelVisible)
        aiChatComponent.setVisible(true);
    if (isBottomDockVisible)
        bottomDock.setVisible(true);
    auto* history = MainComponentUndoHistory::panelOf(*this);
    if (history != nullptr && history->wantsOpen())
        history->setVisible(true);

    // No VBlank reaches an off-screen component, so an off-screen toggle has to land NOW rather
    // than wait for frames that will never arrive (headless tests; a restore before the window
    // exists). Every slide is retargeted, not just the one whose flag moved: they share a driver,
    // so restarting it must carry any slide already in flight to its own target instead of
    // stranding it half-open. Each retarget starts from the fraction's CURRENT value — a
    // mid-flight reversal, not a jump to an extreme.
    const bool canAnimate = isShowing();
    const bool libTweening = librarySlide_.retarget(isLibraryVisible ? 1.0f : 0.0f, canAnimate);
    const bool aiTweening = aiPanelSlide_.retarget(isAiPanelVisible ? 1.0f : 0.0f, canAnimate);
    // The dock opening is a "mixer shown" moment when Mixer is its active tab; the fit waits for the
    // slide to land, so it measures the panel at its real height.
    if (isBottomDockVisible && timelineSlide_.getProgress() < 1.0f)
        fitMixerAfterDockSlide_ = true;
    const bool timelineTweening = timelineSlide_.retarget(isBottomDockVisible ? 1.0f : 0.0f, canAnimate);
    const bool historyTweening =
        history != nullptr && history->slide().retarget(history->wantsOpen() ? 1.0f : 0.0f, canAnimate);

    if (!(libTweening || aiTweening || timelineTweening || historyTweening)) {
        finishPanelSlide();
        return;
    }

    // Lay out once at the fractions' current values BEFORE the first frame: a panel that just
    // became visible would otherwise be painted at the bounds it had when it was last open, in
    // the gap before the next VBlank — the flash this whole path exists to remove.
    resized();
    panelSlideAnim_.start(
        vblankUpdater, kPanelSlideMs, synth::ui::easeInOutCubic, [this](float t) { applyPanelSlideFrame(t); },
        [this] { finishPanelSlide(); });
}

// Per-frame body of the slide above: advance all three fractions, then re-lay-out.
void MainComponent::applyPanelSlideFrame(float t) {
    librarySlide_.applyTweenAt(t);
    aiPanelSlide_.applyTweenAt(t);
    timelineSlide_.applyTweenAt(t);
    if (auto* history = MainComponentUndoHistory::panelOf(*this))
        history->slide().applyTweenAt(t);
    // The single geometry authority: every panel's size comes back out of the fractions, and the
    // canvas gets whatever is left. No repaint() call — moving a child's bounds already
    // invalidates both the region it left and the one it arrived at, and a full-window repaint per
    // frame is exactly what the no-free-running-repaint rule forbids.
    resized();
}

// End of the slide (its completion callback, and the synchronous path's whole body): stop the
// driver, pin the exact end fractions, hide whatever finished closing, lay out.
void MainComponent::finishPanelSlide() {
    // Time-bounded by construction: the driver auto-stops at t == 1 and this drops it, so nothing
    // is left registered with the VBlank updater between slides.
    panelSlideAnim_.stop(vblankUpdater);
    librarySlide_.finish(); // pin the EXACT end fractions — the last frame need not be t == 1
    aiPanelSlide_.finish();
    timelineSlide_.finish();
    auto* history = MainComponentUndoHistory::panelOf(*this);
    if (history != nullptr)
        history->slide().finish();

    // Closed at rest: hidden only once the slide is actually done, and BEFORE the final layout so
    // a fully-closed panel keeps its bounds out of the canvas carve entirely.
    if (!isLibraryVisible)
        librarySidebar_->setVisible(false);
    if (!isAiPanelVisible)
        aiChatComponent.setVisible(false);
    if (!isBottomDockVisible)
        bottomDock.setVisible(false);
    if (history != nullptr && !history->wantsOpen())
        history->setVisible(false);

    resized();

    if (fitMixerAfterDockSlide_) {
        fitMixerAfterDockSlide_ = false;
        fitMixerHostToSections();
    }
    // Last, so what waited for the timeline (a call-out under one of its buttons) sees the final bounds.
    timelineSlide_.runSettled();
}

// Runs once per "the mixer was just shown" (the dock opened or switched to the Mixer tab, the Own
// panel opened, app start), never on an ordinary resize: a user who then drags the dock shorter
// keeps that height, and the sections squeeze instead (MixerSectionLayout::resolve). Only ever
// grows, through the panel's growHost -- the same clamped path a divider drag uses -- so the canvas
// keeps the minimum the dock's own resize handle leaves it.
void MainComponent::fitMixerHostToSections() {
    if (bottomDock.isInMainArea(synth::ui::BottomDockComponent::Tab::Mixer))
        return; // fills the main area; growing would resize the shared panel height
    using Placement = synth::ui::MixerPlacementController::Placement;
    const bool ownPanelOpen =
        mixerPlacement_.isOwnPanelShowing() && mixerPlacement_.getCarveHeight() == mixerPlacement_.getOwnPanelHeight();
    const bool dockedTabShowing = mixerPlacement_.getPlacement() == Placement::Tab && isBottomDockVisible &&
                                  bottomDock.isMixerTabActive() && timelineSlide_.getProgress() >= 1.0f;
    if (ownPanelOpen || dockedTabShowing)
        bottomDock.getMixerPanel().growHostToFitSections();
}

// No longer a toggle (that's toggleBottomPanelButton's job now, see its onClick) --
// opens the dock if it's hidden and switches to `tab`; a no-op if that tab is already showing or
// `tab` is the view in the main area (it has no tab then).
// mixerPlacement_.revealOrToggle() is Mixer's OWN Own-panel/Window placement detour, unrelated to
// the tab strip: it returns true and handles everything itself when Mixer isn't in Tab placement.
void MainComponent::showBottomDockTab(synth::ui::BottomDockComponent::Tab tab) {
    using Tab = synth::ui::BottomDockComponent::Tab;
    if (bottomDock.getMainView() == tab || (tab == Tab::Mixer && mixerPlacement_.revealOrToggle()))
        return;
    // The canvas has no host: setActiveTab() raises its window while it has one.
    auto* host = bottomDock.hostForTab(tab);
    if (host != nullptr && host->isDetached()) {
        host->bringDetachedWindowToFront();
        return;
    }
    if (bottomDock.isViewInOwnWindow(tab)) {
        bottomDock.setActiveTab(tab);
        return;
    }
    ensureBottomDockOpen();
    bottomDock.setActiveTab(tab);
}

// The Cmd+Shift+B action.
// The Mixer or Timeline holding the keys, wherever it sits (the walk starts at the globally focused component, so a
// view in its own window is found); else the view in the main area; else the dock's active tab; else the Mixer's own
// strip. With the dock hidden the press means "let me see the pane", so the dock opens and the pane is forced open
// rather than toggled (a remembered-open pane would otherwise close as it appears).
bool MainComponent::toggleActiveSidePane() {
    using Tab = synth::ui::BottomDockComponent::Tab;
    auto* focused = getFocusedComponentForMenu();
    // A hidden view can still hold the keys for a moment, so it is ignored. The top level is not asked: a window that
    // was never put on screen (a headless run) reports itself hidden.
    for (auto* c = focused; c != nullptr && c->getParentComponent() != nullptr; c = c->getParentComponent())
        if (!c->isVisible())
            focused = nullptr;
    for (auto* c = focused; c != nullptr; c = c->getParentComponent()) {
        if (auto* mixer = dynamic_cast<synth::ui::MixerPanelComponent*>(c))
            return mixer->toggleSidePane();
        if (auto* timeline = dynamic_cast<synth::ui::TimelinePanelComponent*>(c))
            return timeline->toggleSidePane(false);
    }
    const auto mainView = bottomDock.getMainView();
    if (mainView == Tab::Mixer)
        return bottomDock.getMixerPanel().toggleSidePane();
    if (mainView == Tab::Timeline)
        return timelinePanel.toggleSidePane(false);
    if (isBottomDockVisible && bottomDock.hasActiveSidePane())
        return bottomDock.toggleActiveSidePane();
    if (mixerPlacement_.isOwnPanelShowing())
        return bottomDock.getMixerPanel().toggleSidePane();
    if (!bottomDock.hasActiveSidePane())
        return false;
    ensureBottomDockOpen();
    return bottomDock.toggleActiveSidePane(/*forceOpen=*/true);
}

// The "open if closed" half other reveal sites (a channel-chip click, "Edit MIDI
// assignment...", a focus-region open callback) also need, without switching tabs themselves.
void MainComponent::ensureBottomDockOpen() {
    if (isBottomDockVisible)
        return;
    isBottomDockVisible = true;
    bottomDockAutoHiddenByEmptyTabs_ = false;
    appProperties.getUserSettings()->setValue(kBottomDockVisibleSettingKey, "1");
    appProperties.getUserSettings()->saveIfNeeded();
    applyToolbarIcons();
    beginPanelSlide();
}

// ---- Collapsible library sidebar (slides, persisted) ----
// Collapse/expand the library sidebar. Slides to the target layout (beginPanelSlide()).
void MainComponent::setLibraryVisible(bool v) {
    isLibraryVisible = v;
    appProperties.getUserSettings()->setValue("librarySidebarVisible", v ? "1" : "0");
    appProperties.getUserSettings()->saveIfNeeded();
    // Refresh the toggle button's wide-mode label, toggled-pill state and tooltip.
    applyToolbarLabels(toolbarNarrowMode_);
    toggleLibraryButton.setToggleState(v, juce::dontSendNotification);
    refreshLibraryToggleTooltip();

    beginPanelSlide();
}

// ---- Welcome screen -----------------

// A no-op when welcomeScreen_ is null (Hosted mode) or already hidden — every guarded action's
// `proceed` continuation calls this unconditionally as its LAST step, so it must tolerate both.
void MainComponent::hideWelcomeScreen() {
    // A no-op is deliberately safe here: null in Hosted mode, and every guarded action's `proceed`
    // continuation (loadPresetGuarded, newPatch) calls this unconditionally as its last step even
    // when the welcome screen was never showing in the first place (e.g. the toolbar's own Load
    // button, not the welcome screen, triggered the load). Every load path ends here, so a freshly loaded
    // patch is revealed on the canvas even when it sits in the bottom panel.
    ensureCanvasShowing();
    if (welcomeFade_)
        welcomeFade_->setShown(false); // fades out, then hides
}

// Reopens the overlay (AppCommands::showWelcomeScreen, wired to the macOS Help menu in
// Main.cpp) with a freshly re-pruned recent-projects list — the list may have changed since it
// was last shown.
void MainComponent::showWelcomeScreen() {
    if (!welcomeScreen_)
        return;
    // The list may have changed since it was last shown (a project saved/opened elsewhere, or
    // pruned since a bundle moved/vanished) — re-pruned exactly like the Load menu does before
    // building its own Recent Projects submenu.
    if (recentProjects.pruneMissing() > 0)
        saveRecentProjects();
    welcomeScreen_->setRecentProjects(recentProjects.getEntries());
    // Reopened while hidden means a project is open underneath: show it over that project, closable. The launch
    // screen (still on show) has nothing to return to and stays as it is.
    if (isWelcomeScreenHidden())
        welcomeScreen_->setDismissible(true);
    welcomeScreen_->toFront(false);
    welcomeFade_->setShown(true);
    welcomeScreen_->focusFirstControl();
}

// A small, synchronous, no-network dialog listing recent commit subjects
// captured at CMake CONFIGURE time (see the root CMakeLists.txt's "What's New" block and
// WhatsNewData.h). Never invoked from a test — it would open a real modal juce::AlertWindow, same
// caution as every other real-dialog entry point in this file.
// Build-time "What's New" dialog (Feature 2) — a synchronous, no-network juce::AlertWindow
// listing synth::whatsnew::kHighlights. Never invoked from a test (it would open a real modal).
void MainComponent::showWhatsNewDialog() {
    juce::String message = juce::String(synth::whatsnew::kReleaseTag) + "\n\n";
    for (int i = 0; i < synth::whatsnew::kHighlightsCount; ++i)
        message << "- " << synth::whatsnew::kHighlights[i] << "\n";

    auto options = juce::MessageBoxOptions()
                       .withIconType(juce::MessageBoxIconType::InfoIcon)
                       .withTitle("What's New")
                       .withMessage(message)
                       .withButton("Close")
                       .withAssociatedComponent(this);
    juce::AlertWindow::showAsync(options, nullptr);
}

void MainComponent::openContributePage() { urlOpener_(juce::URL(synth::branding::kContributeUrl)); }

// ---- Alignment guides toggle (UI Phase 7 - Item 4) ----
void MainComponent::setAlignmentGuidesEnabled(bool enabled) {
    isAlignmentGuidesEnabled = enabled;
    graphEditor.setAlignmentGuidesEnabled(enabled);
}

// =============================================================================
// Timeline app wiring
// =============================================================================

void MainComponent::applyNaturalScrollingPreference() {
    // The preference is phrased POSITIVELY ("Natural scrolling", default on) because that is how
    // the OS phrases it, while the components carry the inversion flag — so this is the one place
    // the polarity is flipped. Both surfaces get the same value: one preference, not two, because a
    // user who wants their wheel flipped wants it flipped everywhere.
    const bool natural = appProperties.getUserSettings() == nullptr ||
                         appProperties.getUserSettings()->getBoolValue(kNaturalScrollingKey, true);
    timelinePanel.setScrollInverted(!natural);
    timelinePanel.getPianoRoll().setScrollInverted(!natural);
}

void MainComponent::applyZoomScrollPreference() {
    // Same shape as applyNaturalScrollingPreference above. Phrased POSITIVELY in Preferences ("Scroll up to zoom in",
    // default on) while the components carry the INVERSION flag, so this is the one place the polarity flips — exactly
    // the natural-scrolling idiom next door. ONE call, to the panel: setZoomScrollInverted forwards to the piano roll
    // itself (see its header comment), so reaching into getPianoRoll() here would be a second writer
    // for the same flag and the two could drift.
    const bool upZoomsIn = appProperties.getUserSettings() == nullptr ||
                           appProperties.getUserSettings()->getBoolValue(kZoomScrollUpZoomsInKey, true);
    timelinePanel.setZoomScrollInverted(!upZoomsIn);
    synth::ui::setPointZoomScrollInverted(!upZoomsIn); // the curve and EQ windows
}

void MainComponent::applyTimelineTransportPreferences() {
    if (auto* settings = appProperties.getUserSettings()) {
        timelinePanel.setFollowPointPercent(
            settings->getIntValue(synth::ui::kFollowPointPercentKey, timelinePanel.getFollowPointPercent()));
        timelinePanel.refreshTransportTooltips();
        timelinePanel.refreshSectionsStripSetting(); // the Sections strip toggle (Preferences > Timeline)
        // Where Cmd+D puts copies of points (Preferences > Timeline), applied at launch and on every change.
        synth::ui::setDuplicatePlacement(synth::ui::duplicatePlacementFromString(
            settings->getValue(synth::ui::kDuplicatePlacementKey, "afterLast")));
        automationRecorder.setHandLingerMs(synth::ui::handWaitSeconds(settings) * 1000.0);
        synth::SnapshotBlend::setHandWaitSeconds(synth::ui::handWaitSeconds(settings)); // the same wait, off a lane
    }
}

void MainComponent::applyMidiRemotePreferences() {
    const auto* settings = appProperties.getUserSettings();
    if (settings == nullptr)
        return;
    const auto defaultTakeover = synth::midi::loadDefaultTakeover(*settings);
    remoteEngine.setDefaultTakeover(defaultTakeover);
    bottomDock.getMidiRemotePanel().setDefaultTakeover(defaultTakeover);

    const bool showBadges = synth::midi::loadShowBadges(*settings);
    if (showBadges == synth::ui::midilearn::areMappedBadgesVisible())
        return;
    synth::ui::midilearn::setMappedBadgesVisible(showBadges);
    graphEditor.repaintMidiLearnBadges();
    bottomDock.getMixerPanel().repaint();
    timelinePanel.repaint();
}

namespace synth::ui {
juce::Component& asComponent(MixerPanelComponent& mixer) { return mixer; } // for MainComponentCommands.cpp

// What a mixer key left, for the toast a closed mixer gets ("Inserts shown"); empty for any other action.
juce::String sectionStateWord(MixerPanelComponent& mixer, const juce::String& actionId) {
    if (actionId == "mixerResetLoudness")
        return "Whole-song loudness reset";
    const bool inserts = actionId == "mixerToggleInserts";
    const bool sends = actionId == "mixerToggleSends";
    if (!inserts && !sends && actionId != "mixerToggleEq")
        return {};
    const auto section = inserts ? MixerSection::Inserts : sends ? MixerSection::Sends : MixerSection::Eq;
    return juce::String(inserts ? "Inserts"
                        : sends ? "Sends"
                                : "EQ") +
           (mixer.getSectionLayout().isHidden(section) ? " hidden" : " shown");
}
} // namespace synth::ui

// ---- The Undo History panel (MainComponentUndoHistory.h) ----
// Built once, toggled by its command, slid with the other side panels (one driver, beginPanelSlide), refreshed when
// the undo stack changes, and given the keys when it opens. Session-only: the history it lists is the session's, so it
// starts closed every launch. Here rather than in a unit of its own: one more .cpp including MainComponent.h widens
// every header it reaches.

MainComponentUndoHistory::MainComponentUndoHistory(MainComponent& owner)
    : mc(owner)
    , panel(std::make_unique<synth::ui::UndoHistoryPanel>(owner.undoManager)) {}

MainComponentUndoHistory::~MainComponentUndoHistory() = default;

void MainComponentUndoHistory::install(MainComponent& mc) {
    mc.undoHistory_ = std::make_unique<MainComponentUndoHistory>(mc);
    auto& panel = *mc.undoHistory_->panel;
    mc.addChildComponent(panel);
    panel.onCloseRequested = [&mc] {
        if (auto* p = panelOf(mc); p != nullptr && p->wantsOpen())
            toggle(mc);
    };
    panel.onJumped = [&mc] {
        mc.undoButton.setEnabled(mc.undoManager.canUndo());
        mc.redoButton.setEnabled(mc.undoManager.canRedo());
    };
    panel.setShortcutText(ShortcutManager::keyPressToDisplayString(mc.shortcutManager.getBinding("toggleUndoHistory")));
}

synth::ui::UndoHistoryPanel* MainComponentUndoHistory::panelOf(MainComponent& mc) {
    return mc.undoHistory_ != nullptr ? mc.undoHistory_->panel.get() : nullptr;
}

juce::Component* MainComponentUndoHistory::hintTarget(MainComponent& mc) {
    auto* panel = panelOf(mc);
    return panel != nullptr ? &panel->getCloseButton() : nullptr;
}

void MainComponentUndoHistory::toggle(MainComponent& mc) {
    auto* panel = panelOf(mc);
    if (panel == nullptr)
        return;
    const bool open = !panel->wantsOpen();
    const bool hadKeys = panel->hasKeyboardFocus(true);
    panel->setWantsOpen(open);
    panel->setShortcutText(
        ShortcutManager::keyPressToDisplayString(mc.shortcutManager.getBinding("toggleUndoHistory")));
    if (open)
        panel->refresh();
    mc.beginPanelSlide();
    if (open)
        panel->focusList();
    else if (hadKeys)
        mc.focusMainView(); // the keys never stay on a panel that is going away
}
