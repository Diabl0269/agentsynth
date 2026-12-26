#pragma once

#include <juce_core/juce_core.h>

namespace synth::chatquestion {

/** Whether `text` only asks something ("tell me about the fx in our song", "why does the drop sound thin?") and asks
 *  for no change and no song. Pure; pass the user's own words, never the blocks added for the model. When unsure it
 *  says no: a request read as a question loses its song or its edit, a question read as a request still gets an answer.
 */
bool isQuestion(const juce::String& text);

} // namespace synth::chatquestion
