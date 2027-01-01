// NodeParamMenu.cpp -- the control menu items a module card and a folded macro's face share.
#include "UI/MidiRemote/NodeParamMenu.h"

#include "AI/PartNames.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ModuleTitle.h"
#include "Modules/MacroControlModule.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/Snapshots/KeepOutMenuItem.h"
#include "UI/MidiRemote/MidiLearnMenu.h"
#include <functional>

namespace synth::ui::midilearn {

namespace {

// The popup's actions run asynchronously, so each one re-checks the editor and the menu's source before it acts.
std::function<void()> guarded(GraphEditor& editor, StillThere stillThere, std::function<void(GraphEditor&)> action) {
    juce::Component::SafePointer<juce::Component> safe(&editor);
    return [safe, stillThere = std::move(stillThere), action = std::move(action)] {
        if (auto* live = dynamic_cast<GraphEditor*>(safe.getComponent()))
            if (stillThere())
                action(*live);
    };
}

} // namespace

StillThere whileAlive(juce::Component& source) {
    juce::Component::SafePointer<juce::Component> safe(&source);
    return [safe] { return safe != nullptr; };
}

void appendAutomateItem(juce::PopupMenu& menu, GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                        const juce::String& paramId, const juce::String& displayName, StillThere stillThere) {
    menu.addItem("Automate '" + displayName + "'", guarded(editor, stillThere, [node, paramId](GraphEditor& live) {
                     if (live.onAutomateParameterRequested)
                         live.onAutomateParameterRequested(node, paramId);
                 }));
}

juce::String paramMenuName(const juce::AudioProcessor* module, const juce::RangedAudioParameter& param) {
    const auto* macros = dynamic_cast<const MacroControlModule*>(module);
    const int index = macros != nullptr ? synth::macroIndexOf(param.paramID) : -1;
    return index >= 0 ? macros->getMacroName(index) : param.getName(100);
}

juce::String paramNameNow(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node, const juce::String& paramId) {
    const auto* graphNode = editor.getAudioEngine().getGraph().getNodeForId(node);
    if (graphNode == nullptr || graphNode->getProcessor() == nullptr)
        return {};
    for (const auto* param : graphNode->getProcessor()->getParameters())
        if (const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(param);
            ranged != nullptr && ranged->paramID == paramId)
            return paramMenuName(graphNode->getProcessor(), *ranged);
    return {};
}

juce::String nodeOwnerName(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node) {
    const auto& graph = editor.getAudioEngine().getGraph();
    const auto* graphNode = graph.getNodeForId(node);
    if (graphNode == nullptr)
        return {};
    std::vector<std::pair<juce::String, juce::String>> all;
    for (const auto* each : graph.getNodes())
        all.emplace_back(juce::String(each->nodeID.uid), synth::moduleTitle(*each));
    const juce::String key(node.uid);
    const auto numbered = synth::partnames::numbered(all, {key});
    const auto found = numbered.find(key);
    return found != numbered.end() ? found->second : synth::moduleTitle(*graphNode);
}

namespace {

void appendMidiBlock(juce::PopupMenu& menu, GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                     const juce::String& paramId, const juce::String& displayName, StillThere stillThere) {
    if (paramId.isEmpty() || !editor.onMidiLearnRequested)
        return;
    MenuContent content;
    content.targetName = displayName;
    if (editor.onQueryMidiMappingsForNode) {
        const auto mappings = editor.onQueryMidiMappingsForNode(node);
        if (const auto found = mappings.find(paramId); found != mappings.end())
            content.mappingLabel = found->second;
    }
    content.learn = guarded(editor, stillThere, [node, paramId](GraphEditor& live) {
        if (live.onMidiLearnRequested)
            live.onMidiLearnRequested(node, paramId);
    });
    content.forget = guarded(editor, stillThere, [node, paramId](GraphEditor& live) {
        if (live.onMidiForgetRequested)
            live.onMidiForgetRequested(node, paramId);
    });
    if (editor.onEditMidiAssignmentRequested) {
        content.editAssignment = guarded(editor, stillThere, [node, paramId](GraphEditor& live) {
            if (live.onEditMidiAssignmentRequested)
                live.onEditMidiAssignmentRequested(node, paramId);
        });
    }
    appendMidiLearnMenuItems(menu, content);
}

} // namespace

// Keep out of snapshots comes first: it acts on the card itself, like Modulate and Automate above it. The control's own
// "Ask Synthy about this" item follows the MIDI block, named after the card it sits on.
void appendNodeMidiLearnItems(juce::PopupMenu& menu, GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                              const juce::String& paramId, const juce::String& displayName, StillThere stillThere) {
    synth::ui::appendKeepOutItem(menu, editor, node, paramId, stillThere);
    appendMidiBlock(menu, editor, node, paramId, displayName, stillThere);
    if (!synth::ui::asksynthy::isWired() || paramId.isEmpty())
        return;
    synth::ui::asksynthy::appendControlItem(menu, displayName, nodeOwnerName(editor, node),
                                            "card:" + juce::String(node.uid) + ":" + paramId);
}

} // namespace synth::ui::midilearn
