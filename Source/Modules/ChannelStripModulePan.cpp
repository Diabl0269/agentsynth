#include "Mixer/StereoPanMode.h"
#include "Modules/ChannelStripModule.h"

// A Stereo strip's pan mode (docs/mixer/mixer.md#stereo-pan-mode), out of the header so the mode's header reaches only
// the files that use it.

static_assert(static_cast<int>(synth::StereoPanMode::Balance) == 0,
              "ChannelStripModule value-initialises its mode, which must land on Balance, the default");

// The fader and pan as one input-leg to output-leg matrix: a Stereo strip in Whole mode moves both legs
// (synth::wholeSoundPanMatrix); otherwise the pan law scales each leg on its own side and nothing crosses.
void ChannelStripModule::retargetGainAndPan(bool snap) {
    const float gain = juce::Decibels::decibelsToGain(knobNow(*gainParam_, 0), kMinGainDb);
    const float pan = knobNow(*panParam_, 1);
    synth::StereoPanMatrix m;
    if (getShape() == Shape::Stereo && getStereoPanMode() == synth::StereoPanMode::Whole)
        m = synth::wholeSoundPanMatrix(pan);
    else
        applyPanLaw(pan, m.leftToLeft, m.rightToRight);
    const std::pair<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>*, float> terms[] = {
        {&smoothedLL_, m.leftToLeft * gain},
        {&smoothedRL_, m.rightToLeft * gain},
        {&smoothedLR_, m.leftToRight * gain},
        {&smoothedRR_, m.rightToRight * gain}};
    for (const auto& [smoothed, target] : terms) {
        if (snap)
            smoothed->setCurrentAndTargetValue(target);
        else
            smoothed->setTargetValue(target);
    }
}

juce::String ChannelStripModule::stereoPanModeText() const { return synth::stereoPanModeToString(getStereoPanMode()); }

// Absent (a strip saved before the mode existed) or garbled reads as Balance, the default.
void ChannelStripModule::readStereoPanMode(const juce::var& text) {
    setStereoPanMode(synth::stereoPanModeFromString(text.toString()));
}
