#pragma once

#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/CardWidgets/NoteLengthSteps.h"
#include "UI/Graph/ModuleComponent/CardKnobSlider.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>

namespace synth::ui {

/**
 * The large knob on a note-division choice (the synced LFO Rate and Delay Time): the knob steps the lengths and a
 * small S | T | D picker under it picks the feel. Both write the one choice parameter, so nothing new is saved: the
 * picker keeps the length, the knob keeps the feel. A length has the same place on the dial in every feel. The knob
 * has the same bounds as the free knob it swaps with; the picker is its own component in the knob's parent, placed
 * under it and following its visibility, alpha and enablement. Up/Down step the length and Left/Right move the feel.
 * docs/layout/module-card.md#faders-switches-and-steppers.
 */
class NoteLengthKnob : public CardKnobSlider {
public:
    static constexpr int kPickerGap = 6; // the panel gap a block keeps under a control
    static constexpr int kPickerHeight = 18;
    static constexpr int kPickerWidth = 48;

    /** The feel picker. `owner` is the knob it stands under. */
    class Picker : public CardSegmentedSwitch {
    public:
        explicit Picker(NoteLengthKnob& knob);
        NoteLengthKnob& owner;
    };

    NoteLengthKnob();
    ~NoteLengthKnob() override;

    /** Call after the slider attachment: re-maps the travel to the lengths and binds the picker. The slider's value
     *  stays the parameter's own index. `name` is the control's caption, for the picker's screen-reader title.
     *  Returns the picker's attachment: the caller owns it (a card body leaks it when the graph already freed the
     *  parameter) and `alive` goes false when it is released, so a late callback or pick leaves the widget and the
     *  parameter alone. */
    [[nodiscard]] std::unique_ptr<juce::ParameterAttachment>
    bindTo(juce::AudioParameterChoice& param, const juce::String& name, std::shared_ptr<bool> alive);

    Picker& getPicker() noexcept { return picker_; }

    bool keyPressed(const juce::KeyPress& key) override;
    void moved() override;
    void resized() override;
    void visibilityChanged() override;
    void alphaChanged() override;
    void enablementChanged() override;
    void parentHierarchyChanged() override;

private:
    void syncPicker();
    void showIndex(int index);

    Picker picker_;
    NoteLengthSteps steps_;
    juce::AudioParameterChoice* param_ = nullptr;
    juce::ParameterAttachment* attachment_ = nullptr; ///< Owned by the caller of bindTo().
    std::shared_ptr<bool> alive_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NoteLengthKnob)
};

} // namespace synth::ui
