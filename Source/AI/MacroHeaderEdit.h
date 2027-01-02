#pragma once

// MacroHeaderEdit.h: the edit plan's "macroHeader" key (docs/ai/card-header.md): the icon, title size and
// between-the-ports choice of a custom module's card, read, checked against the project and described.

#include "AI/ProjectSounds.h"
#include "AI/SongSteps/SongSteps.h"
#include "MacroFaceHeader.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include <vector>

namespace synth {

class MacroSet;
struct ResolvedQuickControls;

struct MacroHeaderRequest {
    static constexpr const char* kKey = "macroHeader";

    juce::String sound;
    std::optional<MacroFaceHeader::Icon> icon;
    std::optional<MacroFaceHeader::Title> title;
    std::optional<MacroFaceHeader::Between> between;

    static bool isIn(const juce::var& root);
};

/** Reads `root`'s key. A word the app does not know leaves that field as it is. Refuses a plan that also changes the
 *  project (knobs from "quickControls" may come along). Empty result = read. */
juce::String readMacroHeader(const juce::var& root, MacroHeaderRequest& out);

struct ResolvedMacroHeader {
    juce::String sound;
    juce::String macroId; ///< Empty when the plan's knobs group the sound first.
    std::vector<juce::String> memberUuids;
    MacroFaceHeader header;                                  ///< What the card gets.
    std::vector<std::pair<juce::String, juce::String>> rows; ///< One per changed setting: what, then on which module.
    bool folded = true;
};

/** Finds the custom module and puts the asked settings on its current header. `knobs` is the same plan's resolved
 *  "quickControls", or null. Refused with the header panel's own words when "My knobs" or "Live wave" is asked for and
 *  has nothing to show. */
juce::String resolveMacroHeader(const MacroHeaderRequest& request, const juce::AudioProcessorGraph& graph,
                                const MacroSet& macros, const ResolvedQuickControls* knobs, ResolvedMacroHeader& out);

juce::String describeMacroHeader(const ResolvedMacroHeader& resolved);

} // namespace synth
