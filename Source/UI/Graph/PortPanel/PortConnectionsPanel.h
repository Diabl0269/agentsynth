#pragma once

// The panel a plain click on a jack opens: the cables on that jack, one row each (PortConnectionRow), an "Add
// destination | Pick on canvas" split button under them, and the title that counts them, with an icon-only
// "Disconnect all" button at the right of the title row (over the remove column) while there are two or more. It is the
// content of a ModDotPanelFrame window, built from the mod dot panel's parts (palette, rows, remove glyph, motion).
// Edits go straight to the graph through GraphEditor (one undo step each); the list follows the graph while open. A
// removed row shrinks toward its centre and the rows below close the gap; an undo makes room, grows the row back and
// fades an outline around it (ExitEnterRowSlots.h); the panel's height follows frame by frame. Removing the last
// connection keeps the panel open showing "No connections yet".
//
// "Add destination" swaps the list for the search page (PortTargetSearchPage) in the SAME panel: the two pages
// cross-fade while the height settles to the new page's (160 ms ease-out going in, 110 ms ease-in coming back; under
// Reduce Motion an 80 ms fade with the height changing at once). A pick connects, goes back to the list and the new
// row grows in. "Pick on canvas" (ModDotCanvasPicker's jack mode) connects to the jack or knob clicked on the canvas.
// Esc steps back: stop picking, clear the search, return to the list, then close.
// On a macro's port (a collapsed card's dot, or an expanded macro's boundary port node) a "Delete port" link sits under
// the other buttons: MacroGroupController::deleteMacroPortManually (one undo step, cables retract), then the panel
// closes.
// docs/layout/cables.md#port-connections-panel.

#include "PortConnectionList.h"
#include "PortConnectionRow.h"
#include "PortPanelController.h"
#include "PortTargetSearchPage.h"
#include "UI/Graph/ModDot/ModDotAddSourceParts.h"
#include "UI/Graph/ModDot/ModDotCanvasPicker.h"
#include "UI/Graph/ModDot/ModDotPage.h"
#include "UI/Layout/ExitEnterRowSlots.h"
#include "UI/Layout/SplitButton.h"
#include <memory>
#include <vector>

namespace synth::ui {

class PortAllCablesRow;

class PortConnectionsPanel final
    : public ModDotPage
    , private juce::Timer {
public:
    // Wider than the knob's panel: its modulation rows are one line and the fader keeps its width
    // (ModDotSourceRow::kMinBar) beside the 90 px name, the percent, curve, timeline and remove buttons, with the
    // scroll bar's 10 px in or out.
    static constexpr int kWidth = 336;
    static constexpr int kTitleHeight = 30;
    static constexpr int kBottomPad = 6;
    static constexpr int kScrollBar = 10;
    static constexpr int kSplitRowHeight = 32;  // the Add destination | Pick on canvas row
    static constexpr int kDeleteRowHeight = 32; // the "Delete port" row, only on a macro's port
    static constexpr double kPageInMs = 160.0;  // list -> search page
    static constexpr double kPageOutMs = 110.0;
    static constexpr double kPageReducedMs = 80.0; // Reduce Motion: a plain fade

    PortConnectionsPanel(GraphEditor& editor, PortPanelController& controller, PortRef port);
    ~PortConnectionsPanel() override;

    const PortRef& port() const noexcept { return port_; }
    int preferredHeight() const override;
    void focusEntry() override;

    /** Re-reads the jack's cables: new ones grow in, gone ones shrink out. Dismisses the panel when the node is gone.
     */
    void sync();
    /** The tallest the panel may be (the room on screen); the rows scroll inside what is left. 0 = no limit. */
    void setMaxHeight(int height);
    /** The controller is going away: close without telling it. */
    void orphan() { controller_ = nullptr; }
    /** Closes the window the panel sits in (with `onDismiss` set, tells the owner to). */
    void dismiss();
    std::function<void()> onDismiss;

    // ---- Add destination ----
    /** Swaps to the search page (focus in its field) or back to the list, cross-fading and settling the height. */
    void setSearchOpen(bool open);
    bool isSearchOpen() const noexcept { return searchOpen_; }
    /** "Pick on canvas": the next press on a jack, knob or module the jack can connect to connects it; Esc stops. */
    void startPick();
    void stopPick();
    void togglePick();
    bool isPicking() const noexcept { return picker_ != nullptr; }

    // Test seams and inspection.
    PortTargetSearchPage& searchPage() noexcept { return *searchPage_; }
    ModDotCanvasPicker* canvasPicker() noexcept { return picker_.get(); }
    SplitButton& splitButton() noexcept { return split_; }
    juce::Button& addConnectionButton() noexcept { return split_.leftHalf(); }
    /** 0 = the list is showing, 1 = the search page; between them the two are cross-fading. */
    float searchAmount() const noexcept { return searchAmount_; }
    /** The height the panel settles at with the search page open or closed. */
    int settledHeight(bool searchOpen) const;
    /** Puts the page swap at eased progress `t` (what each frame does). */
    void applyPageTweenAt(float t);
    bool isPageAnimating() const noexcept { return pageAnim_.isRunning(); }
    /** Re-reads the targets now (the tick does it a few times a second). */
    void refreshTargets();
    int rowCount() const; // rows not shrinking out
    PortConnectionRow* rowAt(int index) const;
    PortConnectionRow* rowFor(const GraphEditor::CableId& id) const;
    juce::String titleText() const;
    /** The "All cables" row of a Macros output (the knob's own curve); null on every other jack. */
    PortAllCablesRow* allCablesRow() const noexcept { return allCables_.get(); }
    juce::Button& disconnectAllButton() noexcept { return disconnectAll_; }
    bool isDisconnectAllShown() const noexcept { return disconnectFade_.to > 0.0f; }
    /** "Delete port": shown when the jack is a macro's port (collapsed card or expanded boundary node). */
    juce::Button& deletePortButton() noexcept { return deletePort_; }
    bool isDeletePortShown() const noexcept { return isMacroPort_; }
    bool isAnimating() const noexcept { return anim_.isRunning(); }
    /** Test seam: animate even though the panel is not showing. */
    void setForceAnimateForTest(bool on) noexcept { forceAnimate_ = on; }
    /** Test seam: puts a removal or restore motion at `elapsedMs` after it began (what each frame does). */
    void applyTimelineAtMs(double elapsedMs);
    const ExitEnterTimeline& timeline() const noexcept { return timeline_; }
    int slotHeightFor(const GraphEditor::CableId& id) const;
    float outlineAlphaFor(const GraphEditor::CableId& id) const;
    /** The row for `id` including one shrinking away (rowFor skips it); null when there is none. */
    PortConnectionRow* animatingRowFor(const GraphEditor::CableId& id) const;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void parentHierarchyChanged() override;
    void visibilityChanged() override;

private:
    struct Entry : ExitEnterSlot {
        std::unique_ptr<PortConnectionRow> row;
    };
    // The "Disconnect all" icon's opacity: it fades in and out as the count crosses two, on the row motion's gap phase.
    struct Fade {
        float from = 0.0f;
        float to = 0.0f;
        float current = 0.0f;
    };
    class RowsHolder;

    void connectTarget(const PortTarget& target);
    ModDotCanvasPicker::Verdict judgePick(const ModDotCanvasPicker::Hit& hit) const;
    ModDotCanvasPicker::Verdict judgeModule(juce::AudioProcessorGraph::NodeID node) const;
    const PortTarget* targetAt(const ModDotCanvasPicker::Hit& hit) const;
    void pickHit(const ModDotCanvasPicker::Hit& hit, juce::Point<int> screenPoint);
    void pickModule(juce::AudioProcessorGraph::NodeID node, juce::Point<int> screenPoint);
    void selectRow(const GraphEditor::CableId& id);
    void applyPages();
    void wireRow(PortConnectionRow& row);
    void removeConnection(PortConnectionRow& row);
    void disconnectEverything();
    void deleteThePort();
    bool followsSameConnections(const std::vector<PortConnection>& list) const;
    void animateLayout();
    void startRemovalMotion();
    void landMotion();
    void layoutRows();
    void arrange();
    void finishLeaving();
    void navigate(juce::Component* from, int step);
    void scrollRowIntoView(const PortConnectionRow& row);
    void timerCallback() override;
    bool focusIsInside() const;
    void ensureFocusInside();

    GraphEditor& editor_;
    juce::WeakReference<PortPanelController> controller_; // null once the controller is gone
    PortRef port_;
    juce::String ownTitle_;
    std::vector<Entry> entries_;
    std::unique_ptr<RowsHolder> holder_;
    juce::Component listLayer_; // the list page: title area, rows and split button, faded as one
    juce::Viewport viewport_;
    SplitButton split_;
    ModDotLinkButton disconnectAll_;
    ModDotLinkButton deletePort_;
    bool isMacroPort_ = false;
    std::unique_ptr<PortAllCablesRow> allCables_; // a Macros output only: first row, under the title
    int allCablesHeight() const;
    void addAllCablesRowIfMacroOutput();
    juce::String macroId_, portNodeUuid_; // the macro and port node "Delete port" removes
    std::unique_ptr<PortTargetSearchPage> searchPage_;
    std::unique_ptr<ModDotCanvasPicker> picker_;
    std::unique_ptr<ModDotCanvasPicker> retiredPicker_; // parked: stopPick can run inside the layer's own handler
    std::vector<PortTargetModule> pickTargets_;
    bool selectNewRow_ = false; // the next row that appears was asked for here: it comes in selected
    Fade disconnectFade_;
    int maxHeight_ = 0;
    int rowsTotal_ = 0;
    int desiredHeight_ = kTitleHeight + kSplitRowHeight + kBottomPad; // the list page's own height
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver anim_;
    juce::VBlankAnimatorUpdater pageUpdater_;
    AnimationDriver pageAnim_;
    bool searchOpen_ = false;
    float searchAmount_ = 0.0f;
    float pageFrom_ = 0.0f;
    float pageTo_ = 0.0f;
    bool heightFollowsFade_ = true; // false under Reduce Motion: the height is the new page's from the first frame
    juce::uint32 lastRefreshMs_ = 0;
    ExitEnterTimeline timeline_;
    bool motionActive_ = false;
    bool forceAnimate_ = false;
    bool reducedMotion_ = false;
    int focusTries_ = 0;
};

} // namespace synth::ui
