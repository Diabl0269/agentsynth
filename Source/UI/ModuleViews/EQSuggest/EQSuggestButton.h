// EQSuggestButton.h -- the Suggest button of the EQ window's toolbar. docs/layout/visualizers.md#suggesting-bands.
#pragma once

#include "EQSuggestModel.h"
#include "UI/Layout/UIAnimation.h"

namespace synth::ui {

/** Fills up while it listens, is lit while a suggestion shows, and dims (still answering, with the reason) while none
 *  can be made. Its width fits its longest words, so the toolbar never moves. Return presses it; Space stays the app's
 *  play and stop. */
class EQSuggestButton : public juce::Button {
public:
    EQSuggestButton();
    static int idealWidth();
    /** The words cross-fade when the state changes; the seconds just count. */
    void show(EQSuggestModel::State state, double heardSeconds);
    /** Why pressing it would not work, or empty; true when that changed. */
    bool setBlocked(const juce::String& why);
    juce::String getTooltip() override;
    /** Eases the fill, the waiting outline and the dimming; true while they move. */
    bool step(double dtMs, bool animate);
    float getFill() const noexcept { return fill_; }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    EQSuggestModel::State state_ = EQSuggestModel::State::Idle;
    juce::String leavingText_;
    juce::String blocked_;
    float words_ = 1.0f; // how far the cross-fade to the button's text has run
    float fill_ = 0.0f, fillTarget_ = 0.0f;
    float waiting_ = 0.0f, dim_ = 0.0f;
};

} // namespace synth::ui
