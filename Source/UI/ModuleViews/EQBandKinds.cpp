// EQBandKinds.cpp -- band type -> kind -> colour for the Parametric EQ surfaces (see EQBandKinds.h).
#include "EQBandKinds.h"

#include "Modules/FX/ParametricEQ/ParametricEQBandTypes.h"
#include "UI/Theme/ReadableText.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

using synth::eq::BandType;

EqBandKind eqBandKindOf(BandType type) noexcept {
    switch (type) {
    case BandType::Peak:
        return EqBandKind::Bell;
    case BandType::LowShelf:
    case BandType::HighShelf:
        return EqBandKind::Shelf;
    case BandType::LowCut:
    case BandType::HighCut:
        return EqBandKind::Cut;
    case BandType::Notch:
        return EqBandKind::Notch;
    case BandType::Tilt:
        return EqBandKind::Tilt;
    case BandType::BandPass:
        return EqBandKind::BandPass;
    }
    return EqBandKind::Bell;
}

juce::Colour eqBandKindColour(const synth::theme::Colors& colors, EqBandKind kind) noexcept {
    switch (kind) {
    case EqBandKind::Bell:
        return colors.eqKindBell;
    case EqBandKind::Shelf:
        return colors.eqKindShelf;
    case EqBandKind::Cut:
        return colors.eqKindCut;
    case EqBandKind::Notch:
        return colors.eqKindNotch;
    case EqBandKind::Tilt:
        return colors.eqKindTilt;
    case EqBandKind::BandPass:
        return colors.eqKindBandPass;
    }
    return colors.eqKindBell;
}

juce::Colour eqDotRingColour(const synth::theme::Colors& colors, juce::Colour kind) {
    return synth::theme::nudgeToContrast(
        kind, {colors.bg1, colors.bg1.interpolatedWith(colors.accent2, kEqSpectrumFillAlpha)}, kEqDotRingContrast);
}

juce::String eqBandTypeName(BandType type) {
    switch (type) {
    case BandType::LowShelf:
        return "Low Shelf";
    case BandType::Peak:
        return "Bell";
    case BandType::HighShelf:
        return "High Shelf";
    case BandType::LowCut:
        return "Low Cut";
    case BandType::HighCut:
        return "High Cut";
    case BandType::Notch:
        return "Notch";
    case BandType::BandPass:
        return "Band Pass";
    case BandType::Tilt:
        return "Tilt";
    }
    return "Bell";
}

juce::String eqSlopeText(int slopeDbPerOct) { return juce::String(slopeDbPerOct) + " dB/oct"; }

// Every kind colour is a light hue, so the darker of the icon ink and the text colour reads on all of them: a light
// theme's icon ink is white (for dark fills) while its text is dark.
juce::Colour eqBandKindInk(const synth::theme::Colors& colors) noexcept {
    return colors.iconInk.getPerceivedBrightness() <= colors.textPrimary.getPerceivedBrightness() ? colors.iconInk
                                                                                                  : colors.textPrimary;
}

} // namespace synth::ui
