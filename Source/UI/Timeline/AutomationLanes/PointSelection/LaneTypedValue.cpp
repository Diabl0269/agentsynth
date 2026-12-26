#include "UI/Timeline/AutomationLanes/PointSelection/LaneTypedValue.h"

#include "UI/Timeline/AutomationLanes/PointReadout/PointValueField.h"
#include <cmath>

namespace synth::ui {

std::optional<double> relativeDelta(const juce::String& text, double min, double max,
                                    const LaneTextToValue& textToValue) {
    const auto trimmed = text.trim();
    const auto first = trimmed[0];
    const bool minus = first == '-' || first == 0x2212;
    if (!minus && first != '+')
        return std::nullopt;
    const auto rest = trimmed.substring(1).trim();
    const auto number = PointValueField::parseNumber(rest);
    if (!number.has_value())
        return std::nullopt;

    // Lane units per displayed unit: what the range's far end, typed bare, comes back as.
    double scale = 1.0;
    const double probe = std::abs(max) >= std::abs(min) ? max : min;
    if (textToValue && probe != 0.0)
        if (const auto read = textToValue(juce::String(probe, 6)); read.has_value())
            if (const double ratio = *read / probe; std::isfinite(ratio) && ratio > 0.0)
                scale = ratio;

    double size = std::abs(*number) * scale;
    // A unit typed out ("+1 kHz") is the parameter's to read, unless it clamped to an end of the range.
    if (textToValue && rest.containsAnyOf("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ%"))
        if (const auto read = textToValue(rest); read.has_value() && *read > min && *read < max)
            size = std::abs(*read);
    return minus ? -size : size;
}

} // namespace synth::ui
