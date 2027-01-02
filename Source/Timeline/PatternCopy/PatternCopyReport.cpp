#include "PatternCopyReport.h"

namespace synth {

namespace {

juce::String counted(int count, const char* one, const char* many) {
    return count == 1 ? juce::String("1 note ") + one : juce::String(count) + " notes " + many;
}

} // namespace

juce::String patternCopyText(const PatternCopyReport& report) {
    juce::StringArray sentences;
    if (report.copied() < report.notes)
        sentences.add("Copied " + juce::String(report.copied()) + " of " + juce::String(report.notes) + " notes.");
    if (report.sharedStep > 0)
        sentences.add(counted(report.sharedStep, "shared a step.", "shared a step."));
    if (report.chordNotes > 0)
        sentences.add(
            counted(report.chordNotes, "belonged to a chord it cannot play.", "belonged to chords it cannot play."));
    if (report.pastEnd > 0)
        sentences.add(counted(report.pastEnd, "was past its last step.", "were past its last step."));
    if (report.outOfScale > 0)
        sentences.add(counted(report.outOfScale, "moved into the card's scale.", "moved into the card's scale."));
    if (report.longNotesCut)
        sentences.add("Long notes end after one step.");
    if (report.slides)
        sentences.add("Slides are now overlapping notes.");
    if (report.randomChord)
        sentences.add("Random chords stay as they play the first time.");
    if (report.modLane)
        sentences.add("The Mod lane stays on the card.");
    if (report.otherPatterns)
        sentences.add("The other patterns stay on the card.");
    if (report.ownTempo)
        sentences.add("The clip follows the song's tempo.");
    if (report.ownVariation)
        sentences.add("The card keeps its own Variation.");
    return sentences.joinIntoString(" ");
}

} // namespace synth
