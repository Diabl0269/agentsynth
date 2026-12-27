// ModRingPaint.cpp -- the modulation ring and bar painters shared by the module card and a folded macro's face.
#include "ModRingPaint.h"

#include "UI/Graph/CardWidgets/CardFader.h"
#include "UI/Graph/CardWidgets/CardFaderModBar.h"
#include "UI/Graph/ModuleComponent/ModuleComponentModBand.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace detail {

namespace {

// The fader's slider proportion for a parameter's normalised value: through the real value, so a fader
// whose slider range differs from the parameter's (the ADSR times' display skew) still lines up.
double faderProportionFor(synth::ui::CardFader& fader, const juce::RangedAudioParameter* param, float norm) {
    if (param == nullptr)
        return norm;
    return fader.valueToProportionOfLength(param->convertFrom0to1(juce::jlimit(0.0f, 1.0f, norm)));
}

} // namespace

// A fader's live modulation: a bar beside the slot from the base value to base + CV, positive or
// negative colour by the CV's sign. The bar sits inside the fader's own bounds.
void paintFaderModulation(juce::Graphics& g, synth::ui::CardFader& fader, const juce::RangedAudioParameter* param,
                          float baseNorm, float modNorm, const synth::theme::Colors& colours, bool positive,
                          bool hovered) {
    const auto bar =
        fader.modBarBetween(faderProportionFor(fader, param, baseNorm), faderProportionFor(fader, param, modNorm));
    synth::ui::paintCardFaderModBar(g, bar.translated((float)fader.getX(), (float)fader.getY()),
                                    positive ? colours.modRingPositive : colours.modRingNegative, hovered);
}

// A knob's ring: the reachable-range band goes UNDER the live ring, one per routing (two routings on one knob -> two
// bands, never summed), visible even at rest, since it answers "how far could this move", not "where is it now".
void paintKnobRing(juce::Graphics& g, synth::theme::AppLookAndFeel& lf, const juce::Slider& knob,
                   juce::Rectangle<float> bounds, const ModulationDisplayInfo& info, float baseNorm, bool hovered) {
    const auto centre = modRingCentreFor(knob, bounds);
    const float radius = modRingRadiusFor(bounds);
    const auto band = synth::ui::modDepthBandRange(baseNorm, info.amount, info.sourceBipolar);
    const bool bandNegative = synth::ui::modDepthBandUsesNegativeColour(info.amount, info.sourceBipolar);
    const auto bandColour = bandNegative ? lf.getTheme().colors.modRingNegative : lf.getTheme().colors.modRingPositive;
    lf.drawModulationDepthBand(g, centre, radius, band.startNorm, band.endNorm, bandColour);

    const float modNorm = juce::jlimit(0.0f, 1.0f, baseNorm + info.modSignalValue);
    lf.drawModulationRing(g, centre, radius, baseNorm, modNorm, info.modSignalValue >= 0.0f, hovered);
}

// What a ring draws reaches this far past its circle: half the widest stroke (hovered) and a pixel or two of
// anti-aliasing. Nothing of it is drawn outside the box this gives.
juce::Rectangle<int> ringDrawnBounds(juce::Point<float> centre, float radius, const synth::theme::Metrics& metrics) {
    const float reach = radius + (metrics.knobRingWidth + metrics.modRingHoverWidthBoost) * 0.5f + 2.0f;
    return juce::Rectangle<float>(centre.x - reach, centre.y - reach, reach * 2.0f, reach * 2.0f)
        .getSmallestIntegerContainer();
}

// A fader's bar sits in its own track; the hovered bar is half a pixel wider each side.
juce::Rectangle<int> barDrawnBounds(const synth::ui::CardFader& fader) {
    return fader.modBarTrack()
        .translated((float)fader.getX(), (float)fader.getY())
        .expanded(2.0f)
        .getSmallestIntegerContainer();
}

} // namespace detail
