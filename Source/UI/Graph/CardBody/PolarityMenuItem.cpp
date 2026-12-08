// PolarityMenuItem.cpp -- a Macros control's right-click "Bipolar" item.
#include "PolarityMenuItem.h"
#include "AudioEngine/AudioEngine.h"
#include "CardBodyPlan.h"
#include "Modules/MacroControlModule.h"
#include "UI/Graph/CardLayoutEditor/BuiltInCardLayoutSource.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"

namespace synth {

// A tick, not a switch: a menu has no switches, and a ticked word on its own is how a menu says a setting is on (a
// send's Mono). The action runs after the menu closes, so it holds the editor through a SafePointer and the node by
// id; the write is BuiltInCardLayoutSource::setMacroKnob, the one Edit Layout's Uni / Bi switch makes, so the two
// paths cannot differ in what they record or how the card follows.
bool appendPolarityMenuItem(juce::PopupMenu& menu, GraphEditor& editor, AppUndoManager* undo,
                            juce::AudioProcessorGraph::NodeID nodeId, const juce::String& paramId) {
    const int index = macroIndexOf(paramId);
    if (index < 0)
        return false;
    auto* node = editor.getAudioEngine().getGraph().getNodeForId(nodeId);
    auto* macros = node != nullptr ? dynamic_cast<MacroControlModule*>(node->getProcessor()) : nullptr;
    if (macros == nullptr)
        return false;
    const bool bipolar = macros->isBipolar(index);
    juce::Component::SafePointer<GraphEditor> safeEditor(&editor);
    menu.addItem(kBipolarMenuItem, true, bipolar, [safeEditor, undo, nodeId, index, bipolar] {
        if (auto* ed = safeEditor.getComponent())
            synth::ui::BuiltInCardLayoutSource(*ed, undo, nodeId).setMacroKnob(index, std::nullopt, !bipolar);
    });
    return true;
}

} // namespace synth
