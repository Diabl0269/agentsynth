#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// The clip lanes' own Reverse and Normalize actions, which act on the selected part while the audio clip editor has
// one.
namespace synth::ui::audiopart {

inline constexpr const char* kReverseActionId = "timelineClipReverse";
inline constexpr const char* kNormalizeActionId = "timelineClipNormalize";
inline const juce::KeyPress kReverseFallback('r', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier,
                                             0);
inline const juce::KeyPress kNormalizeFallback('n', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier,
                                               0);

} // namespace synth::ui::audiopart
