#pragma once

// ProjectSounds.h: the sounds of a project as an edit request lists them and as a "quickControls" answer names them
// (docs/ai/quick-controls.md): each outermost macro, and each group of connected modules that is in no macro.

#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <vector>

namespace synth {

class MacroSet;

struct ProjectSound {
    static constexpr int kMaxSounds = 64;
    static constexpr int kMaxNodes = 128;
    static constexpr int kMaxFront = 96;
    static constexpr int kMaxName = 120;

    juce::String name;    ///< Unique in the list, ignoring case; at most kMaxName characters.
    juce::String macroId; ///< Empty for modules that are in no macro yet.
    std::vector<juce::uint32> nodes;
    bool selected = false;
};

/** True for a module that belongs to a sound: not a port, an output, a strip, a note input or a hidden amount. */
bool isSoundModule(juce::AudioProcessor* processor);

/** Every macro's name as the list gives it (cut to length, " 2" after a repeated one), by macro id. */
std::map<juce::String, juce::String> soundNamesOfMacros(const MacroSet& macros);

/** The sound modules a macro holds, nested ones included, in graph order. */
std::vector<juce::uint32> soundNodesOfMacro(const juce::AudioProcessorGraph& graph, const MacroSet& macros,
                                            const juce::String& macroId);

/** The sound modules in no macro that `from` is connected to, itself included; empty when `from` is not one. */
std::vector<juce::uint32> looseSoundAround(const juce::AudioProcessorGraph& graph, const MacroSet& macros,
                                           juce::uint32 from);

/** The project's sounds; when they do not all fit, the `selected` ones and those `request` names stay. */
std::vector<ProjectSound> listProjectSounds(const juce::AudioProcessorGraph& graph, const MacroSet& macros,
                                            const std::vector<juce::AudioProcessorGraph::NodeID>& selected,
                                            const juce::String& request);

/** The request's "sounds" value: [{name, nodes, selected?, header?, front?}]; "header" only on a custom module. */
juce::var projectSoundsToVar(const std::vector<ProjectSound>& sounds, const juce::AudioProcessorGraph& graph,
                             const MacroSet& macros);

/** True when `name` stands in `request` as whole words, ignoring case. */
bool requestNamesSound(const juce::String& request, const juce::String& name);
/** `request` with every such mention of `name` taken out. */
juce::String withoutSoundName(const juce::String& request, const juce::String& name);

} // namespace synth
