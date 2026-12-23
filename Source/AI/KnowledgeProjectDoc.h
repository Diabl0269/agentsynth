#pragma once

// KnowledgeProjectDoc.h -- what a project file keeps of the AI Knowledge: this song's notes and its "Use Knowledge"
// switch (the key "knowledge" of project.json). Notes that apply everywhere live on the computer, not here.
#include "AI/KnowledgeNote.h"

namespace synth {

struct KnowledgeProjectDoc {
    std::vector<knowledge::Note> notes; // every one with Reach::ThisSong
    bool songOn = true;

    juce::var toVar() const;
    /** False (and `*this` untouched) unless `v` is an object; a note without text is skipped, and at most a few dozen
     *  are kept, so a damaged file never blocks opening the project. */
    bool fromVar(const juce::var& v);

    bool operator==(const KnowledgeProjectDoc& o) const noexcept { return notes == o.notes && songOn == o.songOn; }
};

} // namespace synth
