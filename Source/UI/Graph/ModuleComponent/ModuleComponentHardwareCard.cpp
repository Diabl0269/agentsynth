// ModuleComponentHardwareCard.cpp -- the Hardware card's tie to its Port row: the row sets the module's port itself,
// the card gives it the ports to list and the undo record. docs/control/hardware-midi-out.md#for-the-card.
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/HardwareMidiOut.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/ModuleViews/HardwarePort/HardwarePortView.h"

void synth::ui::wireHardwarePortView(synth::CardBody* body, GraphEditor& editor,
                                     juce::AudioProcessorGraph::NodeID nodeId) {
    auto* view =
        body != nullptr ? dynamic_cast<HardwarePortView*>(body->findView(synth::CardView::HardwarePort)) : nullptr;
    if (view == nullptr || view->hasHooks())
        return;
    HardwarePortView::Hooks hooks;
    hooks.ports = [&editor] { return editor.getAudioEngine().getHardwareMidi().offerablePorts(); };
    hooks.recordEdit = [&editor, nodeId](const juce::var& before, const juce::var& after) {
        if (auto* undo = editor.getUndoManager())
            undo->recordNodeExtraStateChange(editor.getAudioEngine().getGraph(), nodeId, before, after);
    };
    hooks.inPlugin = editor.getAudioEngine().isHosted();
    view->setHooks(std::move(hooks));
}
