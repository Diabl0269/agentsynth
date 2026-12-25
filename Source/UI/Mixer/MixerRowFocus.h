#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// MixerRowFocus.h (docs/mixer/panel.md#keyboard-navigation-and-accessibility): which insert, send, EQ or
// loudness row the mixer panel's keyboard focus sits on (the EQ section is one row, index 0; Loudness is Master's two
// readouts, by MixerLoudnessReadouts::Cell). Keyboard row focus is state of the
// panel, never real focus on a child, so the panel stays the mixer's single focusable leaf.
namespace synth::ui {

enum class MixerRowKind { Insert, Send, Eq, Output, Loudness };

struct MixerRowRef {
    MixerRowKind kind = MixerRowKind::Insert;
    int index = 0;

    bool operator==(const MixerRowRef& other) const noexcept { return kind == other.kind && index == other.index; }
};

} // namespace synth::ui
