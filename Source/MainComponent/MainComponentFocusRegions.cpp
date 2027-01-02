// MainComponentFocusRegions.cpp -- the focus-region registry's contents and Tab-cycle order. The order follows the
// layout: toolbar, library, the view in the main area, the dock's tab strip, the views in the dock, then the AI
// panel, the Undo History and the Mod Matrix. Rebuilt on every detach, redock and main-view change.
#include "MainComponent.h"
#include "MainComponent/MainComponentUndoHistory.h"
#include "UI/Chrome/UndoHistory/UndoHistoryPanel.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/CanvasWindow/CanvasWindowController.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/Mixer/MixerPanelComponent/MixerFocusRegion.h"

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

void MainComponent::rebuildFocusRegions() {
    // Cleared and rebuilt on every call so re-running it after a detach/redock or a swap never duplicates entries.
    // A hosted panel's detached-window focus region is registered once on its host, not here
    // (DetachablePanelHost::setHostedPanelFocusRegion).
    focusRegions_.clear();
    using Tab = synth::ui::BottomDockComponent::Tab;

    // The toolbar is chrome, always visible, with no closed state; no direct-focus shortcut targets it.
    focusRegions_.addRegion({"toolbar", &toolbar, nullptr, nullptr});
    focusRegions_.addRegion(
        {"library", librarySidebar_.get(), [this] { return isLibraryVisible; }, [this] { setLibraryVisible(true); }});

    // Open while the canvas is on screen: in the main area, or in the dock only on its Canvas tab.
    const auto addCanvas = [this] {
        if (canvasWindow_ != nullptr && canvasWindow_->isDetached())
            return; // the canvas window's own registry holds both regions
        // The canvas's own toolbar: one stop ahead of the canvas, open while the canvas is on screen.
        focusRegions_.addRegion({"canvasToolbar", &canvasToolbar_, [this] { return canvasToolbar_.isVisible(); },
                                 [this] { ensureCanvasShowing(); }});
        focusRegions_.addRegion(
            {"canvas", &graphEditor, [this] { return graphEditor.isVisible(); }, [this] { ensureCanvasShowing(); }});
    };
    // A view detached to its own window has nothing docked here to cycle to; Tab inside that window cycles its OWN
    // one-region registry instead (DetachedPanelWindow::keyPressed). In the main area a view is open whatever the
    // dock does (isViewOnScreen), and opening it there changes nothing.
    const auto addTimeline = [this] {
        if (bottomDock.getTimelineHost().isDetached())
            return;
        focusRegions_.addRegion({"timeline", &timelinePanel, [this] { return isViewOnScreen(Tab::Timeline); },
                                 [this] { showBottomDockTab(Tab::Timeline); }});
        // The side panels are Tab stops right after the track list, each only while on screen; Up/Down walk their
        // controls (FocusStepWithin.h).
        const auto timelineShowing = [this] { return isViewOnScreen(Tab::Timeline); };
        focusRegions_.addRegion(
            {"timelineRouting", &timelinePanel.getRoutingPane(),
             [this, timelineShowing] { return timelineShowing() && timelinePanel.getSidePane().isOpen(); }, nullptr});
        focusRegions_.addRegion({"scaleAssist", &timelinePanel.getPianoRoll().getScaleAssistPanel(),
                                 [this, timelineShowing] {
                                     return timelineShowing() && timelinePanel.getPianoRoll().isScalePanelShowing();
                                 },
                                 nullptr});
    };
    // Three placements, three shapes. Tab: open while the dock is open on the Mixer tab, or the Mixer is in the main
    // area. Window: the detached window's own registry covers it. Own panel: the same top-level window, so it needs
    // its own region here (the helper hardcodes the dock's Mixer tab, which is disabled in that placement).
    const auto addMixer = [this] {
        if (bottomDock.getMixerHost().isDetached())
            return;
        if (mixerPlacement_.getPlacement() == synth::ui::MixerPlacementController::Placement::Tab)
            synth::ui::registerMixerFocusRegion(focusRegions_, bottomDock, [this] { return isBottomDockVisible; });
        else if (mixerPlacement_.getPlacement() == synth::ui::MixerPlacementController::Placement::OwnPanel)
            focusRegions_.addRegion({"mixer", &bottomDock.getMixerPanel(),
                                     [this] { return mixerPlacement_.isOwnPanelShowing(); }, nullptr});
    };
    const auto addMidiRemote = [this] {
        if (bottomDock.getMidiRemoteHost().isDetached())
            return;
        focusRegions_.addRegion({"midiRemote", &bottomDock.getMidiRemotePanel(),
                                 [this] { return isViewOnScreen(Tab::MidiRemote); },
                                 [this] { showBottomDockTab(Tab::MidiRemote); }});
    };
    const auto addView = [&](Tab view) {
        switch (view) {
        case Tab::Canvas:
            return addCanvas();
        case Tab::Timeline:
            return addTimeline();
        case Tab::Mixer:
            return addMixer();
        case Tab::MidiRemote:
            return addMidiRemote();
        }
    };

    const Tab mainView = bottomDock.getMainView();
    addView(mainView);

    // Down and Escape leave the two toolbars for what lies under them, as they leave the panels' top bars. A MIDI
    // Learn waiting for Escape keeps it: false lets the key bubble on to keyPressed.
    const auto leaveTo = [this](const juce::String& regionId) {
        if (midiLearnController_.isArmed() || midiLearnController_.isPickingTarget())
            return false;
        return focusRegions_.focusRegionById(regionId) || focusRegions_.focusRegionById("canvas");
    };
    toolbar.onLeave = [leaveTo, mainView] {
        return leaveTo(mainView == Tab::Timeline     ? "timeline"
                       : mainView == Tab::Mixer      ? "mixer"
                       : mainView == Tab::MidiRemote ? "midiRemote"
                                                     : "canvas");
    };
    canvasToolbar_.onLeave = [this, leaveTo] {
        if (leaveTo("canvas"))
            return true;
        if (canvasWindow_ == nullptr || !canvasWindow_->isDetached())
            return false;
        graphEditor.grabKeyboardFocus(); // the canvas window holds its own regions
        return true;
    };
    // The tab strip is one stop of its own, ahead of the views it selects. Open whenever the dock is showing with at
    // least one docked tab, and the dock component is really shown (a hidden dock has no strip to draw a ring on); no
    // direct-focus shortcut targets it.
    focusRegions_.addRegion(
        {"dockTabs", &bottomDock.getTabStripFocus(),
         [this] { return isBottomDockVisible && bottomDock.isVisible() && bottomDock.hasAnyVisibleTab(); }, nullptr});
    for (const Tab view : {Tab::Canvas, Tab::Timeline, Tab::Mixer, Tab::MidiRemote})
        if (view != mainView)
            addView(view);

    focusRegions_.addRegion({"aiPanel", &aiChatComponent, [this] { return isAiPanelVisible; },
                             [this] {
                                 if (!isAiPanelVisible && toggleAiPanelButton.onClick)
                                     toggleAiPanelButton.onClick();
                             }});
    // Left of the AI panel on screen, after it in the cycle so the AI panel keeps its place. Opens through its own
    // show command (Opt+Cmd+Z), as the AI panel does.
    if (auto* history = MainComponentUndoHistory::panelOf(*this))
        focusRegions_.addRegion({"undoHistory", history, [history] { return history->wantsOpen(); },
                                 [this, history] {
                                     if (!history->wantsOpen())
                                         MainComponentUndoHistory::toggle(*this);
                                 }});
    // No `open` callback: no direct-focus shortcut targets the Mod Matrix, and Tab-cycling never opens a region. Open
    // only while it is on screen: the panel stays toggled on when the canvas it slides over is hidden, and focus
    // cannot land on a panel that is not showing.
    focusRegions_.addRegion(
        {"modMatrix", &graphEditor.getModMatrix(),
         [this] { return graphEditor.isModMatrixVisible() && graphEditor.getModMatrix().isShowing(); }, nullptr});
    // The status bar is last, at the bottom of the window: its transport buttons and mute, always on screen.
    focusRegions_.addRegion({"statusBar", &statusBar, nullptr, nullptr});
}
