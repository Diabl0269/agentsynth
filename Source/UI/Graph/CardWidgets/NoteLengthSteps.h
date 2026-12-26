#pragma once

#include <juce_core/juce_core.h>
#include <optional>

namespace synth::ui {

// The S | T | D picker under a length knob (NoteLengthKnob), here so layout code can size for it.
inline constexpr int kNoteFeelPickerGap = 6; // the panel gap a block keeps under a control
inline constexpr int kNoteFeelPickerHeight = 18;

/**
 * How a note-division choice list splits into lengths and feels: the straight entries first, then the triplets ("T"),
 * then the dotted ones ("D"). A feel's n-th entry is the n-th length, so changing the feel keeps the length. The LFO's
 * list has three lengths past 1/1 ("2/1", "4/1", "8/1") that exist only straight; the others have the same count of
 * lengths in every feel.
 */
struct NoteLengthSteps {
    static constexpr int kFeels = 3; ///< 0 straight, 1 triplet, 2 dotted

    int start[kFeels] = {0, 0, 0};
    int count[kFeels] = {0, 0, 0};

    /** The split of `choices`, or nullopt when the list is not straight, triplet then dotted blocks. */
    static std::optional<NoteLengthSteps> of(const juce::StringArray& choices) {
        NoteLengthSteps steps;
        int feel = 0;
        for (int i = 0; i < choices.size(); ++i) {
            const auto& name = choices.getReference(i);
            const int kind = name.endsWithChar('T') ? 1 : name.endsWithChar('D') ? 2 : 0;
            if (kind < feel || !name.containsChar('/'))
                return std::nullopt;
            feel = kind;
            if (steps.count[kind]++ == 0)
                steps.start[kind] = i;
        }
        if (steps.count[1] == 0 || steps.count[2] != steps.count[1] || steps.count[0] < steps.count[1])
            return std::nullopt;
        return steps;
    }

    /** Positions on the control's travel: one per length, the same for every feel. */
    int travel() const noexcept { return count[0]; }
    int feelOf(int index) const noexcept { return index >= start[2] ? 2 : index >= start[1] ? 1 : 0; }
    int lengthOf(int index) const noexcept { return index - start[feelOf(index)]; }
    /** The entry for `length` in `feel`; a length the feel does not have stops at its longest (or shortest). */
    int indexOf(int feel, int length) const noexcept { return start[feel] + juce::jlimit(0, count[feel] - 1, length); }
    /** True when every feel has `length`; else only the straight one does. */
    bool hasAllFeels(int length) const noexcept { return length < count[1]; }
};

} // namespace synth::ui
