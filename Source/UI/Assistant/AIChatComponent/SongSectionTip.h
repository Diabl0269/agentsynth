#pragma once

#include "SongSectionDetailsText.h"

namespace synth::songsteps {

// The tooltip of one block of the plan card's Sections strip: short lines a newcomer can read, the shared tooltip
// window shows each on its own line. Line one is the name and length, line two how full the plan means the section to
// be, in plain words with no score (EnergyWords), line three which tracks play (left out when none do) and the last
// what the plan says the section does (left out when empty). Every line starts with a capital.
inline juce::String sectionTipText(const SongPlan& plan, const PlanSection& section) {
    juce::StringArray lines;
    lines.add(section.name + juce::String::fromUTF8(" \xC2\xB7 ") + juce::String(section.bars) + " bars");
    lines.add(EnergyWords::planLine(section.energy));
    const auto players = sectionPlayers(plan, section);
    if (!players.isEmpty())
        lines.add("Plays: " + players.joinIntoString(", "));
    // The plan's text starts a line, so its first letter is a capital; the rest is left as written.
    if (section.description.isNotEmpty())
        lines.add(capitalised(section.description));
    return lines.joinIntoString("\n");
}

} // namespace synth::songsteps
