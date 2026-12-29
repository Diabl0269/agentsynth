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

/** A row of a list, which moves, bypasses, removes and selects; the others are single parts of the column. */
inline bool isListRow(MixerRowKind kind) { return kind == MixerRowKind::Insert || kind == MixerRowKind::Send; }

/** Two or more neighbouring rows of one list selected together: the rows between `anchor` and `end`, by row key, so
 *  the selection survives a rebuild that moves them. */
struct MixerRowSpan {
    MixerRowKind kind = MixerRowKind::Insert;
    juce::String anchor, end;
    juce::String focus; // the row the keys are on: the end, until a right-click puts them on another selected row
    int size = 0;
    int first = 0; // its top row when last seen: where the keys land if the rows go
};

} // namespace synth::ui
