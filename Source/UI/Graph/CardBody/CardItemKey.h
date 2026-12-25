#pragma once

// The one key a card control goes by in the layout editor: a module card's is the parameter id; a face's carries
// the owning member too, since two members can share a parameter id.

#include <juce_core/juce_core.h>

namespace synth {

inline constexpr juce::juce_wchar kCardItemKeySeparator = '|';

inline juce::String cardItemKey(const juce::String& node, const juce::String& paramId) {
    return node.isEmpty() ? paramId : node + juce::String::charToString(kCardItemKeySeparator) + paramId;
}

inline bool isFaceItemKey(const juce::String& key) { return key.containsChar(kCardItemKeySeparator); }
/** The member of a face key; empty for a module card's key. */
inline juce::String cardItemKeyNode(const juce::String& key) {
    return isFaceItemKey(key) ? key.upToFirstOccurrenceOf("|", false, false) : juce::String();
}
/** The parameter id of either kind of key. */
inline juce::String cardItemKeyParam(const juce::String& key) {
    return isFaceItemKey(key) ? key.fromFirstOccurrenceOf("|", false, false) : key;
}

} // namespace synth
