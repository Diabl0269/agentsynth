#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth {

/** The three glyph buttons of the word-reply box and chips, built here so their headers do not pull in the glyph set.
 */
enum class WordReplyButtonKind { Add, Send, Remove };

/** Paints the note glyph a reply chip starts with. */
void paintWordReplyNote(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour);

/** Returns an icon button with the glyph of `kind` (Add to message, Send now, Remove this reply). */
std::unique_ptr<juce::Button> makeWordReplyButton(WordReplyButtonKind kind);

/** The side of a chip's x: inside the 24 px chip, clear of its border all round. */
inline constexpr int kChipRemoveSize = 18;

/** Where a chip's x goes: centred in the rounded right end of `chip`. */
juce::Rectangle<int> chipRemoveBounds(juce::Rectangle<int> chip);

/** Brightens a Remove button's glyph while its chip is pointed at or keyed onto (eased; the button stays a plain
 *  button to a screen reader). */
void setChipRemoveLit(juce::Button& remove, bool lit);

} // namespace synth
