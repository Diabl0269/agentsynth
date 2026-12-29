#pragma once

#include "UI/Graph/CardBody/CardBlockFade.h"
#include "UI/Graph/CardBody/CardBodyPlan.h"
#include <memory>
#include <optional>
#include <set>

class ModuleComponent;
class ThresholdControlComponent;

namespace synth {

class CardBodyHost;
namespace cardbody {
struct BodyGeometry;
}

class CardBodyHost;
class CardMoreButton;
class ModuleCardLayoutStore;
class PolarityMarks;
class SwapMotion;

/**
 * Owns the parameter widgets, captions, attachments and views of a built-in module's card body: it
 * builds one widget per plan item (in parameter declaration order, so child and Tab order are the
 * generic card's), keeps every binding (attachment, MIDI Learn, modulation-amount gesture, knob-bound
 * jack) the card always had, and lays the body out with one measure-or-apply function. Widgets are
 * children of the card itself. docs/layout/module-card-layout.md#rendering.
 */
class CardBody
    : private juce::AudioProcessorParameter::Listener
    , private juce::AsyncUpdater {
public:
    /** `card` owns this and outlives it; `layout` nullopt = the automatic layout; `dimRules` are the
     *  type's code dim rules (applied only with a layout). */
    CardBody(ModuleComponent& card, juce::AudioProcessor& module, const std::optional<CardLayout>& layout,
             const std::vector<CardDimRule>& dimRules = {});
    /** The same on another host, which the body owns. */
    CardBody(std::unique_ptr<CardBodyHost> host, juce::AudioProcessor& module, const std::optional<CardLayout>& layout,
             const std::vector<CardDimRule>& dimRules = {});
    /** A macro's face: `face`'s param items each name a member node `resolve` maps to the processor and parameter that
     *  item binds. No views, More row or section conditions; each item's conditions read its own processor. `bandKnobs`
     *  of its Macros knobs stand between the port names (layoutBand). */
    CardBody(std::unique_ptr<CardBodyHost> host, const CardLayout& face, const FaceParamResolver& resolve,
             int bandKnobs = 0);
    /** The body for `module`'s card, its layout resolved for node `nodeId` against `store` (may be
     *  null); null when the card builds its own widgets (cardBodyBuildsWidgetsFor). Message thread only. */
    static std::unique_ptr<CardBody> createFor(ModuleComponent& card, juce::AudioProcessor& module,
                                               const juce::AudioProcessorGraph& graph,
                                               juce::AudioProcessorGraph::NodeID nodeId,
                                               ModuleCardLayoutStore* store = nullptr);
    ~CardBody() override;

    // ---- Building (the card's constructor, in this order) --------------------------------------
    /** Builds the view items; call where the card has always built its Threshold control. */
    void createViews();
    /** Builds every parameter widget and binds it; call from the card's createControls(). */
    void createParameterWidgets();

    // ---- Layout ----------------------------------------------------------------------------------
    /** Lays the sections out from `y`; returns the y below them. */
    int layout(int y, const cardbody::BodyGeometry& g, bool apply) const;
    /** While the card is drawn `dx` px from the width it is laid out at, draws what stands on the right edge (the Out
     *  lane, the mode row's right end) `dx` from its laid-out place; 0 puts it back (CardBodyRide.cpp). */
    void rideRightEdge(int dx) const;
    /** Lays out the More row (a no-op without hidden parameters); returns the y below it. */
    int layoutMoreRow(int y, const cardbody::BodyGeometry& g, bool apply) const;
    /** True when the layout has a footer section. */
    bool hasFooter() const { return plan_.hasFooter(); }
    /** Lays out the footer row: its items, then `chromeToggles` (null entries skipped) as pills. */
    int layoutFooter(int y, const cardbody::BodyGeometry& g, bool apply,
                     const std::vector<juce::ToggleButton*>& chromeToggles) const;
    /** The same for a folded macro's face, whose one button is `poly` (null without one): synth::layoutFaceFooter. */
    int layoutFaceFooter(int y, const cardbody::BodyGeometry& g, bool apply, juce::ToggleButton* poly) const;

    /** The knobs a face shows between its port names: the height they take (0 with none), and placing them. */
    int bandHeight() const;
    void layoutBand(juce::Rectangle<int> area, const cardbody::BodyGeometry& g) const;

    /** True when the layout has a mode row (a lane grid's top row). */
    bool hasModeRow() const { return plan_.hasModeRow(); }

    // ---- Conditions ------------------------------------------------------------------------------
    /** True for a swap-group member out of view only because a sibling is shown in its cell. */
    bool isSwappedOut(const juce::Component& widget) const;
    /** True for a More-row control that is still fading out after the row was folded: it no longer takes a cable. */
    bool isFoldingAway(const juce::Component& widget) const;
    /** Re-reads every condition now; on a change, re-lays out the card (and makes room if it grew). */
    void refreshConditions();
    /** The Macros card: puts each knob's own name on its caption and screen-reader title (a rename, an undo, a load).
     */
    void refreshMacroNames();
    /** The Macros card, each poll: refreshes names when the module's revisions moved. True if it did. */
    bool pollMacros();
    /** The bipolar marks of the outputs whose polarity is a switch (Macros, LFO); null for any other card. */
    const PolarityMarks* polarityMarks() const noexcept { return marksOf(module_); }
    PolarityMarks* polarityMarksForTest() noexcept { return marksOf(module_); }
    /** Test seam: advances every running mark fade (no VBlank is guaranteed in a test), a face's members included. */
    void stepPolarityMarksForTest(double ms);
    /** Stops the marks listening to their modules before a face drops; a module `alive` rejects is not touched. */
    void releasePolarityMarks(const std::function<bool(const juce::AudioProcessor*)>& alive);
    /** Adds the dimmed hint to dimmed controls' tooltip and description; call once the card has named
     *  its controls (their tooltips are set after the body is built). */
    void applyDimHints();
    /** Runs a condition re-read a parameter change queued, if any, now. Message thread only. */
    void flushPendingConditionUpdate() { handleUpdateNowIfNeeded(); }
    /** Runs after a re-read changed what the card shows, and again once a swap's motion has landed (the
     *  on-card layout editor re-reads its outlines). */
    std::function<void()> onConditionsApplied;

    // ---- Swap motion (CardBodySwapMotion.cpp) ------------------------------------------------------
    /** A swap of controls in place (a Sync flip) shrinks the leaving ones, THEN grows the arriving ones; the
     *  card keeps its size and Reduce Motion swaps at once. Runs only while the card is showing. */
    bool isSwapMotionRunning() const;
    /** Lands a running swap motion at once. */
    void finishSwapMotion();
    /** True while `component` is an arriving control the swap motion keeps hidden. */
    bool isHeldBySwap(const juce::Component& component) const;
    /** Test seams: run the motion as if the card were showing, step it to `elapsedMs` into it, and read where
     *  the shrinking pictures are now (card pixels). */
    void setForceAnimateForTest(bool force) noexcept { forceAnimateForTest_ = force; }
    /** Every card's swap runs as if it were showing, also one an undo or redo rebuilds (a test steps it by hand). */
    static void setAnimateSwapOffScreenForTest(bool animate) noexcept;
    void stepSwapMotionForTest(double elapsedMs);
    std::vector<juce::Rectangle<float>> swapGhostRectsForTest() const;

    // ---- Fades (CardBodyFades.cpp) -----------------------------------------------------------------
    /** A view that opens or closes, the More row that unfolds, and a conditional section that appears or goes fade in
     *  and out with the shared FadeVisibility while the card's height follows (CardBlockFade); off screen, or with
     *  Animations Off, they land at once. */
    bool isFadeRunning() const;
    /** Test seams: the more row's and a section's fade (null without one). */
    const CardBlockFade& moreFadeForTest() const noexcept { return moreFade_; }
    const CardBlockFade& sectionFadeForTest(int section) const { return sectionFades_[(size_t)section]; }
    const CardBlockFade& viewFadeForTest(CardView view) const;

    // ---- Lookup ----------------------------------------------------------------------------------
    /** The widget bound to `paramId`, or null. */
    juce::Component* findWidget(const juce::String& paramId) const;
    /** A face's widget bound to `paramId` of the member `faceNode` (the layout's node string), or null. */
    juce::Component* findWidget(const juce::String& paramId, const juce::String& faceNode) const;
    /** The two parameters an XY pad `widget` of this body drives (horizontal, vertical); nothing for any other widget.
     */
    std::optional<std::pair<juce::RangedAudioParameter*, juce::RangedAudioParameter*>>
    xyPadParams(const juce::Component& widget) const;
    /** The view `view` placed in this body, or null. */
    juce::Component* findView(CardView view) const;
    /** Opens or closes a placed view: a closed view takes no height (the card re-measures). */
    void setViewOpen(CardView view, bool open);
    bool isViewOpen(CardView view) const;
    /** The Threshold view, or null. */
    ThresholdControlComponent* getThresholdView() const;
    const CardBodyPlan& getPlan() const { return plan_; }
    /** Draws a waveform choice's glyphs in `lnf`'s theme, keeping what is picked; any other combo is left alone. */
    static void retintWaveformItems(juce::ComboBox& combo, juce::LookAndFeel& lnf);
    /** Trades each section's item order for `items`, to read where a layout would put them; trade back before it draws.
     */
    void swapSectionItems(std::vector<std::vector<int>>& items) {
        for (size_t i = 0; i < items.size() && i < plan_.sections.size(); ++i)
            plan_.sections[i].items.swap(items[i]);
    }
    /** The layout this body draws as explicit items: the resolved layout, or the automatic one
     *  written out (the same card when built from it). */
    CardLayout explicitLayout() const;
    /** The width step the resolved layout stores (docs/layout/card-width-steps.md), or none = the content's width. */
    std::optional<double> widthStep() const { return layout_.has_value() ? layout_->widthStep : std::nullopt; }
    /** The layout the app ships for this module's type, or none: where a control the card's own layout never
     *  placed belongs. */
    std::optional<CardLayout> codeDefaultLayout() const;
    /** False for the bespoke cards, which always build from the automatic plan. */
    bool drawsFromLayout() const;
    /** The node's "cardLayout" JSON this body was built from; empty for none. */
    const juce::String& builtFromOverride() const noexcept { return builtFromOverride_; }
    /** True when `node`'s override or its type's stored default changed since this body was built. */
    bool isStaleFor(const juce::AudioProcessorGraph::Node& node) const;

    // ---- The lane grid (CardBodyLanes.cpp) ----------------------------------------------------------------------
    /** Where the last layout put `component` (a body widget, or a child of one) in the lane grid: its lane, column and
     *  place in the column, and the grid's top-left in card pixels; nothing for a component outside the grid. */
    std::optional<CardBodyItem::LaneSpot> laneSpotOf(const juce::Component* component) const;

    // ---- Tabs (CardBodyTabs.cpp) -------------------------------------------------------------------
    /** The tab group's strip, or null; `group` indexes getPlan().tabGroups. */
    juce::Component* getTabStrip(int group) const;
    int getSelectedTab(int group) const;
    /** Shows tab `tab` of `group` and re-lays the card out (its size never changes). Out-of-range
     *  indices and the tab already shown are ignored. */
    void selectTab(int group, int tab);
    /** Shows the tab `widget` sits on; nothing for a widget on no tab. */
    void showTabOf(const juce::Component& widget);
    /** Runs after a tab switch has re-laid the card out (the on-card layout editor re-reads its outlines). */
    std::function<void()> onTabSelected;
    /** True for a widget in a tab section, selected or not: a CV jack of its own stays in the card's gutter. */
    bool isTabbed(const juce::Component& widget) const;
    /** The strip of the tab group `widget` sits in, or null when it is in none. */
    juce::Component* tabStripOf(const juce::Component& widget) const;
    /** The tab button that shows `widget`'s tab, or null for a widget in no tab. */
    juce::Component* tabButtonOf(const juce::Component& widget) const;
    /** Tells each tab strip which of its tabs a parked cable's dot stands on (`dots`: the dots' centres in the card's
     *  own coordinates; none clears them all). A title rests centred and moves aside only for a dot on its tab. */
    void setParkedTabDots(const std::vector<juce::Point<float>>& dots);

    // ---- The More row ----------------------------------------------------------------------------
    bool hasMoreRow() const { return !plan_.more.empty(); }
    /** The More row's controls that no rule has taken out now. */
    int shownMoreCount() const;
    bool isMoreUnfolded() const { return moreUnfolded_; }
    /** Shows or hides the More row's widgets and resizes the card (make room / give it back). */
    void setMoreUnfolded(bool unfolded);
    /** Undo or redo of a drop that kept the row open: the row follows the step, and the cards the step restores are
     *  already where they belong, so nothing makes room. */
    void setMoreUnfoldedByHistory(bool unfolded);
    /** The soft accent wash and hairline over the open More area (below the cards' controls); nothing when folded. */
    void paintMoreHighlight(juce::Graphics& g) const;
    /** Null without a More row. */
    juce::Button* getMoreButton() const;
    /** Unfolds the More row when a cable dragged over the card is at `cardLocal`; true if it did. Only a row this
     *  opens is the cable's to fold again; a row the person opened by hand never is. */
    bool unfoldForCableDragAt(juce::Point<int> cardLocal);
    /** True while the More row is open only because a cable drag opened it. */
    bool isMoreOpenedByCableDrag() const noexcept { return moreOpenedByDrag_; }
    /** The cable is at `inside` this card or not: leaving a cable-opened row starts a short grace, then folds it;
     *  coming back cancels the fold. */
    void cableDragMoved(bool inside);
    /** The drag ended (or was cancelled). A row it opened folds, unless `keepOpen`: then it stays and from now on
     *  behaves as one the person opened. */
    void cableDragEnded(bool keepOpen);
    /** True when a widget of the More row is at `cardLocal`. */
    bool moreRowWidgetAt(juce::Point<int> cardLocal) const;
    /** Test seams: the grace running, and its end run at once. */
    bool cableFoldGraceRunningForTest() const noexcept { return foldGrace_.isTimerRunning(); }
    void endCableFoldGraceForTest() { foldGrace_.expire(); }
    int cableFoldGraceMsForTest() const noexcept { return foldGrace_.getTimerInterval(); }

    // ---- Teardown (the card's detachFromProcessor) -------------------------------------------------
    /** Destroys the views; they time against the module. With `processorAlive` false their parameter
        bindings are given up instead of detached (the parameters are freed). */
    void releaseViews(bool processorAlive = true);
    /** Destroys the attachments, or leaks them when `processorAlive` is false. */
    void releaseBindings(bool processorAlive);

private:
    void createChoice(CardBodyItem& item, juce::AudioParameterChoice& param);
    void createKeyField(CardBodyItem& item, juce::AudioParameterChoice& param);
    void createKnob(CardBodyItem& item, juce::RangedAudioParameter& param);
    void createToggle(CardBodyItem& item, juce::AudioParameterBool& param);
    void createPitchKeyPill(CardBodyItem& item, juce::AudioParameterBool& param);
    void markPitchKnob();
    void installPolyPill(juce::ToggleButton& toggle, juce::AudioParameterBool& param,
                         juce::AudioProcessorGraph::NodeID node);
    void createFader(CardBodyItem& item, juce::RangedAudioParameter& param);
    void createSegmented(CardBodyItem& item, juce::RangedAudioParameter& param);
    void createStepper(CardBodyItem& item, juce::AudioParameterInt& param);
    void createXYPad(CardBodyItem& item, juce::RangedAudioParameter& xParam, juce::RangedAudioParameter& yParam);
    void refreshXYPad(CardBodyItem& item);
    void createButton(CardBodyItem& item, juce::RangedAudioParameter& param);
    void startPolarityMarks();
    /** The Macros card: puts the Uni / Bi chip of controller `macroIndex` on `control` (the pad's second axis with
     *  `secondAxis`). */
    void addPolarityChip(juce::Component& control, int macroIndex, juce::AudioProcessorGraph::NodeID node,
                         bool secondAxis = false);
    void refreshPolarityChips();
    void applyPolarityMarks();
    void refreshPolarityText();
    void showBipolarValues(juce::Slider& slider, const CardBodyItem& item, int macroIndex);
    juce::String macroWidgetTitle(const CardBodyItem& item) const;
    juce::Label* addCaption(CardBodyItem& item, juce::RangedAudioParameter& param, juce::Justification justification);
    void createSectionHeaders();
    void mergeRepeatedCaption(const CardBodyPlan::Section& section);
    void createTabStrips();
    void createMoreButton();
    void applyVisibility();
    bool canAnimateSwap() const;
    bool isSwapGoverned(int item) const;
    struct SwapSnapshot {
        struct Part {
            int item;
            juce::Rectangle<int> rect;
            // The widget and its caption are pictured apart: the box around both can hold a neighbour (Sync).
            juce::Image image, captionImage;
            juce::Rectangle<int> widgetRect, captionRect;
            // A length knob's cell: its number and picker alone, and where the dial is drawn.
            juce::Image readoutImage;
            juce::Rectangle<int> readoutRect;
            double drawn = 0.0;
        };
        std::vector<Part> shown;
        // The body's width and ride at the snapshot: what rides the right edge has not moved if only those changed.
        int width = 0, ride = 0;
    };
    /** Whether a swap-governed control left its cell, a ride along the card's right edge not counted. */
    bool movedSince(const SwapSnapshot& snapshot, const SwapSnapshot::Part& part) const;
    /** Whether an arriving control stands where the Out lane still is as the card starts to widen. */
    bool underRidingLane(const SwapSnapshot& snapshot, juce::Rectangle<int> cell) const;
    SwapSnapshot snapshotForSwap() const;
    void pictureLeavingControls(SwapSnapshot& snapshot) const;
    /** `containerMs` > 0: the card glides with this change for that long, and the controls ride it. */
    void startSwapMotion(SwapSnapshot& snapshot, double containerMs = 0.0);
    /** The knob taking over `part`'s cell when a flip swaps a knob for the length knob (or back), else -1. */
    int knobTakingOver(const SwapSnapshot::Part& part) const;

    void styleFooterItems();
    void startWatchingConditions();
    void stopWatchingConditions(bool processorAlive);
    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;
    void handleAsyncUpdate() override;
    int layoutItems(const std::vector<int>& indices, int columns, int y, const cardbody::BodyGeometry& g,
                    bool apply) const;
    // CardBodyFades.cpp
    void attachViewFade(int item);
    void attachMoreAndSectionFades();
    void attachMoreFade();
    int moreFadeCount_ = 0; ///< how many controls moreFade_ was attached over
    void relayoutForFade();
    void settleAfterFade();
    void refreshReveals() const;
    bool fadeOwnsMore() const;
    bool fadeOwnsSection(int section) const;
    bool isFadeableSection(int section) const;
    std::vector<juce::Component*> sectionTargets(int section) const;
    /** Starts the fades of the conditional sections `shown` flipped (and holds the ones going away); false when
     *  none could fade, which leaves them to applyVisibility. */
    bool beginSectionFades(const std::vector<bool>& wasVisible);

    class ModuleCardBodyHost;
    /** The item's own node, else the host's. */
    juce::AudioProcessorGraph::NodeID nodeOf(const CardBodyItem& item) const;

    std::unique_ptr<CardBodyHost> host_;     ///< First, so it outlives everything built on it.
    juce::AudioProcessor* module_ = nullptr; ///< The module a single-module body shows; null for a face.
    CardBodyPlan plan_;
    int macroNamesSeen_ = 0; ///< The Macros card: the names revision its captions were set from.
    std::optional<CardLayout> layout_;
    juce::String builtFromOverride_;
    juce::WeakReference<ModuleCardLayoutStore> store_;
    int builtFromRevision_ = 0;
    bool moreUnfolded_ = false;
    mutable int rideDx_ = 0;       ///< How far rideRightEdge has moved its parts; a layout pass puts them home.
    mutable int laidOutWidth_ = 0; ///< The card width of the last applied layout pass.
    /** Controls faded because the riding lane still covers their cell, each with the alpha to give back. */
    mutable std::vector<std::pair<juce::Component::SafePointer<juce::Component>, float>> covered_;
    void uncoverRidden() const;
    /** Fades whatever the riding Out lane still stands on, so a new column never shows through it. */
    void coverUnderLane() const;
    bool moreOpenedByDrag_ = false;    ///< Set while a cable drag, not the person, holds the row open.
    bool peekHoldsNeighbours_ = false; ///< A cable opened the row: it grows over its neighbours without making room.
    /** The pause between a cable leaving the card and the row folding, so crossing the edge does not flicker. */
    struct FoldGrace : juce::Timer {
        std::function<void()> onExpire;
        void expire() {
            stopTimer();
            if (onExpire)
                onExpire();
        }
        void timerCallback() override { expire(); }
    } foldGrace_;
    bool dimHintsReady_ = false;
    bool forceAnimateForTest_ = false;
    std::unique_ptr<SwapMotion> swap_;
    std::vector<juce::RangedAudioParameter*> watched_; ///< Parameters this body listens to; empty once released.

    // Widgets before attachments: members unwind in reverse, so an attachment never outlives its widget.
    juce::OwnedArray<juce::Component> widgets_;
    juce::OwnedArray<juce::Component> views_;
    std::unique_ptr<CardMoreButton> moreButton_;
    // After the widgets: a fade holds a VBlank updater on one of them, so it goes first.
    std::vector<CardBlockFade> viewFades_;    ///< By item index; attached for the views.
    std::vector<CardBlockFade> sectionFades_; ///< By section index; attached for the fadeable conditional ones.
    CardBlockFade moreFade_;
    std::set<int> startingSections_; ///< Sections whose fade starts in this re-read (applyVisibility leaves them).
    bool startingMore_ = false;
    /** setMoreUnfolded for a cable (`peek`) or the person; see CardBodyMoreRow.cpp. */
    void applyMoreUnfolded(bool unfolded, bool peek);
    /** The row's height has settled: make room, or only re-anchor cables while a cable's peek holds the neighbours. */
    void finishMoreResize();
    bool settlingFootprint_ = false; ///< Measuring at the final footprint (CardBlockFade::setShown).
    juce::OwnedArray<juce::SliderParameterAttachment> sliderAttachments_;
    juce::OwnedArray<juce::ComboBoxParameterAttachment> comboAttachments_;
    juce::OwnedArray<juce::ButtonParameterAttachment> buttonAttachments_;
    juce::OwnedArray<juce::ParameterAttachment> paramAttachments_;      ///< Segmented switches and steppers.
    std::shared_ptr<bool> widgetsAlive_ = std::make_shared<bool>(true); ///< False once the widgets go.
    PolarityMarks* marksOf(const juce::AudioProcessor* module) const noexcept;
    struct ModuleMarks {
        const juce::AudioProcessor* module = nullptr;
        std::unique_ptr<PolarityMarks> marks;
    };
    std::vector<ModuleMarks> polarity_; ///< Last, so it goes first: its fade pushes to the widgets above.

    JUCE_DECLARE_NON_COPYABLE(CardBody)
};

} // namespace synth
