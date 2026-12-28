#pragma once

// FormulaNumbers.h -- how a number is written in a formula: no trailing zeros, no "-0".
#include <juce_core/juce_core.h>

namespace synth::shapes {

inline juce::String plainNumber(double value, int decimals) {
    auto text = juce::String(value, decimals);
    if (text.containsChar('.'))
        text = text.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
    return text == "-0" || text.isEmpty() ? juce::String("0") : text;
}

} // namespace synth::shapes
