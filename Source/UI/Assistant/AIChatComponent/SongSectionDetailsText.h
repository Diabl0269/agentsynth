#pragma once

#include "AI/SongSteps/SongSteps.h"
#include "EnergyWords.h"
#include <vector>

// What the song cards say about one section, as data: the hover tip (SongSectionTip.h) and the details opened by a
// click (SongSectionDetails.h) read it from here, so the two never disagree.

namespace synth::songsteps {

/** The names of the tracks that play in `section`. */
inline juce::StringArray sectionPlayers(const SongPlan& plan, const PlanSection& section) {
    juce::StringArray players;
    for (const auto& track : plan.tracks)
        for (const auto& in : track.sections)
            if (in == section.name)
                players.add(track.name);
    return players;
}

inline juce::String capitalised(const juce::String& text) {
    if (text.isEmpty())
        return text;
    const auto first = juce::CharacterFunctions::toUpperCase(text[0]); // not-ui-text: first letter only
    return juce::String::charToString(first) + text.substring(1);
}

struct SectionDetailRow {
    juce::String label, value;
    bool operator==(const SectionDetailRow& o) const { return label == o.label && value == o.value; }
};

/** False for a plan whose sections carry nothing but names, lengths and levels (an old saved card): a click keeps the
 *  tip only. A sparse section in a plan with data still opens, so the details can follow the arrows across it. */
inline bool sectionHasDetails(const SongPlan& plan, int index) {
    if (index < 0 || index >= (int)plan.sections.size())
        return false;
    for (const auto& s : plan.sections)
        if (s.chords.isNotEmpty() || s.key.isNotEmpty() || s.description.isNotEmpty() ||
            !sectionPlayers(plan, s).isEmpty())
            return true;
    return false;
}

/** The detail lines of one section, in order; a line with no data is left out. */
inline std::vector<SectionDetailRow> sectionDetailRows(const SongPlan& plan, int index) {
    std::vector<SectionDetailRow> rows;
    if (index < 0 || index >= (int)plan.sections.size())
        return rows;
    const auto& s = plan.sections[(size_t)index];
    int first = 1;
    for (int i = 0; i < index; ++i)
        first += juce::jmax(0, plan.sections[(size_t)i].bars);
    if (s.bars > 0) {
        const auto range =
            s.bars == 1 ? juce::String(first) : juce::String(first) + "-" + juce::String(first + s.bars - 1);
        rows.push_back({"Bars", range + " (" + juce::String(s.bars) + (s.bars == 1 ? " bar)" : " bars)")});
    }
    rows.push_back({"Feel", capitalised(EnergyWords::term(s.energy)) + ", like " + EnergyWords::likeA(s.energy)});
    if (const auto& key = s.key.isNotEmpty() ? s.key : plan.key; key.isNotEmpty())
        rows.push_back({"Key", key}); // a section with no key of its own plays in the song's
    if (s.chords.isNotEmpty())
        rows.push_back({"Chords", s.chords});
    const auto players = sectionPlayers(plan, s);
    if (!players.isEmpty())
        rows.push_back({"Plays", players.joinIntoString(", ")});
    if (s.description.isNotEmpty())
        rows.push_back({"What", capitalised(s.description)});
    return rows;
}

/** "Break. Bars: 49-64 (16 bars). ..." for a screen reader. */
inline juce::String sectionDetailsPlainText(const SongPlan& plan, int index) {
    if (index < 0 || index >= (int)plan.sections.size())
        return {};
    juce::String text = plan.sections[(size_t)index].name;
    for (const auto& row : sectionDetailRows(plan, index))
        text << ". " << row.label << ": " << row.value;
    return text;
}

} // namespace synth::songsteps
