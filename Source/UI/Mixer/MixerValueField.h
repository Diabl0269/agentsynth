#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

// MixerValueField.h (docs/mixer/value-fields.md): the small boxed number a mixer strip shows next to the
// control it reports on: the pan value beside the knob, the fader level and the peak above the fader and meter. One
// painter for all three, so the number always sits centred inside its own box in every theme. The box fills its
// whole component; the component's bounds ARE the field.
namespace synth::ui {

class MixerValueField : public juce::Component {
public:
    MixerValueField();
    ~MixerValueField() override;

    /** The number to paint, without a unit (the unit rides in the tooltip and the accessible value). */
    void setText(const juce::String& text);
    const juce::String& getText() const noexcept { return text_; }
    /** Whether `text` fits inside the box, clear of its border. */
    bool hasRoomFor(const juce::String& text) const;

    /** What a screen reader says for this field (with its unit, e.g. "-3.5 dB"); the field is hidden from screen
     *  readers until this is called with a non-empty value. */
    void setAccessibleValue(const juce::String& value);

    /** The box: the whole component. */
    juce::Rectangle<int> getFieldBounds() const { return getLocalBounds(); }
    /** The exact rectangle paint() draws the number into: the number's measured size, centred in the box. */
    juce::Rectangle<float> getTextBoundsForTest() const { return textBounds(); }
    /** 0 = plain box, 1 = fully clipped fill; what paint() draws with right now. */
    float getClipAmountForTest() const { return clipAmount(); }

    /** Gives the hidden child that reports `text`, `textBounds` and `fieldBounds` ("x y w h", field coordinates) and
     *  `clipAmount` to test mode its component id. A child, not this component, so this header stays free of
     *  TestModeStateSource.h. */
    void setFieldTestId(const juce::String& id);
    void paint(juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

protected:
    /** How far the box has turned to the clip colour (0..1); a field that never clips keeps 0. */
    virtual float clipAmount() const { return 0.0f; }

private:
    juce::Rectangle<float> textBounds() const;
    void fillTestModeState(juce::DynamicObject& into) const;

    class FieldProbe;
    std::unique_ptr<juce::Component> fieldProbe_;

    juce::String text_;
    juce::String accessibleValue_;
};

/** The pan group of a strip: the knob and the value field beside it, one block centred in `row`. Both are empty when
 *  the row is too short to hold them (the group gives way with its row, never overlapping a neighbour). */
struct MixerPanGroupBounds {
    juce::Rectangle<int> knob;
    juce::Rectangle<int> field;
    bool isEmpty() const noexcept { return knob.isEmpty(); }
};
MixerPanGroupBounds mixerPanGroupBounds(juce::Rectangle<int> row);

/** A readout-line field: `width` wide (never wider than `slot`), centred over `slot` horizontally, in the line's
 *  field band. `slot` spans the readout line (MixerSectionLayout::kMeterReadoutHeight tall). */
juce::Rectangle<int> mixerReadoutFieldBounds(juce::Rectangle<int> slot, int width);

/** The level field of a fader component: centred in the readout line at the top of the fader's bounds. */
juce::Rectangle<int> mixerLevelFieldBounds(juce::Rectangle<int> fader);

/** "-3.5", "+2.0", "-inf": a level in dB as a field paints it (no unit). */
juce::String mixerLevelDbText(float db);

} // namespace synth::ui
