#pragma once

// AskSynthyControl: which control the keys are on, as the "Ask Synthy about this" key names it ("Cutoff on Filter").
// The card and the mixer strip each know their own controls; these answer for whichever holds `focused`.

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui::asksynthy {

/** The knob or control of a module card that is, or holds, `focused`, as "<control> on <card title>"; empty when
 *  `focused` is in no card or on none of its learnable controls. */
juce::String cardControlLabel(juce::Component* focused);

/** The same for a mixer strip's controls ("Fader on Bass"); empty when `focused` is in no strip's controls. */
juce::String mixerControlLabel(juce::Component* focused);

} // namespace synth::ui::asksynthy
