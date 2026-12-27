#pragma once

// What connecting a jack to a whole module means: the one jack of that module it should land on, or a choice between
// them. The one answer behind a canvas pick on a module's body, the label the pointer carries there and a cable let go
// on a card, so what is said and what happens cannot differ. docs/layout/cables.md#connecting-to-a-whole-module.

#include "Modules/ModuleBase.h"
#include "PortTargetList.h"
#include <vector>

class GraphEditor;

namespace synth::ui {

struct ModuleMatch {
    enum class Kind { Nothing, Connect, Choose };
    Kind kind = Kind::Nothing;
    PortTarget target;               // Connect: the jack to land on
    std::vector<PortTarget> choices; // Choose: every jack of the module `from` may reach, in the card's order
};

/** The roles jack `jack` carries (Poly Out carries two). Empty when its module is gone. */
std::vector<PortRole> jackRoles(GraphEditor& editor, const PortRef& jack);

/** Resolves `module` (one entry of listPortTargets(editor, from)). */
ModuleMatch matchModule(GraphEditor& editor, const PortRef& from, const PortTargetModule& module);

/** The same for a card by its node: Nothing when it has no jack `from` may reach. */
ModuleMatch matchModule(GraphEditor& editor, const PortRef& from, juce::AudioProcessorGraph::NodeID node);

/** What the pointer says over a module with this match, whose title is `title`; the "nothing" text for Nothing. */
juce::String moduleMatchLabel(GraphEditor& editor, const PortRef& from, const ModuleMatch& match,
                              const juce::String& title);

/** The heading of the choice list. */
juce::String moduleChoiceHeader(GraphEditor& editor, const PortRef& from);

/** The pointer label over something that takes no cable. */
juce::String nothingToConnectText();

} // namespace synth::ui
