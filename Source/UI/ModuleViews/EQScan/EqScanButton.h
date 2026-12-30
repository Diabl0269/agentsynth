// EqScanButton.h -- the Scan song button of the All EQs window (docs/layout/visualizers.md#scanning-the-whole-song).
#pragma once

#include "EqScanView.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"

namespace synth::ui {

/** Fills up while the song is scanned, is lit once there is a result, and dims (still answering, with the reason)
 *  while no scan can start. Its width fits its longest words, so the toolbar never moves. Return presses it; Space
 *  stays the app's play and stop. */
class EqScanButton : public juce::Button {
public:
    EqScanButton();
    static int idealWidth();
    static int compactWidth();
    /** The icon alone, its words moved into the tooltip. */
    void setCompact(bool compact);
    void show(const EqScanButtonLook& look);
    const EqScanButtonLook& getLook() const noexcept { return look_; }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    void refreshTooltip();
    float fillTarget() const { return (float)lastPercent_ * 0.01f; }

    EqScanButtonLook look_;
    juce::String leavingText_;
    int lastPercent_ = 0; // kept while the fill fades out
    bool compact_ = false;
    KeyedPointTween words_{*this}; // x: how far the cross-fade to the button's text has run
    KeyedPointTween fill_{*this};  // x: the filled part
    FadeAmount filling_{*this};
    FadeAmount dim_{*this};
};

} // namespace synth::ui
