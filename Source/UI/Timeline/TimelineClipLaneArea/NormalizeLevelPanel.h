// NormalizeLevelPanel.h -- "Normalize to...": the popover with one field, the level in dB that Normalize raises a
// clip's loudest peak to (docs/timeline/clips.md#reverse-and-normalize).
#pragma once

#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class NormalizeLevelPanel
    : public juce::Component
    , public AppUndoAware {
public:
    explicit NormalizeLevelPanel(double levelDb);

    /** Return or the button, with a level inside synth::kNormalizeMinDb..kNormalizeMaxDb. */
    std::function<void(double levelDb)> onApply;
    /** The panel should close without applying: an undo or redo changed the song under it. */
    std::function<void()> onDone;

    void appUndoneOrRedone() override;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void parentHierarchyChanged() override;

    /** False, with the reason shown, when the field holds no level in range. */
    bool apply();

    juce::TextEditor& fieldForTest() noexcept { return field_; }
    juce::String errorTextForTest() const { return error_.getText(); }

private:
    void showError(bool show);
    juce::Label caption_, unit_, error_;
    juce::TextEditor field_;
    juce::TextButton applyButton_{"Normalize"};
    bool focusGiven_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NormalizeLevelPanel)
};

} // namespace synth::ui
