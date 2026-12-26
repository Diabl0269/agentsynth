#pragma once

#include <juce_core/juce_core.h>
#include <set>
#include <vector>

// Concern: which tracks a request means by the kind of part they play ("the bass"). A track's exact name is
// requestNamesSound's (ProjectSounds.h). What a request then shows the model is docs/ai/request-context.md.
namespace synth::requesttracks {

struct Track {
    juce::String id;
    juce::String name;
    std::vector<juce::String> ancestors; // ids of the groups it sits in
};

/** What the user typed, without the context blocks and the retry note the chat adds around it. */
juce::String typedWords(const juce::String& request);

/** Ids of the tracks `request` means by a role word (bass, drums, pad, lead, stabs). A word that fits two tracks means
 *  neither; words that are part of a track's full name are not read as roles. */
std::set<juce::String> tracksMeantByRole(const juce::String& request, const std::vector<Track>& tracks);

} // namespace synth::requesttracks
