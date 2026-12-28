#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** Where the parts of a snippet row sit across a row `contentWidth` wide, relative to the row's top `rowY`. */
struct SnippetRowRects {
    juce::Rectangle<int> label; ///< stops before the card glyph and the count, so a long name truncates
    juce::Rectangle<int> card;  ///< the custom-module card glyph, left of the count; empty on an ordinary snippet
    juce::Rectangle<int> count; ///< "(n)", left of the badge
    juce::Rectangle<int> badge; ///< the Yours (or, on a bundled card, Factory) badge, at the row's right margin like a
                                ///< Sounds shape row's
};

/** The row's right margin: the same 10 px the plugin rows keep. */
inline constexpr int kSnippetRowRightMargin = 10;

SnippetRowRects snippetRowRects(int contentWidth, int rowY, int rowHeight, int countTextWidth,
                                bool customModule = false, bool factory = false);

/** The "Import..." control at the right end of the Snippets header row; paint, hover and click share it. */
juce::Rectangle<int> snippetImportRect(int contentWidth, int rowY);

/** The glyph of a custom-module row: a small card with a title strip, in `area`. */
void paintCustomModuleGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour);

} // namespace synth::ui
