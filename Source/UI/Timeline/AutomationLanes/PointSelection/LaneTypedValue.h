#pragma once

#include <functional>
#include <juce_core/juce_core.h>
#include <optional>

// The reading of a "+500" typed for several automation points. Message thread only.
namespace synth::ui {

using LaneTextToValue = std::function<std::optional<double>(const juce::String&)>;

/** The change "+500" or "-500" asks for, in lane units. A bare number is in the unit the lane's values are read in
    ("+10" on a percent lane is ten percent), which `textToValue` reveals at the end of [min, max] furthest from zero.
    nullopt for text that does not start with a sign or holds no number. */
std::optional<double> relativeDelta(const juce::String& text, double min, double max,
                                    const LaneTextToValue& textToValue);

} // namespace synth::ui
