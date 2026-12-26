#pragma once

#include <algorithm>
#include <juce_core/juce_core.h>

namespace synth {

/** The most nested brackets a saved chat may hold; everything the app writes stays far below it. */
inline constexpr int kMaxSavedJsonDepth = 200;

/**
 * The deepest bracket nesting of `text`. juce::JSON::parse recurses once per level with no limit, so text from a file
 * is measured before it is parsed. Brackets are counted twice, once skipping quoted strings and once not, and the
 * larger wins: quotes in the prose around a JSON block must not hide the block.
 */
inline int jsonNestingDepth(const juce::String& text) {
    int depth = 0, deepest = 0, unquotedDepth = 0;
    juce::juce_wchar quote = 0;
    for (auto p = text.getCharPointer(); !p.isEmpty(); ++p) {
        const auto c = *p;
        const int step = c == '{' || c == '[' ? 1 : (c == '}' || c == ']' ? -1 : 0);
        depth = std::max(0, depth + step);
        if (quote != 0) {
            if (c == '\\') {
                ++p; // the escaped character is part of the string
                if (p.isEmpty())
                    break;
            } else if (c == quote) {
                quote = 0;
            }
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else {
            unquotedDepth = std::max(0, unquotedDepth + step);
        }
        deepest = std::max({deepest, depth, unquotedDepth});
    }
    return deepest;
}

} // namespace synth
