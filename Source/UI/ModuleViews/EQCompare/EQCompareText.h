// EQCompareText.h -- the words of the EQ window's Compare: the button, a clash's label and its tip. Pure.
#pragma once

#include <juce_core/juce_core.h>

namespace synth::ui {

/** "Compare", or "Compare 2" with that many channels ticked. */
juce::String compareButtonText(int ticked);

/** "Vocal, 2.6 kHz"; with more channels in the same clash "Vocal +2, 2.6 kHz". */
juce::String compareLabelText(const juce::StringArray& names, float frequencyHz);

/** "Vocal and Guitar are both loud here, from 2.1 kHz to 3 kHz. Double-click adds a band." `edited` is the EQ's own
 *  channel, empty when it has none. `byKeyboard` names Return instead; `full` says every band is in use. */
juce::String compareTipText(const juce::StringArray& names, const juce::String& edited, float lowHz, float highHz,
                            bool byKeyboard, bool full);

/** "4 tracks", "1 track". */
juce::String trackCountText(int count);

} // namespace synth::ui
