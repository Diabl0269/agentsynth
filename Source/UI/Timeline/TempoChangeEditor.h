#pragma once

#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {
class TransportService;
}

namespace synth::ui {

// The popover that sets the tempo and time signature from one bar on: a bar number, a tempo and a signature field, a
// Ramp switch (glide into the tempo from the one before instead of jumping), Apply and Remove. An empty field keeps
// the value in force before that bar. Bar 1 is the song's own tempo and signature, so it cannot be removed. Each Apply
// or Remove is one edit of the song.
class TempoChangeEditor
    : public juce::Component
    , public AppUndoAware {
public:
    /** `bar` counts from 0. `transport` must outlive the editor. */
    TempoChangeEditor(synth::TransportService& transport, int bar);

    /** Called once the edit is made (or undone elsewhere) and the popover should close. */
    std::function<void()> onDone;

    void appUndoneOrRedone() override { done(); }

    void resized() override;
    void paint(juce::Graphics& g) override;
    void parentHierarchyChanged() override;

    /** Writes the fields to the song; false, with the reason shown, when they cannot be used. */
    bool apply();
    /** Removes the change at the shown bar. */
    void remove();

    juce::TextEditor& barFieldForTest() noexcept { return barField_; }
    juce::TextEditor& tempoFieldForTest() noexcept { return tempoField_; }
    juce::TextEditor& signatureFieldForTest() noexcept { return signatureField_; }
    juce::ToggleButton& rampToggleForTest() noexcept { return rampToggle_; }
    juce::String errorTextForTest() const { return error_.getText(); }

private:
    int shownBar() const;
    void load(int bar);
    void done();

    synth::TransportService& transport_;
    juce::Label barCaption_, tempoCaption_, signatureCaption_, error_;
    juce::TextEditor barField_, tempoField_, signatureField_;
    juce::ToggleButton rampToggle_{"Ramp into this tempo"};
    juce::TextButton applyButton_{"Apply"}, removeButton_{"Remove"};
    bool focusGiven_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TempoChangeEditor)
};

} // namespace synth::ui
