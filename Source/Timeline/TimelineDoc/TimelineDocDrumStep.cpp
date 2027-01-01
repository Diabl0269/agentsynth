// TimelineDocDrumStep.cpp -- the drum grid's step: its length in beats and its saved name, and the own step a drum
// setting keeps so a grid change never changes the sound. docs/timeline/drum-machine.md#cell-mapping.

#include "Modules/Envelope/NoteLength.h"
#include "Timeline/DrumDensity.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineDoc/TimelineDocInternal.h"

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

OwnStep Clip::gridStep() const noexcept { return drumStep.isSet() ? OwnStep{0, drumStep} : OwnStep{stepsPerBar, {}}; }

double OwnStep::beats(double beatsPerBar) const noexcept {
    if (step.isSet())
        return step.beats();
    return stepsPerBar > 0 ? beatsPerBar / static_cast<double>(stepsPerBar) : 0.0;
}

juce::String OwnStep::name() const {
    if (step.isSet())
        return step.name();
    return stepsPerBar > 0 ? juce::String(stepsPerBar) : juce::String();
}

bool OwnStep::fromName(const juce::String& name, OwnStep& out) {
    OwnStep read;
    if (!DrumStep::fromName(name, read.step)) {
        read.stepsPerBar = name.getIntValue();
        if (!Clip::isValidStepsPerBar(read.stepsPerBar) || read.name() != name)
            return false;
    }
    out = read;
    return true;
}

namespace detail {

OwnStep settledStep(const OwnStep& step, bool inEffect, const Clip& clip) noexcept {
    if (!inEffect)
        return {};
    return step.isSet() ? step : clip.gridStep();
}

void settleNoteSteps(MidiNote& note, const Clip& clip) noexcept {
    note.repeatStep = settledStep(note.repeatStep, note.repeat > 1 || note.flam, clip);
    note.nudgeStep = settledStep(note.nudgeStep, note.nudge != 0.0, clip);
}

namespace {

void writeStep(juce::DynamicObject& obj, const char* key, const OwnStep& step, const Clip& clip) {
    if (step.isSet() && !(step == clip.gridStep()))
        obj.setProperty(key, step.name());
}

bool readStep(const juce::DynamicObject& obj, const char* key, OwnStep& out, bool inEffect, const Clip& clip) {
    const auto& v = obj.getProperty(key);
    OwnStep read;
    if (!v.isVoid() && !(v.isString() && OwnStep::fromName(v.toString(), read)))
        return false;
    out = settledStep(read, inEffect, clip);
    return true;
}

} // namespace

void writeNoteSteps(juce::DynamicObject& obj, const MidiNote& note, const Clip& clip) {
    writeStep(obj, "repeatStep", note.repeatStep, clip);
    writeStep(obj, "nudgeStep", note.nudgeStep, clip);
}

bool readNoteSteps(const juce::DynamicObject& obj, MidiNote& note, const Clip& clip) {
    return readStep(obj, "repeatStep", note.repeatStep, note.repeat > 1 || note.flam, clip) &&
           readStep(obj, "nudgeStep", note.nudgeStep, note.nudge != 0.0, clip);
}

void writeRowSteps(juce::DynamicObject& obj, const Clip::DrumRow& row, const Clip& clip) {
    writeStep(obj, "lengthStep", row.lengthStep, clip);
    writeStep(obj, "swingStep", row.swingStep, clip);
}

bool readRowSteps(const juce::DynamicObject& obj, Clip::DrumRow& row, const Clip& clip) {
    return readStep(obj, "lengthStep", row.lengthStep, row.lengthSteps != 0, clip) &&
           readStep(obj, "swingStep", row.swingStep, row.swing >= 0.0, clip);
}

void writeClipSteps(juce::DynamicObject& obj, const Clip& clip) {
    writeStep(obj, "swingStep", clip.swingStep, clip);
    writeStep(obj, "humaniseStep", clip.humaniseStep, clip);
}

bool readClipSteps(const juce::DynamicObject& obj, Clip& clip) {
    return readStep(obj, "swingStep", clip.swingStep, clip.swing != Clip::kStraightSwing, clip) &&
           readStep(obj, "humaniseStep", clip.humaniseStep, clip.humanise > 0.0, clip);
}

void writeNoteDrumFields(juce::DynamicObject& obj, const MidiNote& note) {
    if (note.chance != 100)
        obj.setProperty("chance", note.chance);
    if (note.repeat != 1)
        obj.setProperty("repeat", note.repeat);
    if (note.flam)
        obj.setProperty("flam", true);
    if (note.nudge != 0.0)
        obj.setProperty("nudge", note.nudge);
    if (note.condHit != 1 || note.condOf != 1)
        obj.setProperty("condition", juce::String(note.condHit) + "/" + juce::String(note.condOf));
}

void writeDrumRows(juce::DynamicObject& obj, const Clip& clip) {
    if (clip.drumRows.empty())
        return;
    juce::Array<juce::var> items;
    for (const auto& row : clip.drumRows) {
        juce::DynamicObject::Ptr r = new juce::DynamicObject();
        r->setProperty("pitch", row.pitch);
        if (row.lengthSteps != 0)
            r->setProperty("length", row.lengthSteps);
        if (row.swing >= 0.0)
            r->setProperty("swing", row.swing);
        if (row.density != kDrumDensityAsDrawn)
            r->setProperty("density", row.density);
        if (row.chance != 1.0)
            r->setProperty("chance", row.chance);
        writeRowSteps(*r, row, clip);
        items.add(juce::var(r.get()));
    }
    obj.setProperty("drumRows", items);
}

} // namespace detail

} // namespace synth
