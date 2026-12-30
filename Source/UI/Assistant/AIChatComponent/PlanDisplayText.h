#pragma once

#include <juce_core/juce_core.h>

namespace synth::plantext {

/** `line` with its first letter capitalised, as every note and reason reads on the card and in Details. A line that
 *  opens with anything else (a quoted name, a number) is left as it is. */
inline juce::String capitalised(const juce::String& line) {
    if (line.isEmpty() || !juce::CharacterFunctions::isLetter(line[0]))
        return line;
    const auto first = juce::CharacterFunctions::toUpperCase(line[0]); // not-ui-text: one leading letter
    return juce::String::charToString(first) + line.substring(1);
}

inline juce::StringArray capitalised(const juce::StringArray& lines) {
    juce::StringArray out;
    for (const auto& line : lines)
        out.add(capitalised(line));
    return out;
}

} // namespace synth::plantext
