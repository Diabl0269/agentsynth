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

} // namespace synth
