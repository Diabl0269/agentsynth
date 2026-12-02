// Concern: MixerMeterReadout's running max, clip fade, click-to-reset and test-mode probe.
#include "MixerMeterReadout.h"

#include "MixerMeterScale.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

// A hidden 1x1 child that reports the running max to test mode (see setTestModeId).
class MixerMeterReadout::StateProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit StateProbe(const MixerMeterReadout& readout)
        : readout_(readout) {
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
        setAccessible(false);
    }
    void addTestModeState(juce::DynamicObject& into) const override {
        const float peak = readout_.maxPeakDb_;
        into.setProperty("peakDb", std::isfinite(peak) ? (double)peak : (double)kMeterMinDb);
    }

private:
    const MixerMeterReadout& readout_;
};

MixerMeterReadout::MixerMeterReadout()
    : clipFade_(*this) {
    setInterceptsMouseClicks(true, false);
    setTitle("Peak");
    refreshDisplayText();
    stateProbe_ = std::make_unique<StateProbe>(*this);
    addChildComponent(*stateProbe_);
}

MixerMeterReadout::~MixerMeterReadout() = default;

void MixerMeterReadout::setTestModeId(const juce::String& id) { stateProbe_->setComponentID(id); }

void MixerMeterReadout::updatePeak(float peakDb) {
    if (peakDb <= kMeterMinDb) // the floor -- nothing has rendered this tick, leave the max alone
        return;
    if (peakDb > maxPeakDb_)
        maxPeakDb_ = peakDb;
    if (maxPeakDb_ > 0.0f)
        clipped_ = true; // sticky: only reset() below ever clears it
    clipFade_.setShown(clipped_);
    refreshDisplayText();
}

void MixerMeterReadout::reset() {
    maxPeakDb_ = -std::numeric_limits<float>::infinity();
    clipped_ = false;
    clipFade_.setShown(false);
    refreshDisplayText();
}

// The box paints the bare number; the unit lives in the tooltip and the accessible value, which the readout keeps
// current so "Peak -12.4 dB" is what hovering or a screen reader gets.
void MixerMeterReadout::refreshDisplayText() {
    const juce::String next = mixerLevelDbText(maxPeakDb_);
    displayText_ = next;
    setText(next);
    setAccessibleValue(next + " dB");
    setTooltip("Peak " + next + " dB: click to reset it, Option-click to reset every channel");
}

void MixerMeterReadout::mouseUp(const juce::MouseEvent& event) {
    if (event.mods.isAltDown()) {
        if (onResetAllRequested)
            onResetAllRequested();
        return;
    }
    reset();
}

} // namespace synth::ui
