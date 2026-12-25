#pragma once

// PolarityChip (docs/layout/polarity-mark.md): the small "Uni" / "Bi" pill a Macros controller carries beside its
// control, lit while the controller is bipolar. It sits on the knob, fader or pad itself and never on the jack (a press
// on a jack starts a cable). It does not toggle itself: a click asks its owner to flip the controller through the one
// undo step the right-click item takes, and the pill follows the parameter, so undo, the menu and Edit Layout all
// move it. It is not a Tab stop: the key (cardTogglePolarity) works from the focused control.

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

class PolarityChip final
    : public juce::ToggleButton
    , private juce::ComponentListener {
public:
    static constexpr int kWidth = 24;
    static constexpr int kHeight = 14;
    static constexpr int kKnobWidth = 20; ///< Narrower on a knob, to sit in the gap of its arc.
    /** Room a fader keeps under its value text for the chip. */
    static constexpr int kFaderBand = kHeight + 4;

    /** Where the chip sits on its control. */
    enum class Place { knob, fader, padX, padY };

    /** Adds itself to `control` and follows its size; `flip` switches the controller. */
    PolarityChip(juce::Component& control, int macroIndex, Place place, std::function<void()> flip);
    ~PolarityChip() override;

    /** The chip of macro `macroIndex` on `control`, or null. */
    static PolarityChip* of(juce::Component& control, int macroIndex);
    /** The chip `focused` is, sits on or is inside, or null. */
    static PolarityChip* forFocus(juce::Component* focused, bool padYAxis = false);

    int macroIndex() const noexcept { return macroIndex_; }
    /** Whether it is the chip of a pad's Y axis, which has a key of its own. */
    bool isPadY() const noexcept { return place_ == Place::padY; }
    /** Shows the controller's polarity and its name without asking anything (the parameter is the truth). */
    void follow(bool bipolar, const juce::String& controllerName);
    /** A click on the chip, as a key press of the action does. */
    void activate();

    juce::String getTooltip() override;

    /** The control it sits on. */
    juce::Component& control() const noexcept { return control_; }

    // A right press is the control's own (its menu, through the mouse listeners): it never clicks the chip.
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    void componentMovedOrResized(juce::Component& component, bool wasMoved, bool wasResized) override;
    void place();

    juce::Component& control_;
    int macroIndex_;
    Place place_;
    std::function<void()> flip_;
};

} // namespace synth
