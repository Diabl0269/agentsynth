#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <optional>
#include <set>

namespace synth {

struct MacroFace;

/** The face as a snippet writes it: each item's node becomes that member's snippet node id. */
juce::var macroFaceToSnippet(const MacroFace& face, const std::map<juce::String, int>& idForUuid);

/** A snippet face renumbered through an insert's `idMap`; void when it does not read (the face is then dropped). */
juce::var remapSnippetMacroFace(const juce::var& face, const std::map<int, int>& idMap);

/** A snippet face resolved to live uuids and checked with validateMacroFace; nullopt drops the face only. */
std::optional<MacroFace> restoreSnippetMacroFace(const juce::var& face, const std::map<int, juce::String>& uuidForId,
                                                 const std::set<juce::String>& faceNodes,
                                                 juce::AudioProcessorGraph& graph);

} // namespace synth
