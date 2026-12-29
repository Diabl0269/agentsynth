#pragma once

#include "MidiRemote/RemoteEngine/RemoteEvent.h"
#include "MidiRemote/RemoteModel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

// ControllerSurfaceCell.h (docs/control/midi-remote-ui.md#surface-centre): one grid cell
// -- a DISPLAY-ONLY widget (real juce::Slider/juce::Button, setInterceptsMouseClicks(false, false)
// so the real widget's own AppLookAndFeel::drawRotarySlider/drawLinearSlider/drawButtonBackground
// paint it exactly like a module card's own knob, per Source/UI/CLAUDE.md's mockup-fidelity
// convention -- but it is never attached to a parameter and never sends MIDI) that MOVES from
// activity events, never from the mouse. The CELL ITSELF owns real mouse handling: click selects,
// drag reports a grid-cell delta to the owning ControllerSurfaceComponent (which does the actual
// snap/clamp/write-back), Delete/Backspace while selected+focused requests deletion. There is no
// dedicated wheel painter in AppLookAndFeel (confirmed: only rotary/linear/button) -- a
// LinearHorizontal juce::Slider is the honest fallback for ControlKind::wheel.
namespace synth::ui {

/** How a control with a job of its own is drawn (a Launch Control XL 3's,
 *  docs/control/midi-remote-launch-control-xl3.md#one-job-table). */
struct ControllerCellLook {
    enum class State { automatic, idle, own };
    State state = State::automatic;
    juce::Colour labelColour;  // the name under an automatic control
    juce::Colour valueColour;  // the arc, the fader's fill or the lit button
    bool centred = false;      // the value starts from the middle (pan)
    bool followsTarget = true; // shows where what it drives stands; false: where the hardware was last seen
    juce::String spoken;       // "Kick, Pan": what a screen reader and the tooltip say

    bool operator==(const ControllerCellLook&) const = default;
};

class ControllerSurfaceCell
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    ControllerSurfaceCell();
    ~ControllerSurfaceCell() override;

    /** Structural: which control this cell represents, its assignment label, whether it should
     *  paint the MIDI-mapped badge, and the widget's initial displayed value (0..1, same domain as
     *  noteActivity()). */
    void configure(const synth::Control& control, const juce::String& assignmentLabel, bool isWarningLabel,
                   bool isMapped, float initialValue = 0.0f);

    /** The same control, a new job (or none): its label and colours change in place. With `animate` the old label
     *  fades into the new one as stepLabelFade() runs. True when something shown changed. */
    bool setJob(const juce::String& assignmentLabel, bool isWarningLabel, bool isMapped,
                std::optional<ControllerCellLook> look, bool animate);
    /** An automatic control's value or lit state, from what it drives rather than from the hardware. With `animate` a
     *  jump glides as stepValueGlide() runs; true when a glide is wanted. */
    bool setJobValue(float value, const juce::String& valueText, bool animate);
    /** The owner's two animations: begin (from what is drawn now), then steps of 0..1, where 1 lands. */
    void beginLabelFade();
    void stepLabelFade(float t);
    void beginValueGlide() noexcept { glideFrom_ = shownValue_; }
    void stepValueGlide(float t);
    /** "Knob 3: Kick, Pan, L20". */
    juce::String describeForScreenReader() const { return spokenText_; }
    const std::optional<ControllerCellLook>& getLook() const noexcept { return look_; }

    const juce::String& getControlId() const noexcept { return controlId_; }
    const synth::Control& getControl() const noexcept { return control_; }

    /** Test seam: the widget's current displayed value (0..1) -- what configure()'s
     *  initialValue seeded and/or noteActivity() has since driven. */
    float getDisplayedValueForTest() const noexcept { return lastValue_; }
    const juce::String& getAssignmentLabelForTest() const noexcept { return assignmentLabel_; }
    /** What is drawn now, part way through a glide or a fade. */
    float getShownValueForTest() const noexcept { return shownValue_; }
    float getLabelMixForTest() const noexcept { return labelMix_; }
    juce::Colour getShownColourForTest() const noexcept { return shownLook_.colour; }
    float getPresenceForTest() const noexcept { return shownLook_.presence; }
    bool isLitForTest() const noexcept { return button_ != nullptr && button_->getToggleState(); }
    juce::Component* getWidgetForTest() const noexcept;
    bool isAssignmentWarningForTest() const noexcept { return assignmentIsWarning_; }

    void setSelected(bool selected);
    bool isSelected() const noexcept { return selected_; }

    /** Live activity: absolute sets the widget value directly (0..1); relativeDelta accumulates
     *  onto the last known value (clamped [0,1]); buttonPress/Release sets the button's toggle
     *  state. A control with no activity yet paints at rest (0 / not pressed) --
     *  docs/control/midi-remote-ui.md#surface-centre. No-op (and no repaint) if the decoded value
     *  doesn't actually change the widget's current state. */
    void noteActivity(synth::midi::RemoteEventKind kind, float value);

    /** A control Detect just added pulses (a breathing accent outline, time-bounded to
     *  kDetectPulseMaxMs) until the next message arrives. `sinceMs` is
     *  juce::Time::getMillisecondCounterHiRes() at the moment it started; 0 stops it
     *  (see docs/control/midi-remote-ui.md#detect-mode). */
    void setDetectPulse(double sinceMs);
    /** An existing control lit by Detect: a solid outline for kDetectFlashMs. */
    void flash();
    /** Repaints only while a pulse/flash is live or has just expired -- called from the panel's
     *  existing gated activity tick, never a timer of its own (Source/UI/CLAUDE.md). */
    void tickHighlight();
    bool hasLiveHighlightForTest() const noexcept { return pulseSinceMs_ != 0.0 || flashUntilMs_ != 0.0; }

    /** `mods` distinguishes a plain click (owner replaces the selection with just this
     *  cell) from shift (add) or cmd (toggle) -- see ControllerSurfaceSelection.cpp. */
    std::function<void(const juce::ModifierKeys& mods)> onSelected;
    /** Fired on drag once the pointer has crossed into a new cell -- (dCols, dRows) is the delta
     *  from the drag's START cell, so the owner can compute newCol/newRow = startCol/startRow +
     *  delta and clamp once, rather than accumulating per-pixel drift. */
    std::function<void(int dCols, int dRows)> onDraggedByCells;
    std::function<void()> onDragEnded; // owner commits the move (updateProfile()) here, not per-step
    /** Every drag event and the release, before anything moves: the owner keeps its edge scroll aimed at the pointer
     *  (ControllerSurfaceEdgeScroll.cpp). `released` is true for the mouseUp. */
    std::function<void(const juce::MouseEvent& event, bool released)> onPointer;
    /** Where a drag event's pointer counts for the move, in the parent's space: the owner keeps it inside its view, so
     * a pointer that left the window leaves the cell at the edge it left by. Unset: the event's own position. */
    std::function<juce::Point<int>(const juce::MouseEvent& event)> keepPointerInView;
    /** Where the press landed in this cell (cell-local), for the drag in progress. */
    juce::Point<int> getGrabPoint() const noexcept { return grabInCell_; }

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

    static constexpr int kCellSize = 56;
    // The grid's PITCH -- the pixel distance from
    // one cell's origin to the next -- is kCellSize + the owner's inter-cell margin (6 px), not
    // kCellSize alone (setControls()/moveCellToLayout() on ControllerSurfaceComponent both lay
    // cells out on this pitch already). mouseDrag() divides the drag's pixel offset by this to get
    // a whole-cell delta; dividing by kCellSize alone under-counts the pitch and over-reports the
    // delta (e.g. a real 8-cell, 8*62 px drag was reported as round(8*62/56) = 9 cells). The margin
    // is duplicated here (ControllerSurfaceComponent::kCellMargin is the same 6, forwarded from
    // this constant) rather than the cell including ControllerSurfaceComponent.h for it.
    static constexpr int kCellMargin = 6;
    static constexpr int kCellPitch = kCellSize + kCellMargin;
    static constexpr double kDetectPulseMaxMs = 10000.0;
    static constexpr double kDetectFlashMs = 250.0;

private:
    void buildWidgetForKind();
    void showValue(float value);
    /** How the widget is dressed now; part way through a fade it stands between two of these. */
    struct WidgetLook {
        juce::Colour colour;   // the value's colour; the theme's own when the control has no job
        float presence = 1.0f; // 0 = at rest (nothing to do), 1 = in use
        float centred = 0.0f;
    };
    WidgetLook targetLook() const;
    void showLook(const WidgetLook& look);
    void describe();
    void paintLabel(juce::Graphics& g, juce::Rectangle<int> area) const;

    struct Label {
        juce::String text;
        bool warning = false;
        std::optional<ControllerCellLook> look;
    };
    void paintLabel(juce::Graphics& g, juce::Rectangle<int> area, const Label& label, float alpha) const;

    juce::String controlId_;
    synth::Control control_;
    juce::String assignmentLabel_;
    bool assignmentIsWarning_ = false;
    bool mapped_ = false;
    bool selected_ = false;
    std::optional<ControllerCellLook> look_;
    juce::String valueText_;
    juce::String spokenText_;
    Label leaving_;         // the label fading out while labelMix_ < 1
    float labelMix_ = 1.0f; // how far the current label has faded in
    float labelMixFrom_ = 1.0f;
    WidgetLook shownLook_;
    WidgetLook lookFrom_;    // the widget's own fade runs from here, beside the label's
    float glideFrom_ = 0.0f; // the value glide runs from here to lastValue_
    float shownValue_ = 0.0f;
    float lastValue_ = 0.0f;
    bool lastPressed_ = false;
    double pulseSinceMs_ = 0.0; // 0 = not pulsing
    double flashUntilMs_ = 0.0; // 0 = not flashing

    std::unique_ptr<juce::Slider> slider_;     // knob/encoder/fader/wheel, style set per kind
    std::unique_ptr<juce::TextButton> button_; // pad/button

    // In the PARENT's coordinate space, not this cell's own local space -- the owner
    // repositions this cell mid-drag (moveCellToLayout()) each time a boundary is crossed, which
    // would otherwise shift the meaning of a cell-local anchor out from under a drag already in
    // progress. See mouseDown()/mouseDrag()'s own comment for the failure this caused.
    juce::Point<int> dragStartMouse_;
    juce::Point<int> grabInCell_;
    bool isDragging_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControllerSurfaceCell)
};

} // namespace synth::ui
