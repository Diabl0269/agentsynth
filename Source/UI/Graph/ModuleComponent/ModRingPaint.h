#pragma once

// ModRingPaint: how a modulation ring (with its depth band) and a fader's modulation bar are drawn and how far each
// reaches. A module card and a folded macro's face draw through these, so the two cannot differ.
// docs/modules/modulation.md#modulation-rings-on-knobs.

#include "AudioEngine/ModulationRoutingTypes.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::theme {
class AppLookAndFeel;
struct Colors;
struct Metrics;
} // namespace synth::theme

namespace synth::ui {
class CardFader;
}

namespace detail {

// The ONE place the ring/band centre and radius are computed from a knob's bounds -- shared by
// paintModulationRings (ModuleComponentPaint.cpp), the drop-target ring, getModTargetKnobAnchor and
// CardKnobSlider's annulus hit-tests (wantsModAmountGesture, wired up in
// ModuleComponent::createControls), so a drag gesture's "am I on the ring" test can never drift
// from what actually gets painted there.
// The dial is not centred in the slider's bounds: the value text box takes a strip on one side
// (below for most knobs, ABOVE for ADSR -- see CardBody.cpp's setFloatKnobStyle), so the centre is shifted
// by the slider's own layout (getSliderLayout().sliderBounds, the rect drawRotarySlider paints in)
// relative to its local bounds. `boundsInCallerSpace` is the slider's bounds in whatever frame the
// caller works in (card-local getBounds(), or the knob's own getLocalBounds()); only its size and
// position are used, the layout offset is frame-independent. Below-text-box knobs get exactly the
// old centreY - 10.
inline juce::Point<float> modRingCentreFor(const juce::Slider& slider, juce::Rectangle<float> boundsInCallerSpace) {
    const auto layoutCentre =
        slider.getLookAndFeel().getSliderLayout(const_cast<juce::Slider&>(slider)).sliderBounds.toFloat().getCentre();
    const auto offset = layoutCentre - slider.getLocalBounds().toFloat().getCentre();
    return boundsInCallerSpace.getCentre() + offset;
}
inline float modRingRadiusFor(juce::Rectangle<float> sliderBounds) {
    return std::min(sliderBounds.getWidth(), sliderBounds.getHeight()) / 2.0f - 11.0f;
}

/** A knob's depth band with the live ring over it, `bounds` being the knob's bounds where it is drawn. */
void paintKnobRing(juce::Graphics& g, synth::theme::AppLookAndFeel& lf, const juce::Slider& knob,
                   juce::Rectangle<float> bounds, const ModulationDisplayInfo& info, float baseNorm, bool hovered);
/** A fader's bar beside its slot, from `baseNorm` to `modNorm`; `fader` is drawn at its own position. */
void paintFaderModulation(juce::Graphics& g, synth::ui::CardFader& fader, const juce::RangedAudioParameter* param,
                          float baseNorm, float modNorm, const synth::theme::Colors& colours, bool positive,
                          bool hovered);
/** The box a knob ring's drawing stays inside. */
juce::Rectangle<int> ringDrawnBounds(juce::Point<float> centre, float radius, const synth::theme::Metrics& metrics);
/** The box a fader's bar stays inside, in the fader's parent's coordinates. */
juce::Rectangle<int> barDrawnBounds(const synth::ui::CardFader& fader);

/** Everything drawn between construction and destruction is drawn at `alpha` (a ring fading in or out). */
class AlphaLayer {
public:
    AlphaLayer(juce::Graphics& g, float alpha)
        : g_(g)
        , on_(alpha < 1.0f) {
        if (on_)
            g_.beginTransparencyLayer(alpha);
    }
    ~AlphaLayer() {
        if (on_)
            g_.endTransparencyLayer();
    }
    AlphaLayer(const AlphaLayer&) = delete;
    AlphaLayer& operator=(const AlphaLayer&) = delete;

private:
    juce::Graphics& g_;
    bool on_;
};

} // namespace detail
