// ClipPitchField: see the header.

#include "ClipPitchField.h"

#include "Timeline/ClipPitch.h"
#include <cmath>

namespace synth::ui {

ClipPitchField::ClipPitchField() {
    setInputRestrictions(12, "+-.,0123456789 st");
    setJustification(juce::Justification::centred);
    setSelectAllWhenFocused(true);
    setIndents(2, 0);
    setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 11.0f, juce::Font::plain)));
    setText(synth::clipPitchText(0.0), juce::dontSendNotification);
    onReturnKey = [this] {
        double value = 0.0;
        if (parse(getText(), value) && onApply)
            onApply(value);
        revert(); // the document answers with its own value through showPitch
        if (onDone)
            onDone();
    };
    onEscapeKey = [this] {
        revert();
        if (onDone)
            onDone();
    };
    onFocusLost = [this] { revert(); }; // an unapplied edit reverts
}

bool ClipPitchField::parse(const juce::String& text, double& semitones) {
    auto t = text.trim().replaceCharacter(',', '.');
    if (t.endsWith("st"))
        t = t.dropLastCharacters(2).trim();
    if (t.isEmpty() || !t.containsAnyOf("0123456789") || t.removeCharacters("+-.0123456789").isNotEmpty())
        return false;
    const double value = t.getDoubleValue();
    if (!synth::isValidClipPitch(value))
        return false;
    semitones = synth::clampedClipPitch(value);
    return true;
}

void ClipPitchField::showPitch(double semitones) {
    const bool typing = hasKeyboardFocus(true) && getText() != synth::clipPitchText(shown_);
    shown_ = semitones;
    if (!typing)
        setText(synth::clipPitchText(semitones), juce::dontSendNotification);
}

void ClipPitchField::revert() { setText(synth::clipPitchText(shown_), juce::dontSendNotification); }

// A plain arrow steps the shown value; the step is committed at once, like the lane's pitch keys.
bool ClipPitchField::keyPressed(const juce::KeyPress& key) {
    const bool up = key.getKeyCode() == juce::KeyPress::upKey;
    const bool down = key.getKeyCode() == juce::KeyPress::downKey;
    const auto mods = key.getModifiers();
    if ((up || down) && !mods.isCommandDown() && !mods.isAltDown() && !mods.isCtrlDown()) {
        const double step = mods.isShiftDown() ? kFineStepSemitones : kStepSemitones;
        // A value typed but not yet applied is what the step starts from; the box then takes the committed one.
        double from = shown_;
        parse(getText(), from);
        revert();
        if (onApply)
            onApply(synth::clampedClipPitch(from + (up ? step : -step)));
        return true;
    }
    return juce::TextEditor::keyPressed(key);
}

} // namespace synth::ui
