#pragma once

// KnowledgeSwitch.h -- the on/off pill the Knowledge surfaces share: the card's master switch, each note's switch and
// the AI panel's "Use Knowledge" switch for the open song. The shared SwitchGlide pill (a knob that slides, a fill that
// fades) with an optional word beside it. docs/ai/knowledge.md.
#include "UI/Layout/SwitchGlide.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class KnowledgeSwitch final : public juce::ToggleButton {
public:
    enum class LabelSide { None, Left, Right };

    KnowledgeSwitch();

    /** The word beside the pill, and which side it is on. The screen-reader name is set separately by the owner. */
    void setLabel(const juce::String& text, LabelSide side);
    /** Sets the state; `animate` false lands the knob at once (a first bind, a row now showing another note). */
    void setOn(bool on, bool animate);
    /** The width the pill and its word want. */
    int idealWidth() const;
    /** The knob's eased position, 0 (off) to 1 (on). */
    float amountForTest() const noexcept { return glide_.amount(); }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    bool keyPressed(const juce::KeyPress& key) override;

    /** True when the switch is a Tab stop of its own (the card's rows are not: the row is the stop). */
    void setIsTabStop(bool stop);

private:
    SwitchGlide glide_;
    juce::String label_;
    LabelSide side_ = LabelSide::None;
};

} // namespace synth::ui
