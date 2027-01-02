// AllEqsHost.h -- decides which EQ the one "All EQs" window edits, for as long as the canvas lives
// (docs/layout/visualizers.md#the-all-eqs-window). Every way to open an EQ comes here.
#pragma once

#include "AppUndoManager.h"
#include "EqBodyState.h"
#include "EqTrackListHost.h"
#include "UI/ModuleViews/EQScan/EqScanView.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

class CanvasCardKeyboard;
class EQWindow;
class GraphEditor;

namespace synth::ui {

class AllEqsWindow;
class EqClashPlacesMenu;
class EqClashPlacesPopover;
class EqClashScan;
class EqCompareSource;

/** The strips compared with the edited EQ, in the order they were ticked. */
using EqTicks = std::vector<juce::String>;

/** Message thread only. The window is not modal, so anything can happen to the project behind it. The edited EQ is
 *  remembered by its node uuid: an edit that rebuilds the graph puts the same EQ back, and only an EQ that is really
 *  gone moves the window to another, or empties it when there is none. */
class AllEqsHost
    : private juce::AsyncUpdater
    , private juce::ChangeListener
    , private EqTrackListHost {
public:
    AllEqsHost(GraphEditor& editor, CanvasCardKeyboard& keys, AppUndoManager* undo);
    ~AllEqsHost() override;

    /** What only the app has: the window that stays below this one (and gets its shortcuts while the canvas has a
     *  window of its own), and where the window's place is kept. Both must outlive the window: call close() first. */
    void setApp(juce::Component* mainWindow, juce::ApplicationProperties* settings);

    /** Opens the window on this EQ, or switches the open one to it. The switch happens a message later, since the
     *  caller may be a control of the body it replaces; the last call wins. `ticks` replaces the compared strips;
     *  without it an open window keeps its own. An uuid that is no EQ does nothing. */
    void showEq(const juce::String& eqUuid, std::optional<EqTicks> ticks = {});

    /** Opens the window, or switches the open one, to the first EQ of the channel `stripUuid`; a channel with none (or
     *  an empty uuid) gives the first EQ of the list, and a project with none opens the window empty. `opener` is the
     *  control the window grows from. */
    void showForChannel(const juce::String& stripUuid, juce::Component* opener = nullptr);

    /** Edits the EQ `delta` rows down the list, stopping at both ends; false when there is no window. */
    bool stepEq(int delta);

    /** Deletes the window now, with no fade. Before a project load, a graph replacement and a shutdown. */
    void close();
    void cancelScan();

    /** Before nodes are taken out of the graph. The body keeps its own hold on the module until graphSettled(). */
    void beforeNodesRemoved(const std::vector<juce::AudioProcessorGraph::NodeID>& nodes);
    /** The same when it is not known which nodes go. */
    void beforeAnyNodeRemoved();
    /** The graph is whole again. The same module: nothing changes. The same EQ with a new module: a new body in the
     *  same state. No such EQ: the next one down the list, or none. */
    void graphSettled();

    /** Re-skins an open window after a theme change, which only reaches the main one. */
    void refreshTheme();

    const EqTicks& getTicks() const noexcept { return *ticks_; }
    /** The edited EQ's node uuid; empty while the window is closed or has no EQ to show. */
    juce::String getEditedEq() const;

    /** The open window; null when there is none or it is fading out. */
    AllEqsWindow* getWindow() const;
    EQWindow* getBody() const;

    /** Tests: false makes windows with no native peer, which open on a headless runner. */
    static void setCreatesNativeWindowsForTest(bool native);
    /** What a scan last had a screen reader say; asking forgets it. */
    static juce::String takeLastAnnouncementForTest();
    /** The popover with a track's clash places; null when there is none. */
    EqClashPlacesPopover* getPlacesForTest() const;

private:
    using Node = juce::AudioProcessorGraph::Node;

    void handleAsyncUpdate() override;
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;

    // ---- AllEqsHostList.cpp ----
    EqDirectory directory() override;
    Node::Ptr eqNode(const juce::String& eq) override;
    juce::String editedEq() override;
    void editEq(const juce::String& eq) override;
    void addEq(const juce::String& strip) override;
    void toggleEq(const juce::String& eq) override;
    void refreshList();
    void carryTicksAcross(const juce::String& from, const juce::String& to);

    // ---- AllEqsHostScan.cpp ----
    void followScan();
    void pressScan();
    void showPlaces(const juce::String& strip);
    std::unique_ptr<EqClashPlacesMenu> makePlacesMenu();
    void closePlaces();
    void followPlaces(const EqScanListLook& scan);
    EqScanListLook scanLook(const EqClashScan& scan);

    Node* findEq(const juce::String& uuid) const;
    Node* neighbourOf(const juce::String& uuid);
    std::unique_ptr<EQWindow> makeBody(Node& node);
    void open(Node* node, juce::Component* opener);
    void replaceBody(Node* node, const EqBodyState& state);
    void followProject(bool follow);
    void linkToCard(EQWindow& body, const Node& node) const;
    bool relayKey(const juce::KeyPress& key);
    bool stepKey(const juce::KeyPress& key); // AllEqsHostStep.cpp
    void gesture(bool begins);

    GraphEditor& editor_;
    CanvasCardKeyboard& keys_;
    AppUndoManager* const undo_;
    juce::Component::SafePointer<juce::Component> mainWindow_;
    juce::ApplicationProperties* settings_ = nullptr;
    juce::Component::SafePointer<AllEqsWindow> window_; // it deletes itself when it closes
    juce::String pending_;
    bool userSwitch_ = false; // pending_ was picked in this window, so the ticks follow it (carryTicksAcross)
    juce::String lastEdited_; // an undo that brings it back into an empty window shows it again
    juce::WeakReference<EqCompareSource> project_;                 // the one listened to
    EqClashScan* scan_ = nullptr;                                  // the one listened to; the canvas keeps it
    bool scanning_ = false, scanStale_ = false;                    // as last seen; a running scan does not tell
    bool scanStopped_ = false;                                     // by a press on the button: no result to announce
    juce::String scanRefusal_;                                     // what the last press was told, while it holds
    std::unique_ptr<EqClashPlacesMenu> places_;                    // where a track clashes
    juce::String placesEq_;                                        // with which EQ
    std::shared_ptr<EqTicks> ticks_ = std::make_shared<EqTicks>(); // the list popover can outlive a body by its fade
    AppUndoManager::Gesture gesture_;

    JUCE_DECLARE_WEAK_REFERENCEABLE(AllEqsHost)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AllEqsHost)
};

} // namespace synth::ui
