// PortModuleMatch.cpp -- choosing a module's jack for a cable that names only the module.
// docs/layout/cables.md#connecting-to-a-whole-module.

#include "PortModuleMatch.h"

#include "AudioEngine/AudioEngine.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include <algorithm>

namespace synth::ui {

namespace {

// Like meets like. Sidechain is a role of its own, so an audio cable never picks a Key jack by itself, and Other says
// nothing about the signal, so it matches nothing.
bool shareARole(const std::vector<PortRole>& a, const std::vector<PortRole>& b) {
    return std::any_of(a.begin(), a.end(), [&b](PortRole role) {
        return role != PortRole::Other && std::find(b.begin(), b.end(), role) != b.end();
    });
}

juce::String titleOf(GraphEditor& editor, juce::AudioProcessorGraph::NodeID id) {
    auto* node = editor.getAudioEngine().getGraph().getNodeForId(id);
    return node != nullptr ? editor.getModuleTitle(id, node->getProcessor()) : juce::String();
}

} // namespace

std::vector<PortRole> jackRoles(GraphEditor& editor, const PortRef& jack) {
    auto* node = editor.getAudioEngine().getGraph().getNodeForId(jack.node);
    if (node == nullptr)
        return {};
    if (jack.isMidi)
        return {PortRole::Midi};
    auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
    if (module == nullptr)
        return {PortRole::Audio}; // the graph's own audio in and out
    std::vector<PortRole> roles;
    for (const auto& t : module->getJackTargets(jack.jack, jack.isInput))
        roles.push_back(t.role);
    return roles;
}

// Exactly one free jack of the same kind connects; none or several is a question. An input something else already feeds
// is not free (a second cable would silently sum), an output always is.
ModuleMatch matchModule(GraphEditor& editor, const PortRef& from, const PortTargetModule& module) {
    ModuleMatch match;
    const auto roles = jackRoles(editor, from);
    std::vector<const PortTarget*> free;
    bool anyOpen = false;
    for (const auto& target : module.targets) {
        if (target.kind != PortTarget::Kind::Jack)
            continue;
        match.choices.push_back(target);
        if (target.connected)
            continue;
        anyOpen = true;
        if (shareARole(roles, jackRoles(editor, target.jack)) &&
            (!target.jack.isInput || listPortConnections(editor, target.jack).empty()))
            free.push_back(&target);
    }
    if (!anyOpen) {
        match.choices.clear();
        return match;
    }
    if (free.size() == 1) {
        match.kind = ModuleMatch::Kind::Connect;
        match.target = *free.front();
        match.choices.clear();
        return match;
    }
    match.kind = ModuleMatch::Kind::Choose;
    return match;
}

ModuleMatch matchModule(GraphEditor& editor, const PortRef& from, juce::AudioProcessorGraph::NodeID node) {
    for (const auto& module : listPortTargets(editor, from))
        if (module.node == node)
            return matchModule(editor, from, module);
    return {};
}

juce::String moduleMatchLabel(GraphEditor& editor, const PortRef& from, const ModuleMatch& match,
                              const juce::String& title) {
    switch (match.kind) {
    case ModuleMatch::Kind::Connect:
        // Source module, then the jack it lands in, whichever end the pick started from.
        return from.isInput ? "Connect " + title + " to " + jackName(editor, from)
                            : "Connect " + titleOf(editor, from.node) + " to " + match.target.portName;
    case ModuleMatch::Kind::Choose:
        return (from.isInput ? "Connect from " : "Connect to ") + title;
    case ModuleMatch::Kind::Nothing:
        break;
    }
    return nothingToConnectText();
}

juce::String moduleChoiceHeader(GraphEditor& editor, const PortRef& from) {
    return from.isInput ? "Connect " + jackName(editor, from) + " from"
                        : "Connect " + titleOf(editor, from.node) + " to";
}

juce::String nothingToConnectText() { return "Nothing to connect to here"; }

} // namespace synth::ui
