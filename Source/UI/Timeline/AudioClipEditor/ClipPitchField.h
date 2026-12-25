#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// ClipPitchField: the audio clip editor's Pitch box. It shows the clip's shift ("+3 st", cents as decimals), takes a
// typed value on Return, and steps with the arrows while it holds focus: Up / Down a semitone, Shift+Up / Down ten
// cents. Esc and losing focus put the shown value back. The owner commits through `onApply` (one undo step each).
// Message thread only.
namespace synth::ui {

class ClipPitchField : public juce::TextEditor {
public:
    /** Semitones a plain arrow steps, and with Shift. */
    static constexpr double kStepSemitones = 1.0;
    static constexpr double kFineStepSemitones = 0.1;

    ClipPitchField();

    /** The clip's shift, absolute semitones; called with what the box should show after a typed value or a step. */
    std::function<void(double)> onApply;
    /** Where focus goes after Return or Esc (the editor's own keys work again); unset leaves it. */
    std::function<void()> onDone;

    /** Shows `semitones` without notifying, unless the user is mid-typing in the box. */
    void showPitch(double semitones);
    double shownPitch() const noexcept { return shown_; }
    /** Reads a typed text ("+3", "-1.5 st", "2,5"): false when it is not a number in range. */
    static bool parse(const juce::String& text, double& semitones);

    bool keyPressed(const juce::KeyPress& key) override;

private:
    void revert();
    double shown_ = 0.0;
};

} // namespace synth::ui
