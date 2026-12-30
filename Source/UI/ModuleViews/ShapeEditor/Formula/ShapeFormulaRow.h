#pragma once

// ShapeFormulaRow.h -- the formula of the LFO shape window's selected curve, under the curve: it follows what is drawn,
// and typing in it reshapes the curve at once. Message thread only.
#include "FormulaField.h"
#include "Modules/Shapes/DrawnFormula.h"
#include <vector>

namespace synth::ui {

class ShapeFormulaRow final : public juce::Component {
public:
    static constexpr int kLines = 3;

    ShapeFormulaRow();

    /** Shows the formula of `wave`; one that was typed here comes back as it was typed. Not while a drag changes the
     *  curve: a formula takes a moment to find. */
    void setWave(const LfoCustomWave& wave);
    /** Empties and greys the field, its tooltip saying `why`, until the next setWave: there is no curve to write. */
    void showNone(const juce::String& why);
    /** Room for kLines lines; the same for every formula, which scrolls when it is longer. */
    int getWantedHeight() const;
    /** Ends the typing that is under way: call it before any other edit of the curve. */
    void finish();
    /** Where Undo's and Redo's bindings are read from. */
    void setKeysAnchor(juce::Component* anchor) { anchor_ = anchor; }

    /** One run of typing is one edit: start, a wave for every text that reads, end. */
    std::function<void()> onStart;
    std::function<void(const LfoCustomWave&)> onWave;
    std::function<void()> onEnd;
    /** Return on a text with a mistake: what the mistake is. */
    std::function<void(const juce::String&)> onProblem;

    FormulaField& getField() noexcept { return field_; }

    void resized() override;
    void paintOverChildren(juce::Graphics& g) override;
    void lookAndFeelChanged() override;

private:
    void read();
    void describe();

    FormulaField field_;
    synth::shapes::DrawnFormula shape_;
    std::vector<synth::shapes::DrawnFormula> typed_;
    juce::Component::SafePointer<juce::Component> anchor_;
    bool typing_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ShapeFormulaRow)
};

} // namespace synth::ui
