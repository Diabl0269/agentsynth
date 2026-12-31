#pragma once

#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Layout/NoteLengthMenu/NoteLengthBox.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/LaneValueReadout.h"
#include "UI/Timeline/AutomationLanes/LaneHeaderParts/LaneControlStrip.h"
#include "UI/Timeline/AutomationLanes/LaneHeaderParts/LaneMarkerIcon.h"
#include "UI/Timeline/AutomationLanes/LaneHeaderParts/LaneNameButton.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorInfo.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorShapeIcon.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

namespace synth {
class SwapMotion;
struct ModulationName;
} // namespace synth

namespace synth::ui {

class SelectedValueEntry;
class NameFade;

struct TrackHeaderHost;
class ModulatorRateLine;
class ModulatorRowStateProbe;
class ModulatorShapeBox;
class FormulaPopover;

/** The small sign on a modulator row whose source lives outside the lane's macro; its tooltip says where. */
class ModulatorOutsideMark
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kSize = 12;
    ModulatorOutsideMark();
    void paint(juce::Graphics& g) override;
};

// The header-column half of one modulator row under an automation lane (a mod lane). Its top line: a marker icon, the
// source card's title as a button that opens the Change source picker, a strip of control chips (the set every mod lane
// shows is the user's, see LaneControlStrip), the amount of a routing through an Attenuverter ("+72%", which the band
// beside it edits, ModulatorBand) and -- for an LFO -- the wave button that is its Shape menu. An LFO has a second
// line: Sync and the rate (ModulatorRateLine). Any other source is read-only and has the top line alone. The menu is on
// right-click, Shift+F10 or Return: show on canvas, remove. A click anywhere else on the row, not on a control, gives
// it keyboard focus.
//
// The height is the only thing that hides a control: both lines keep their place at every height, and the second fades
// out as the row gets too short for it. Left on the row asks for the smallest height, Right for the height it had.
//
// Holds no parameter state: every control mirrors the live processor through the host
// (refreshValues), and every edit goes back through TrackHeaderHost::setNodeParameter, the same undo
// path the canvas knobs use. Message thread only. "Remove modulator" destroys this row before the
// call returns (the owner prunes it on the graph-changed refresh).
class RestoredColourGlide;

class ModulatorRow
    : public juce::Component
    , public juce::SettableTooltipClient
    , public juce::KeyListener
    , public KeyboardContextMenuProvider {
public:
    // Two lines and the border under them, at 100% row zoom; scaled like a lane row. An LFO has its rate line between
    // them (baseHeight).
    static constexpr int kBaseHeight = 40;
    static constexpr int kSentenceHeight = 16; // "Mod -> Filter . Cutoff" and the amount
    static constexpr int baseHeight(bool isLfo) { return isLfo ? kBaseHeight + kSentenceHeight : kBaseHeight; }
    static constexpr int kTopLineHeight = 20;
    // The top line and its border: the row never goes shorter, at any zoom.
    static constexpr int kMinHeight = 22;
    static constexpr int kIndent = 16;     // the same inset as a lane header, so the marker and name line up with it
    static constexpr int kStripeWidth = 4; // px of track colour at the row's left edge, as on a lane header
    static constexpr int kShowOnCanvasMenuId = 1;
    static constexpr int kRemoveMenuId = 2;
    static constexpr int kChangeSourceMenuId = 3; // only when the host can re-point the routing

    /** `host` may be null (every control then stays inert). `parameterName` words the controls' names. `controls` may
     *  be null (the chips then show the default set and the "+" row has nowhere to float). */
    ModulatorRow(const ModulatorInfo& info, TrackHeaderHost* host, const juce::String& parameterName,
                 LaneControlSet* controls = nullptr);
    ~ModulatorRow() override;

    const ModulatorInfo& getInfo() const noexcept { return info_; }
    /** Same routing (same key()), possibly re-titled or re-coloured. */
    void setInfo(const ModulatorInfo& info, const juce::String& parameterName);
    /** Another routing took this row's slot in one change (its source or parameter changed): the row re-binds to it in
     *  place; when its source changed, its name, picture and controls swap with the in-place swap motion (on screen),
     * and a changed Attenuverter or target under the same source re-binds with nothing moving. */
    void setRouting(const ModulatorInfo& info, const juce::String& parameterName);
    /** True while a setRouting swap is still moving. */
    bool isSwapMotionRunning() const;
    /** Lets a swap run off screen, then steps it by hand (elapsed ms since it started). */
    void setForceSwapMotionForTest(bool force) noexcept { forceSwapForTest_ = force; }
    void stepSwapMotionForTest(double elapsedMs);
    /** Re-reads every control from the live processor; a control mid-drag is left alone. */
    void refreshValues();
    /** The owning track's colour (tag, stripe, amount text), drawn pushed to a readable contrast. */
    void setTrackColour(juce::Colour colour);
    /** The undo manager whose restores ease a track colour change; null (the default) lands every change at once. */
    RestoredColourGlide& colourGlide() noexcept { return *colourGlide_; }
    /** The amount to show (-1..1), or nullopt for a direct cable, which has none. */
    void setAmount(std::optional<double> amount);
    /** The amount readout as drawn ("+72%"); empty for a direct cable. */
    juce::String getAmountText() const;
    /** What this row says it is: its source, output and target. */
    synth::ModulationName getName() const;
    /** The second line as drawn at the row's width ("Mod -> Filter . Cutoff"). */
    juce::String getSentenceLineText() const;
    /** The whole second line, as it lands: what a row moved to another lane fades out on the row that replaces it. */
    juce::String getSentenceText() const;
    /** Fades from `old`, the line the row showed before a move rebuilt it, into this row's own. */
    void fadeSentenceFrom(const juce::String& old);
    juce::String shownSentenceForTest() const { return getSentenceLineText(); }
    /** The selected amount points' value: while set, the amount's place is a button onto the value box. */
    void setSelectedAmount(const std::optional<juce::String>& text);
    LaneValueReadout& getSelectedReadout() noexcept { return selectedReadout_; }
    /** The box the value slot opens over the selected points; the pool sets its `begin`. */
    SelectedValueEntry& getValueEntry() noexcept { return *valueEntry_; }

    /** The row's height once nothing is growing it in or shrinking it away, px: the second line shows as much of itself
     *  as this height gives it, so a row on its way in or out keeps its look. Without a call it is getHeight(). */
    void setFullHeight(int height);
    /** Sync and the rate, below the top line; hidden for a source that is not an LFO. */
    ModulatorRateLine& getRateLine() noexcept { return *rateLine_; }
    /** True when a click at `point` (this row's coordinates) belongs to one of its controls rather than to the row. */
    bool hasControlAt(juce::Point<int> point) const;
    /** How many plain clicks asked this row for keyboard focus (a headless test has no native focus to read). */
    int getClickFocusRequestsForTest() const noexcept { return clickFocusRequests_; }
    LaneNameButton& getNameButton() noexcept { return nameButton_; }
    /** The control chips, the "+" button and edit mode. */
    LaneControlStrip& getControlStrip() noexcept { return strip_; }
    LaneMarkerIcon& getMarkerIcon() noexcept { return marker_; }
    /** The source name button's bounds, in this row's coordinates. */
    juce::Rectangle<int> getNameAreaForTest() const noexcept { return nameButton_.getBounds(); }
    juce::Rectangle<int> getStripAreaForTest() const noexcept { return strip_.getBounds(); }
    /** Left (true: the smallest height) or Right (false: back to the height it had) on the row itself; returns whether
     *  the height changed. May be null. */
    std::function<bool(bool smallest)> onSmallestRequested;
    /** Offered every key that reaches the row or one of its controls first (a combo or bar would take Up/Down
     *  itself); true when the owner used it (Move Lane Up/Down moves the modulator). May be null. */
    std::function<bool(const juce::KeyPress&)> onMoveKey;
    /** The app's Tab keys as bound now (RowTabWalk.h); null means the default keys. */
    std::function<std::optional<bool>(const juce::KeyPress&)> readTabKey;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void moved() override;

    ModulatorShapeBox& getShapeCombo() noexcept;
    NoteLengthBox& getSyncRateCombo() noexcept;
    juce::Slider& getRateSlider() noexcept;
    juce::ToggleButton& getSyncToggle() noexcept;
    ModulatorShapeIcon& getShapeIcon() noexcept;

    /** The row menu (right-click, Shift+F10 or Return on the row); ids are the k*MenuId constants. */
    juce::PopupMenu buildMenu() const;
    /** Applies a menu choice; may destroy this row (see the class comment). */
    void applyMenuChoice(int menuId);
    /** Shows the menu with `options` placing it: the pointer for a right-click anywhere on the row, beside the row for
     *  the keyboard. */
    void showMenuAt(const juce::PopupMenu::Options& options);
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    /** The name button's tip while the pointer is over the name, else the row's own. */
    juce::String getTooltip() override;
    /** The drag that reorders the row or moves it to another lane, reported by screen y: the press, each drag event
     *  (true once the pointer is really dragging, which gives the grabbing cursor) and the release. Any may be null. */
    std::function<void(int screenY)> onDragPress;
    std::function<bool(int screenY)> onDragMove;
    std::function<void()> onDragRelease;
    /** 0..1 strength of the lifted look while this row is dragged; repaints only on a change. */
    void setLift(float lift);
    /** Up (-1) / Down (+1) on the focused row itself (not on its controls, which keep their own arrows); may be null.
     *  Return on the row opens its menu. */
    std::function<void(int direction)> onFocusMoveRequested;
    /** Fired when this row takes keyboard focus; may be null. */
    std::function<void()> onKeyboardFocused;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyPressed(const juce::KeyPress& key, juce::Component* originatingComponent) override;
    void focusGained(juce::Component::FocusChangeType cause) override;
    void focusLost(juce::Component::FocusChangeType cause) override;
    bool showContextMenuForKeyboardFocus() override;
    /** Opens the Change source picker (the name button's press, the menu's "Change source..." and Replace Module's
     *  chord); a no-op when canOpenChangeSourcePicker() is false. */
    void openChangeSourcePicker();
    /** True when the host can swap this row's source (the picker's own availability). */
    bool canOpenChangeSourcePicker() const;

private:
    void initLfoControls();
    void wireSmoothEdits();
    void openFormulaBox();
    void addTestModeState(juce::DynamicObject& into) const;
    void applyNames();
    void edit(const juce::String& uuid, const juce::String& paramId, float value, ParameterEditPhase phase);
    void wireDragEdits(juce::Slider& slider, const juce::String& paramId, std::function<float(double)> toParameter);
    void applySourceKind();
    void setPartVisible(juce::Component& part, bool visible);
    std::vector<juce::Component*> sourceParts();
    bool canAnimateSwap() const;
    void finishSwapMotion();
    LaneControlStrip::Actions controlActions();
    bool controlEnabled(LaneControl control) const;
    void applyLineOpacity();
    void applyTooltip();
    void paintSentence(juce::Graphics& g) const;
    float sentenceOpacity() const;
    int shownHeight() const { return fullHeight_ > 0 ? fullHeight_ : getHeight(); }
    juce::Colour readableTrackColour() const;

    ModulatorInfo info_;
    TrackHeaderHost* host_ = nullptr;
    juce::String parameterName_;

    std::unique_ptr<ModulatorShapeBox> shape_; // both made in the .cpp, so this header need not reach theirs
    std::unique_ptr<ModulatorRateLine> rateLine_;
    std::unique_ptr<FormulaPopover> formulaBox_; // made on first use
    bool pressed_ = false;
    bool pressedOnName_ = false; // a left press landed on the name button
    bool dragged_ = false;       // ...and the pointer has really dragged the row since
    void takePressFocus();       // a press on the row, either button
    int clickFocusRequests_ = 0;
    float lift_ = 0.0f;
    int fullHeight_ = 0;               // 0 = the owner never said: getHeight()
    juce::Slider* dragging_ = nullptr; // the slider mid-gesture, which refreshValues() leaves alone
    LaneMarkerIcon marker_{LaneMarkerIcon::Kind::Mod};
    LaneNameButton nameButton_;
    ModulatorOutsideMark outsideMark_;
    LaneControlStrip strip_;
    juce::Rectangle<int> amountTopArea_;  // beside the chips, kept free on an open row too
    juce::Rectangle<int> amountLineArea_; // at the right of the second line
    juce::Rectangle<int> sentenceArea_;   // the second line, without the amount
    bool amountOnSentenceLine_ = false;   // a folded row carries it beside the name instead
    std::unique_ptr<NameFade> sentenceFade_;
    std::unique_ptr<NameFade> amountFade_; // between its two places
    std::optional<juce::Colour> trackColour_;
    std::unique_ptr<RestoredColourGlide> colourGlide_;
    std::optional<double> amount_;
    LaneValueReadout selectedReadout_;
    std::unique_ptr<SelectedValueEntry> valueEntry_;
    void glideSlotTo(float extra);
    float slotExtra_ = 0.0f;  // px the amount's place is widened by now
    float slotTarget_ = 0.0f; // and where it is heading
    juce::VBlankAnimatorUpdater slotUpdater_{this};
    AnimationDriver slotDriver_;
    bool lfoControlsBuilt_ = false;
    bool smoothDragging_ = false;
    bool forceSwapForTest_ = false;
    int swapsStarted_ = 0;                               // how many source swaps this row has started (test-mode state)
    std::unique_ptr<ModulatorRowStateProbe> stateProbe_; // the row's test-mode state (id "modulatorRowState")
    std::unique_ptr<synth::SwapMotion> swap_;            // declared last: gone before the controls it holds or scales

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ModulatorRow)
};

} // namespace synth::ui
