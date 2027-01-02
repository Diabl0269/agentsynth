// EQCompareRow.h -- one line of the Compare list: a colour, a name, a detail and a tick.
#pragma once

#include "EQCompareModel.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** The tick of a ticked channel, in the current colour. */
void paintTickMark(juce::Graphics& g, juce::Rectangle<float> area);

/** A check box drawn as a list row. Return ticks it; Space is left to the app. A folder or bus with only some of its
 *  tracks ticked shows a dash. */
class EQCompareRow : public juce::ToggleButton {
public:
    struct Look {
        juce::String name;
        juce::String detail;                                   // muted, before the tick
        juce::Colour swatch = juce::Colours::transparentBlack; // transparent: no swatch
        juce::String tooltip;
    };
    EQCompareRow();

    void setLook(const Look& look);
    /** `animate`: the tick fades to its new state. */
    void setTick(EQCompareModel::Tick tick, bool animate);
    /** Left on a row that shows a dash: untick the part that is ticked. */
    std::function<void()> onUntickRest;
    bool keyPressed(const juce::KeyPress& key) override;
    EQCompareModel::Tick getTick() const noexcept { return tick_; }
    const juce::String& getRowName() const noexcept { return look_.name; }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    Look look_;
    EQCompareModel::Tick tick_ = EQCompareModel::Tick::Off;
    KeyedPointTween tickEase_{*this}; // x: the tick's opacity, y: the dash's
};

} // namespace synth::ui
