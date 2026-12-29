// ModSourceRowWiring.cpp -- what a modulation row's controls do to the graph, the same on every surface.

#include "ModSourceRowWiring.h"

#include "AudioEngine/AudioEngine.h"
#include "KnobModSources.h"
#include "ModDotController.h"
#include "ModDotSourceRow.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ParameterHand.h"
#include "UI/Graph/RestoreGlideKey.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/ModuleViews/ModCurve/ModCurvePopover.h"

namespace synth::ui {

void applyModAmount(GraphEditor& editor, juce::AudioProcessorGraph::NodeID attenuverterId, float amount) {
    const float current = attenuverterAmount(editor.getAudioEngine().getGraph(), attenuverterId, amount);
    editor.adjustModAmount(attenuverterId, amount - current);
}

// A drag is one undo step (begin on press, commit on release); a typed value is one step on its own. "Show in
// timeline" goes through the mod dot's controller, the one reveal every surface uses.
void wireModSourceRow(ModDotSourceRow& row, GraphEditor& editor, juce::AudioProcessorGraph::NodeID card,
                      int destChannel, std::function<void()> afterTypedAmount) {
    wireModCurveChip(row.curveChip(), editor, row.attenuverterId(), row.source().spokenName());
    auto gesture = std::make_shared<AppUndoManager::Gesture>(); // let go with the row if its end never comes
    auto hand = std::make_shared<std::shared_ptr<void>>();
    const auto id = row.attenuverterId();
    row.onGestureBegin = [&editor, gesture, hand, id](ModDotSourceRow&) {
        if (auto* undo = editor.getUndoManager())
            *gesture = undo->beginGesture(editor.getAudioEngine().getGraph());
        hand->reset();
        *hand = holdParameter(editor.getAudioEngine().getGraph(), id, "amount");
    };
    if (auto* node = editor.getAudioEngine().getGraph().getNodeForId(id)) {
        auto& params = node->getProcessor()->getParameters();
        if (auto* amount = params.size() > 1 ? dynamic_cast<juce::AudioProcessorParameterWithID*>(params[1]) : nullptr)
            row.glideOnRestore(restoreGlideKey(*node->getProcessor(), *amount), [&editor, id](float current) {
                return attenuverterAmount(editor.getAudioEngine().getGraph(), id, current);
            });
    }
    row.onAmountDragged = [&editor](ModDotSourceRow& r, float amount) {
        applyModAmount(editor, r.attenuverterId(), amount);
    };
    row.onGestureEnd = [&editor, gesture, hand](ModDotSourceRow&) {
        hand->reset();
        if (auto* undo = editor.getUndoManager())
            undo->endGesture(editor.getAudioEngine().getGraph(), *gesture);
    };
    row.onAmountTyped = [&editor, after = std::move(afterTypedAmount)](ModDotSourceRow& r, float amount) {
        editor.beginModAmountGesture(r.attenuverterId());
        applyModAmount(editor, r.attenuverterId(), amount);
        editor.commitModAmountGesture();
        if (after)
            after();
    };
    row.onShowInTimeline = [&editor, card, destChannel](ModDotSourceRow& r) {
        editor.getModDot().revealSource(card, destChannel, r.attenuverterId());
    };
}

} // namespace synth::ui
