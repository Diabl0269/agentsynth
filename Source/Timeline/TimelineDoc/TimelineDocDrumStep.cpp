// TimelineDocDrumStep.cpp -- the drum grid's step: its length in beats and its saved name.

#include "Modules/Envelope/NoteLength.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

namespace synth {

double DrumStep::beats() const noexcept { return isSet() ? noteLengthBeats(NoteLength{kind, 1, denominator}) : 0.0; }

juce::String DrumStep::name() const {
    return isSet() ? noteLengthName(NoteLength{kind, 1, denominator}) : juce::String();
}

bool DrumStep::isValid(const DrumStep& step) noexcept {
    const int d = step.denominator;
    return d == 0 || d == 8 || d == 16 || d == 32 || d == 64;
}

bool DrumStep::fromName(const juce::String& name, DrumStep& out) {
    const auto note = parseNoteLength(name);
    if (!note.has_value() || note->count != 1)
        return false;
    const DrumStep step{note->kind, note->denominator};
    // Compared back, so only the exact spelling name() writes is read ("1/016" is not a step).
    if (!isValid(step) || step.name() != name)
        return false;
    out = step;
    return true;
}

// A clip saved before the step was a note length keeps its bar-divided grid in every time signature, where no note
// length need equal it (16 steps of a 7/8 bar are 0.21875 beats each).
double Clip::stepBeats(double beatsPerBar) const noexcept {
    return drumStep.isSet() ? drumStep.beats() : beatsPerBar / static_cast<double>(std::max(1, stepsPerBar));
}

} // namespace synth
