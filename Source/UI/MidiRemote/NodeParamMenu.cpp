// NodeParamMenu.cpp -- the control menu items a module card and a folded macro's face share.
#include "UI/MidiRemote/NodeParamMenu.h"

#include "UI/Graph/GraphEditor/GraphEditor.h"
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

void appendNodeMidiLearnItems(juce::PopupMenu& menu, GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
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

} // namespace synth::ui::midilearn
